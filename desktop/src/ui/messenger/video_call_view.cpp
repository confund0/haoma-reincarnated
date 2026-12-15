
#include "src/ui/messenger/video_call_view.h"

#include <QKeyEvent>
#include <QLoggingCategory>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <chrono>
#include <memory>
#include <utility>

#include "src/core/contacts.h"
#include "src/core/store_calls.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcVideoView, "haoma.messenger.video")

constexpr int kPad = 12;
constexpr int kMinimizeSide = 32;
constexpr int kMinimizeInset = kPad + 12;
constexpr qreal kCorner = 8;
constexpr int kSelfWidth = 180;
constexpr int kSelfHeight = 240;
constexpr int kSelfGap = 16;
constexpr qreal kSelfCorner = 6;
constexpr int kSelfGlyphPx = 30;
constexpr int kSelfWordsPx = 11;
constexpr int kSelfWordsDrop = 70;
constexpr int kOverlayPx = 16;
constexpr int kPlatePadX = 16;
constexpr int kPlatePadY = 8;
constexpr qreal kPlateCorner = 6;
constexpr int kStageDarker = 115;
constexpr double kMinimizeScale = 0.9;

QRect Fit(const QRect& stage) {
    QSize picture(video::kWidth, video::kHeight);
    picture.scale(stage.size(), Qt::KeepAspectRatio);
    QRect fitted(QPoint(), picture);
    fitted.moveCenter(stage.center());
    return fitted;
}

}  

VideoCallView::VideoCallView(const CallsPart* calls, QWidget* parent)
    : QWidget(parent),
      calls_(calls),
      theme_(&theme::DefaultTheme()),
      minimize_(new GlyphButton({.codePoint = callwidgets::kMinimize, .scale = kMinimizeScale}, this)),
      tick_(new QTimer(this)) {
    setObjectName(QStringLiteral("messengerVideoCall"));
    setFocusPolicy(Qt::StrongFocus);
    minimize_->setObjectName(QStringLiteral("messengerVideoMinimize"));
    minimize_->setFixedSize(kMinimizeSide, kMinimizeSide);
    minimize_->setToolTip(QStringLiteral("Minimize"));
    minimize_->setAccessibleName(minimize_->toolTip());
    tick_->setInterval(kTickMs);
    connect(tick_, &QTimer::timeout, this, &VideoCallView::Tick);
    connect(minimize_, &QAbstractButton::clicked, this, &VideoCallView::MinimizeWanted);
    SetTheme(*theme_);
}

void VideoCallView::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    minimize_->SetLook(theme::Color(theme, theme::Role::FgPrimary), theme::Color(theme, theme::Role::BgBar), QColor());
    update();
}

void VideoCallView::Show(const QString& callId) {
    if (callId != callId_) {
        qCDebug(lcVideoView) << "video view shows call" << callId;
    }
    callId_ = callId;
    Clear();
    connecting_ = true;
    if (isVisible()) {
        Tick();
    }
    update();
}

QString VideoCallView::Overlay() const {
    if (cameraOff_) {
        return QStringLiteral("Camera off");
    }
    if (connecting_) {
        return QStringLiteral("Connecting…");
    }
    if (image_.isNull()) {
        return QStringLiteral("No video");
    }
    return sync_.Syncing() ? QStringLiteral("Syncing audio…") : QString();
}

QString VideoCallView::OwnWords() const {
    if (calls_->cameraFailed.contains(callId_)) {
        return QStringLiteral("No camera");
    }
    if (calls_->videoMuted.contains(callId_)) {
        return QStringLiteral("Camera off");
    }
    return {};
}

QRect VideoCallView::OwnBox() const {
    const QRect stage = rect().adjusted(kPad, kPad, -kPad, -kPad);
    return {stage.right() - kSelfGap - kSelfWidth, stage.bottom() - kSelfGap - kSelfHeight, kSelfWidth, kSelfHeight};
}

bool VideoCallView::TickOwn() {
    const std::shared_ptr<video::FrameSlot> slot = frames_ == nullptr ? nullptr : frames_->own.value(callId_);
    const QString words = OwnWords();
    bool changed = words != ownWords_;
    ownWords_ = words;
    if (!words.isEmpty() || slot == nullptr) {
        changed = changed || !ownImage_.isNull();
        ownImage_ = QImage();
        ownSeen_ = 0;
        if (slot != nullptr) {
            static_cast<void>(slot->TakeNewer(ownSeen_));
        }
    } else if (std::optional<QImage> newer = slot->TakeNewer(ownSeen_)) {
        ownImage_ = std::move(*newer);
        changed = true;
    }
    return changed;
}

