
#include <QApplication>
#include <QHash>
#include <QLabel>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QTimer>

#include <algorithm>

#include "src/core/calls.h"
#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/core/store.h"
#include "src/ui/messenger/call_popups.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/messenger/chat_list.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/messenger_page.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcMessenger, "haoma.messenger")

QString PeerName(const Store& store, const CallError& error) {
    QString peerId;
    if (const auto call = store.calls.live.constFind(error.callId); call != store.calls.live.cend()) {
        peerId = call->peerId;
    } else if (const auto chat = std::ranges::find(store.chats.rows, error.chatId, &ChatEntry::chatId);
               chat != store.chats.rows.cend()) {
        peerId = chat->peerId;
    }
    if (peerId.isEmpty()) {
        return contacts::ShortId(error.chatId);
    }
    const auto peer = std::ranges::find(store.contacts.rows, peerId, &PeerEntry::id);
    return peer == store.contacts.rows.cend() ? contacts::ShortId(peerId) : contacts::Label(*peer);
}

}  

void MessengerPage::WireCalls() {
    connect(chatView_, &ChatView::CallWanted, this, [this](const QString& chatId, bool video) {
        send_(person_actions::kCall, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("video"), video}});
    });
    connect(chatView_, &ChatView::HangUpWanted, this, [this](const QString& callId) {
        send_(person_actions::kHangUp, {{QStringLiteral("call_id"), callId}});
    });
    connect(chatView_, &ChatView::MuteWanted, this, [this](const QString& callId) {
        send_(person_actions::kMute, {{QStringLiteral("call_id"), callId}});
    });
    connect(chatView_, &ChatView::CameraWanted, this, [this](const QString& callId) {
        send_(person_actions::kCamera, {{QStringLiteral("call_id"), callId}});
    });
    connect(chatView_, &ChatView::AudioRouteWanted, this, [this](const QString& stream, const QString& device) {
        send_(person_actions::kRoute, {{QStringLiteral("stream"), stream}, {QStringLiteral("device"), device}});
    });
    connect(chatView_, &ChatView::AnswerWanted, this, [this](const QString& callId) {
        send_(person_actions::kAnswer, {{QStringLiteral("call_id"), callId}});
    });
    connect(chatView_, &ChatView::AudioVolumeWanted, this, [this](const QString& stream, double volume) {
        send_(person_actions::kAudioVolume, {{QStringLiteral("stream"), stream}, {QStringLiteral("volume"), volume}});
    });
    connect(chatView_, &ChatView::SoundLevelsWanted, this, [this](bool show) {
        send_(person_actions::kSoundLevels, {{QStringLiteral("show"), show}});
    });
    connect(chatView_, &ChatView::OpenChatWanted, this, &MessengerPage::OpenChatToType);
    connect(ring_, &RingPopup::AnswerWanted, this, [this](const QString& callId) {
        send_(person_actions::kAnswer, {{QStringLiteral("call_id"), callId}});
    });
    connect(ring_, &RingPopup::DeclineWanted, this, [this](const QString& callId) {
        send_(person_actions::kDecline, {{QStringLiteral("call_id"), callId}});
    });
    connect(ring_, &RingPopup::SilenceWanted, this, [this](const QString& callId) {
        send_(person_actions::kSilence, {{QStringLiteral("call_id"), callId}});
    });
}

void MessengerPage::ShowPeaks(const AudioPeaks& peaks) { chatView_->ShowPeaks(peaks); }

void MessengerPage::SetVideoFrames(const video::CallFrames* frames) { chatView_->SetVideoFrames(frames); }

void MessengerPage::PhoneClicked(const ChatEntry& chat, const QPoint& globalPos) {
    const QHash<QString, calls::PeerCall> peerCalls = calls::PeerCalls(store_->calls);
    const auto call = peerCalls.constFind(chat.peerId);
    if (call != peerCalls.cend() && call->mark == calls::CallMark::RingingIn) {
        qCDebug(lcMessenger) << "phone of chat" << contacts::ShortId(chat.chatId) << "clicked while it rings in;"
                             << "the chat opened only";
        return;
    }
    if (call != peerCalls.cend()) {
        qCDebug(lcMessenger) << "hang up asked on the phone of chat" << contacts::ShortId(chat.chatId) << "call"
                             << call->callId;
        send_(person_actions::kHangUp, {{QStringLiteral("call_id"), call->callId}});
        return;
    }
    qCDebug(lcMessenger) << "start popup opened on the phone of chat" << contacts::ShortId(chat.chatId);
    auto* popup = new StartCallPopup(chat.chatId, *theme_, this);
    connect(popup, &StartCallPopup::Picked, this, [this, peerId = chat.peerId](const QString& chatId, bool video) {
        if (std::ranges::find(store_->chats.rows, chatId, &ChatEntry::chatId) == store_->chats.rows.cend() ||
            calls::PeerCalls(store_->calls).contains(peerId)) {
            qCDebug(lcMessenger) << "start popup pick for chat" << contacts::ShortId(chatId)
                                 << "dropped: the chat went or its peer has a call by now";
            return;
        }
        qCDebug(lcMessenger) << "call asked on the phone of chat" << contacts::ShortId(chatId)
                             << (video ? "video" : "voice");
        send_(person_actions::kCall, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("video"), video}});
    });
    popup->adjustSize();
    popup->move(globalPos);
    popup->show();
}

void MessengerPage::FollowCalls() {
    const CallsPart& calls = store_->calls;
    chatModel_->FollowCalls(calls::PeerCalls(calls));
    if (ContactsTab* contactsTab = Contacts()) {
        contactsTab->FollowCalls();
    }
    const CallEntry* ringing = calls::RingingIn(calls);
    const bool accepted = calls::AnyAccepted(*store_);
    if (ringing == nullptr) {
        if (!ring_->isHidden()) {
            ring_->Close();
        }
    } else {
        const auto peer = std::ranges::find(store_->contacts.rows, ringing->peerId, &PeerEntry::id);
        const QString from =
            peer == store_->contacts.rows.cend() ? contacts::ShortId(ringing->peerId) : contacts::Label(*peer);
        if (ring_->Ring(ringing->callId, ringing->modalities.contains(QLatin1StringView(calls::kModalityVideo)),
                        from, accepted) &&
            window()->isVisible() && !window()->isActiveWindow()) {
            QApplication::alert(window());
            qCDebug(lcMessenger) << "ring alert, call" << ringing->callId;
        }
    }
    if (calls.statusCount != shownCallStatus_) {
        shownCallStatus_ = calls.statusCount;
        statusWords_->setText(calls.statusWords);
        statusClear_->start();
        qCDebug(lcMessenger) << "call status line shown:" << shownCallStatus_;
    }
    const CallError& error = calls.error;
    if (error.count == shownCallError_) {
        return;
    }
    shownCallError_ = error.count;
    if (!ring_->isHidden() && ring_->CallId() == error.callId) {
        ring_->ShowWords(error.words);
    } else if (!chatView_->ShowCallWords(error)) {
        statusWords_->setText(QStringLiteral("%1: %2").arg(PeerName(*store_, error), error.words));
        statusClear_->start();
    }
    qCDebug(lcMessenger) << "call error words shown:" << shownCallError_ << "call" << error.callId << "chat"
                         << contacts::ShortId(error.chatId);
}

}  
