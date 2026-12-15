
#include "src/core/dispatcher_calls.h"

#include <QDateTime>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string_view>

#include "src/core/calls.h"
#include "src/core/events_map.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcDispatch, "haoma.dispatch")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

qint64 NowMs() { return QDateTime::currentMSecsSinceEpoch(); }

constexpr auto kHoldOrder = std::to_array<std::string_view>({keeper::kResetTor, keeper::kIdle, keeper::kLock});

std::size_t HoldRank(const QString& verb) {
    const auto found = std::ranges::find_if(kHoldOrder, [&](std::string_view word) { return ToQString(word) == verb; });
    return static_cast<std::size_t>(std::ranges::distance(kHoldOrder.begin(), found));
}

}  

namespace dispatcher_calls {

bool OnCall(Store& store, const Incoming& in) { return calls::AskStart(store, in.body); }

bool OnCallStarted(Store& store, const Incoming& in) { return calls::TakeStarted(store, in.id, in.body); }

bool OnCallResponded(Store& store, const Incoming& in) { return calls::TakeResponded(store, in.id); }

bool OnCallStateChanged(Store& store, const Incoming& in) { return calls::TakeState(store, in.body); }

bool OnCallControlled(Store& store, const Incoming& in) { return calls::TakeControlled(store, in.id, in.body); }

bool OnCallStreamEvent(Store& store, const Incoming& in) {
    return calls::TakeStreamEvent(store, {.body = in.body, .nowMs = NowMs()});
}

bool OnCallStreamRawTransport(Store& store, const Incoming& in) { return calls::TakeRawTransport(store, in.body); }

bool OnCallClockSample(Store& store, const Incoming& in) { return calls::TakeClockSample(store, in.body); }

bool OnCallWatchTick(Store& store, const Incoming& in) {
    const QJsonValue now = in.body.value(QLatin1StringView("now"));
    return calls::Tick(store, now.isDouble() ? now.toInteger() : NowMs());
}

bool OnAudioDevices(Store& store, const Incoming& in) { return calls::TakeDevices(store, in.body, NowMs()); }

bool OnRoute(Store& store, const Incoming& in) { return calls::AskRoute(store, in.body, NowMs()); }

bool OnAudioVolume(Store& store, const Incoming& in) { return calls::AskVolume(store, in.body, NowMs()); }

bool OnSoundLevels(Store& store, const Incoming& in) { return calls::SetShowLevels(store, in.body); }

bool OnSilence(Store& store, const Incoming& in) { return calls::Silence(store, in.body); }

std::optional<QJsonObject> BuildStartCall(const Store& store, const Incoming& trigger) {
    return calls::StartPayload(store, trigger.body);
}

std::optional<QJsonObject> BuildRespondCall(const Store& store, const Incoming& trigger) {
    const std::string_view name = trigger.row == nullptr ? std::string_view() : trigger.row->name;
    std::string_view action;
    std::string_view reason;
    if (name == system_events::kCallWatchTick) {
        action = calls::kActionEnd;
        reason = calls::kReasonAutoHangup;
    } else if (name == person_actions::kAnswer) {
        action = calls::kActionAccept;
    } else if (name == person_actions::kDecline) {
        action = calls::kActionReject;
    } else if (name == person_actions::kHangUp) {
        action = calls::kActionEnd;
    } else {
        qCDebug(lcDispatch).noquote() << "respond_call: no answer, decline or hang up; not sent";
        return std::nullopt;
    }
    return calls::RespondPayload(
        store,
        {.callId = trigger.body.value(QLatin1StringView("call_id")).toString(), .action = action, .reason = reason});
}

std::optional<QJsonObject> BuildCallControl(const Store& store, const Incoming& trigger) {
    const std::string_view name = trigger.row == nullptr ? std::string_view() : trigger.row->name;
    if (name == person_actions::kCamera) {
        return calls::CameraPayload(store, trigger.body);
    }
    return calls::MutePayload(store, trigger.body);
}

}  