void VideoCallView::Tick() {
    const std::shared_ptr<video::FrameSlot> slot = frames_ == nullptr ? nullptr : frames_->peer.value(callId_);
    const bool connecting = slot == nullptr;
    const bool cameraOff = calls_->peerCameraOff.contains(callId_);
    bool changed = connecting != connecting_ || cameraOff != cameraOff_;
    connecting_ = connecting;
    cameraOff_ = cameraOff;
    if (cameraOff || connecting) {
        changed = changed || !image_.isNull();
        image_ = QImage();
        if (slot != nullptr) {
            sync_.PassOver(*slot);
        } else {
            sync_.Reset(contacts::ShortId(callId_));
        }
    } else {
        const bool syncing = sync_.Syncing();
        const auto sample = calls_->clockSamples.constFind(callId_);
        const ClockSample* latest = sample == calls_->clockSamples.cend() ? nullptr : &sample.value();
        const auto steady = std::chrono::steady_clock::now().time_since_epoch();
        if (std::optional<QImage> picked =
                sync_.Next(*slot, latest, std::chrono::duration_cast<std::chrono::nanoseconds>(steady).count())) {
            image_ = std::move(*picked);
            changed = true;
        }
        changed = changed || syncing != sync_.Syncing();
    }
    if (TickOwn() || changed) {
        update();
    }
}

void VideoCallView::Clear() {
    image_ = QImage();
    sync_.Reset(contacts::ShortId(callId_));
    ownImage_ = QImage();
    ownSeen_ = 0;
}

void VideoCallView::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QColor page = theme::Color(*theme_, theme::Role::BgBase);
    painter.fillRect(rect(), page);
    const QRect stage = rect().adjusted(kPad, kPad, -kPad, -kPad);
    if (stage.width() <= 0 || stage.height() <= 0) {
        return;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(page.darker(kStageDarker));
    painter.drawRoundedRect(QRectF(stage), kCorner, kCorner);
    const QRect picture = Fit(stage);
    if (!image_.isNull()) {
        painter.drawImage(picture, image_);
    }
    if (const QString words = Overlay(); !words.isEmpty()) {
        QFont font = this->font();
        font.setPixelSize(kOverlayPx);
        painter.setFont(font);
        QRect plate = QFontMetrics(font).boundingRect(words).adjusted(-kPlatePadX, -kPlatePadY, kPlatePadX, kPlatePadY);
        plate.moveCenter(picture.center());
        if (image_.isNull()) {
            painter.setBrush(page);
            painter.drawRoundedRect(QRectF(plate), kPlateCorner, kPlateCorner);
        }
        painter.setPen(theme::Color(*theme_, theme::Role::FgPrimary));
        painter.drawText(plate, Qt::AlignCenter, words);
    }
    PaintOwn(painter);
}

void VideoCallView::PaintOwn(QPainter& painter) const {
    const QRect self = OwnBox();
    painter.setPen(QPen(theme::Color(*theme_, theme::Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, theme::Role::BgBar));
    painter.drawRoundedRect(QRectF(self), kSelfCorner, kSelfCorner);
    const QString words = OwnWords();
    if (words.isEmpty()) {
        if (ownImage_.isNull()) {
            return;
        }
        QSize size = ownImage_.size();
        size.scale(self.size(), Qt::KeepAspectRatio);
        QRect fitted(QPoint(), size);
        fitted.moveCenter(self.center());
        painter.save();
        QPainterPath box;
        box.addRoundedRect(QRectF(self), kSelfCorner, kSelfCorner);
        painter.setClipPath(box);
        painter.translate(fitted.x() + fitted.width(), fitted.y());
        painter.scale(-1, 1);
        painter.drawImage(QRect(QPoint(), fitted.size()), ownImage_);
        painter.restore();
        return;
    }
    QFont icon = font();
    icon.setFamily(callwidgets::IconFamily());
    icon.setWeight(QFont::Black);
    icon.setPixelSize(kSelfGlyphPx);
    painter.setFont(icon);
    painter.setPen(theme::Color(*theme_, theme::Role::FgDim));
    painter.drawText(self.adjusted(0, 0, 0, -kSelfWordsDrop / 2), Qt::AlignCenter, QString(QChar(callwidgets::kVideoSlash)));
    QFont small = font();
    small.setPixelSize(kSelfWordsPx);
    painter.setFont(small);
    painter.drawText(self.adjusted(0, kSelfWordsDrop, 0, 0), Qt::AlignCenter, words);
}

void VideoCallView::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    tick_->start();
    Tick();
}

void VideoCallView::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    tick_->stop();
    Clear();
}

void VideoCallView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        qCDebug(lcVideoView) << "video view minimized by Escape, call" << callId_;
        emit MinimizeWanted();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void VideoCallView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    minimize_->move(width() - kMinimizeInset - kMinimizeSide, kMinimizeInset);
    minimize_->raise();
}

}  
