
#include "src/app/app.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QJsonObject>

#include <memory>
#include <string_view>
#include <utility>

#include "src/core/calls.h"
#include "src/core/contacts.h"
#include "src/core/ring.h"
#include "src/ui/cover_window.h"

namespace haoma::desktop {

void App::FollowCallHoldTimer() {
    const HeldLock& held = store_.calls.held;
    if (held.verb.isEmpty()) {
        callHoldTimer_.stop();
        return;
    }
    if (callHoldSerial_ != held.serial) {
        callHoldSerial_ = held.serial;
        qCDebug(lcApp) << "call hold" << held.serial << ": the keeper verb goes at the latest in"
                       << kCallHoldWait.count() << "ms";
        callHoldTimer_.start();
    }
}

void App::FollowCallWatchTimer() {
    const bool wanted = calls::AnyAccepted(store_);
    if (wanted && !callWatchTimer_.isActive()) {
        qCDebug(lcApp) << "call watch timer on";
        callWatchTimer_.start();
    } else if (!wanted && callWatchTimer_.isActive()) {
        qCDebug(lcApp) << "call watch timer off";
        callWatchTimer_.stop();
    }
}

void App::FollowKeepAwake() {
    const bool wanted = calls::KeepAwakeWanted(store_, QDateTime::currentMSecsSinceEpoch());
    if (wanted == keepAwake_ || system_ == nullptr) {
        return;
    }
    keepAwake_ = wanted;
    system_->KeepAwake(wanted);
}

void App::FollowAudioRoute() {
    const bool wanted = store_.lock.screen == screens::Screen::Messenger && calls::AnyAccepted(store_);
    if (wanted && route_ == nullptr) {
        qCDebug(lcApp) << "audio route on";
        route_ = AudioRoute::Start([this](const QJsonObject& devices) {
            dispatcher_->OnAction(Source::System, system_events::kAudioDevices, devices);
            AfterInput();
        });
    } else if (!wanted && route_ != nullptr) {
        qCDebug(lcApp) << "audio route off";
        route_->Stop();
        QObject::disconnect(route_.get(), &AudioRoute::Changed, nullptr, nullptr);
        QCoreApplication::removePostedEvents(route_.get(), QEvent::MetaCall);
        route_.release()->deleteLater();
    }
}

void App::FollowRoute() {
    if (store_.calls.route.moves == routeMoves_) {
        return;
    }
    routeMoves_ = store_.calls.route.moves;
    if (route_ == nullptr) {
        qCDebug(lcApp) << "route: no audio route runs; nothing moved";
        return;
    }
    route_->Move(store_.calls.route.wanted);
}

void App::FollowVolume() {
    if (store_.calls.route.volumes == routeVolumes_) {
        return;
    }
    routeVolumes_ = store_.calls.route.volumes;
    if (route_ == nullptr) {
        qCDebug(lcApp) << "volume: no audio route runs; nothing set";
        return;
    }
    route_->SetVolume(store_.calls.route.volume);
}

void App::FollowLevels() {
    const bool wanted = route_ != nullptr && store_.calls.showLevels;
    if (wanted == levelsTimer_.isActive()) {
        return;
    }
    qCDebug(lcApp) << "sound levels" << (wanted ? "on" : "off");
    if (route_ != nullptr) {
        route_->Meter(wanted);
    }
    if (wanted) {
        levelsTimer_.start();
    } else {
        levelsTimer_.stop();
    }
}

void App::StartRing() {
    ringOut_ = RingOut::Make();
    if (ringOut_ == nullptr) {
        return;
    }
    const auto send = [this](std::string_view action, const QString& callId) {
        dispatcher_->OnAction(Source::Person, action, QJsonObject{{QStringLiteral("call_id"), callId}});
        AfterInput();
    };
    RingOut* out = ringOut_.get();
    QObject::connect(out, &RingOut::AnswerWanted, out,
                     [send](const QString& callId) { send(person_actions::kAnswer, callId); });
    QObject::connect(out, &RingOut::DeclineWanted, out,
                     [send](const QString& callId) { send(person_actions::kDecline, callId); });
    QObject::connect(out, &RingOut::SilenceWanted, out,
                     [send](const QString& callId) { send(person_actions::kSilence, callId); });
    QObject::connect(out, &RingOut::WindowWanted, out, [this](const QByteArray& token) {
        qCDebug(lcApp) << "ring: the window comes up";
        RaiseWindow(token);
    });
}

void App::FollowRing() {
    const ring::Decision decision = ring::Decide(store_);
    if (!decision.callId.isEmpty() && (decision.callId != ringLogged_ || decision.skip != ringSkip_)) {
        const QString call = contacts::ShortId(decision.callId);
        if (decision.plan) {
            qCInfo(lcApp).noquote() << "ring: call" << call << "sender=" << !decision.plan->label.isEmpty()
                                    << "ring=" << decision.plan->loop << "buttons=" << decision.plan->buttons;
        } else {
            qCInfo(lcApp).noquote() << "ring: skip call" << call << "reason=" << decision.skip;
        }
    }
    ringLogged_ = decision.callId;
    ringSkip_ = decision.skip;
    if (ringOut_ == nullptr) {
        return;
    }
    if (decision.plan) {
        ringOut_->Show(*decision.plan);
    } else {
        ringOut_->Stop();
    }
}

void App::FollowVideo() {
    FollowVideoSide(store_.calls.vidUnix, VideoSide::Peer, videoFrames_.peer, peerReaders_);
    FollowVideoSide(store_.calls.camUnix, VideoSide::Own, videoFrames_.own, ownReaders_);
    video::DropCameraOff(videoFrames_.peer, store_.calls.peerCameraOff);
}

void App::FollowVideoSide(const QHash<QString, QString>& names, VideoSide side, video::Frames& frames,
                          VideoReaders& readers) {
    const bool messenger = store_.lock.screen == screens::Screen::Messenger;
    const CallsPart& part = store_.calls;
    for (auto reader = readers.running.begin(); reader != readers.running.end();) {
        if (messenger && part.live.contains(reader->first)) {
            ++reader;
            continue;
        }
        frames.remove(reader->first);
        reader = readers.running.erase(reader);
    }
    frames.removeIf([&part](const video::Frames::iterator& slot) { return !part.live.contains(slot.key()); });
    readers.tried.removeIf([&part](const QString& callId) { return !part.live.contains(callId); });
    if (!messenger) {
        return;
    }
    for (auto name = names.cbegin(); name != names.cend(); ++name) {
        if (!part.live.contains(name.key())) {
            continue;
        }
        if (!frames.contains(name.key())) {
            frames.insert(name.key(),
                          std::make_shared<video::FrameSlot>(side == VideoSide::Peer ? video::kRingFrames : 1));
        }
        if (readers.tried.contains(name.key())) {
            continue;
        }
        readers.tried.insert(name.key());
        std::unique_ptr<VideoReader> reader = VideoReader::Start(name.key(), name.value(), side, frames.value(name.key()));
        if (reader != nullptr) {
            readers.running.emplace(name.key(), std::move(reader));
        }
    }
}

}  
