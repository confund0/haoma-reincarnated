
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QLoggingCategory>
#include <QParallelAnimationGroup>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QStackedWidget>
#include <QTimer>

#include "src/core/calls.h"
#include "src/core/store_calls.h"
#include "src/ui/messenger/chat_header.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/messenger/video_call_view.h"

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcChatVideo, "haoma.messenger.video")

constexpr int kMinimizeMs = 300;
constexpr qreal kMinimizeEndOpacity = 0.2;

}  

void ChatView::SetVideoFrames(const video::CallFrames* frames) { video_->SetFrames(frames); }

bool ChatView::VideoShown() const { return body_->currentWidget() == video_; }

void ChatView::FollowVideo() {
    const CallEntry* call = nullptr;
    for (const CallEntry& entry : calls_->live) {
        if (!ChatId().isEmpty() && entry.chatId == ChatId() &&
            entry.status == QLatin1StringView(calls::kStatusAccepted) &&
            entry.modalities.contains(QLatin1StringView(calls::kModalityVideo)) &&
            (call == nullptr || entry.startedAt > call->startedAt)) {
            call = &entry;
        }
    }
    if (VideoShown() && (call == nullptr || call->callId != video_->CallId())) {
        qCDebug(lcChatVideo) << "video view left: its call is no longer live and accepted here";
        ShowChat();
    }
    if (!videoOpened_.isEmpty() && !calls_->live.contains(videoOpened_)) {
        videoOpened_.clear();
    }
    if (call != nullptr && call->callId != videoOpened_) {
        videoOpened_ = call->callId;
        ShowVideo(call->callId);
    }
}

void ChatView::ShowVideo(const QString& callId) {
    const auto call = calls_->live.constFind(callId);
    if (call == calls_->live.cend() || call->chatId != ChatId()) {
        qCDebug(lcChatVideo) << "video view for call" << callId << "dropped: not live in the shown chat";
        return;
    }
    if (VideoShown() && video_->CallId() == callId) {
        return;
    }
    qCDebug(lcChatVideo) << "video view shown, call" << callId;
    delete ghost_.data();
    video_->Show(callId);
    body_->setCurrentWidget(video_);
    header_->SetVideoShown(true);
    if (isVisible()) {
        video_->setFocus();
    }
    inViewLater_->start();
    emit BottomSeen(ChatId(), false);
}

void ChatView::Minimize() {
    const QRect from(video_->mapTo(this, QPoint()), video_->size());
    const QPixmap shot = video_->grab();
    ShowChat();
    QWidget* button = header_->ScreenButton();
    if (button == nullptr) {
        return;
    }
    header_->FlashScreen();
    auto* ghost = new QLabel(this);
    ghost_ = ghost;
    ghost->setObjectName(QStringLiteral("messengerVideoGhost"));
    ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    ghost->setScaledContents(true);
    ghost->setPixmap(shot);
    ghost->setGeometry(from);
    auto* opacity = new QGraphicsOpacityEffect(ghost);
    ghost->setGraphicsEffect(opacity);
    ghost->show();
    ghost->raise();
    auto* group = new QParallelAnimationGroup(ghost);
    auto* shrink = new QPropertyAnimation(ghost, "geometry", group);
    shrink->setDuration(kMinimizeMs);
    shrink->setStartValue(from);
    shrink->setEndValue(QRect(button->mapTo(this, QPoint()), button->size()));
    shrink->setEasingCurve(QEasingCurve::InCubic);
    auto* fade = new QPropertyAnimation(opacity, "opacity", group);
    fade->setDuration(kMinimizeMs);
    fade->setStartValue(1.0);
    fade->setEndValue(kMinimizeEndOpacity);
    connect(group, &QAbstractAnimation::finished, ghost, &QObject::deleteLater);
    group->start();
}

void ChatView::ShowChat() {
    if (!VideoShown()) {
        return;
    }
    qCDebug(lcChatVideo) << "video view hidden";
    const bool keys = video_->hasFocus();
    body_->setCurrentWidget(chatBody_);
    header_->SetVideoShown(false);
    PlaceJump();
    if (keys) {
        compose_->FocusText();
    }
    inViewLater_->start();
    emit BottomSeen(ChatId(), stuck_);
}

}  