bool Dispatcher::HoldForCalls(std::string_view verb, const Incoming& trigger) {
    const bool panic = verb == keeper::kPanic;
    const QString name = ToQString(verb);
    if (releasingHold_ || (!panic && HoldRank(name) == kHoldOrder.size())) {
        return false;
    }
    if (verb == keeper::kResetTor && !store_->status.resetId.isEmpty()) {
        return false;
    }
    HeldLock& held = store_->calls.held;
    if (!held.verb.isEmpty()) {
        if (panic) {
            qCDebug(lcDispatch).noquote() << "held keeper verb" << held.verb << "of hold" << held.serial
                                          << "dropped: panic came";
            heldLockMoved_ = IsLock(held.verb);
            held.verb.clear();
            held.args = {};
            held.waits.clear();
            return false;
        }
        if (HoldRank(name) <= HoldRank(held.verb)) {
            qCDebug(lcDispatch).noquote() << "out keeper" << name << ": the held" << held.verb << "is kept; not sent";
            return true;
        }
        if (held.verb == ToQString(keeper::kResetTor)) {
            qCDebug(lcDispatch).noquote() << "held reset_tor dropped: the lock" << name << "goes instead";
        } else {
            qCDebug(lcDispatch).noquote() << "held keeper verb" << held.verb << "->" << name;
        }
        if (IsLock(name) && !IsLock(held.verb)) {
            CountLockSent();
        }
        held.verb = name;
        held.args = trigger.body;
        return true;
    }
    if (!actionAtMessenger_) {
        return false;
    }
    const QStringList due = calls::EndsDue(*store_);
    if (due.isEmpty() && !calls::StartOut(*store_)) {
        return false;
    }
    held.verb = name;
    held.args = trigger.body;
    ++held.serial;
    qCDebug(lcDispatch).noquote() << "out keeper" << name << ": ends for" << due.size() << "calls first";
    SendCallEnds(due);
    if (panic || calls::HoldDone(*store_)) {
        qCDebug(lcDispatch).noquote() << "out keeper" << name << ": not held,"
                                      << (panic ? "panic is never held" : "no end is out");
        held.verb.clear();
        held.args = {};
        held.waits.clear();
        return false;
    }
    qCDebug(lcDispatch).noquote() << "out keeper" << held.verb << ": held, hold" << held.serial << "waits for"
                                  << held.waits.size() << "ends" << (calls::StartOut(*store_) ? "and a start" : "");
    if (IsLock(held.verb)) {
        CountLockSent();
    }
    return true;
}

void Dispatcher::SendCallEnds(const QStringList& callIds) {
    const Row* hangUp = RowOf(Source::Person, Kind::Action, person_actions::kHangUp);
    for (const QString& callId : callIds) {
        Incoming end;
        end.row = hangUp;
        end.body.insert(QLatin1StringView("call_id"), callId);
        Send(Source::Haoma, wire::kRespondCall, end);
    }
}

void Dispatcher::SendAutoEnds() {
    const QStringList due = calls::TakeAutoEnds(*store_);
    const Row* tick = RowOf(Source::System, Kind::Action, system_events::kCallWatchTick);
    for (const QString& callId : due) {
        Incoming end;
        end.row = tick;
        end.body.insert(QLatin1StringView("call_id"), callId);
        Send(Source::Haoma, wire::kRespondCall, end);
    }
}

void Dispatcher::ReleaseHeldLock(const char* why) {
    HeldLock& held = store_->calls.held;
    if (held.verb.isEmpty()) {
        return;
    }
    const std::size_t rank = HoldRank(held.verb);
    Incoming trigger;
    trigger.body = held.args;
    qCDebug(lcDispatch).noquote() << "held keeper verb" << held.verb << "of hold" << held.serial << "goes:" << why;
    held.verb.clear();
    held.args = {};
    held.waits.clear();
    if (rank >= kHoldOrder.size()) {
        return;
    }
    const std::string_view verb = kHoldOrder.at(rank);
    heldLockMoved_ = IsLock(ToQString(verb));
    releasingHold_ = true;
    Send(Source::Keeper, verb, trigger);
    releasingHold_ = false;
    heldLockMoved_ = false;
    if (listener_) {
        listener_(Part::Calls, {});
    }
}

void Dispatcher::FollowCallHold() {
    if (!store_->calls.held.verb.isEmpty() && calls::HoldDone(*store_)) {
        ReleaseHeldLock("nothing waits");
    }
}

}  
