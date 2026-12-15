
#include "src/core/devicelink_actions.h"

#include <QLatin1StringView>
#include <QLoggingCategory>

#include "src/core/devicelink.h"
#include "src/core/events_map.h"

namespace haoma::desktop::devicelink {
namespace {

Q_LOGGING_CATEGORY(lcLinkedAction, "haoma.devicelink")

namespace wire = haoma::wire;

constexpr qint64 kSecondsPerMinute = 60;
constexpr qint64 kMinutesPerHour = 60;
constexpr int kClockDigits = 2;
constexpr int kDecimal = 10;

int KindTag(LinkedActionKind kind) { return static_cast<int>(kind); }

std::string_view RequestOf(LinkedActionKind kind) {
    switch (kind) {
        case LinkedActionKind::Verify:
            return wire::kVerifyDestroyPIN;
        case LinkedActionKind::Unlink:
        case LinkedActionKind::Destroy:
            return wire::kUnlinkDevice;
        case LinkedActionKind::StopWaiting:
            return wire::kStopDestroyWaiting;
        case LinkedActionKind::None:
            break;
    }
    return {};
}

qint64 TimeoutOf(LinkedActionKind kind) {
    switch (kind) {
        case LinkedActionKind::Verify:
            return kVerifyTimeoutMs;
        case LinkedActionKind::Unlink:
        case LinkedActionKind::Destroy:
            return kDestroyTimeoutMs;
        case LinkedActionKind::StopWaiting:
        case LinkedActionKind::None:
            break;
    }
    return kRequestTimeoutMs;
}

QString NoAnswerLine(LinkedActionKind kind) {
    switch (kind) {
        case LinkedActionKind::Verify:
            return QString::fromUtf8(kVerifyDaemonNoAnswer);
        case LinkedActionKind::Unlink:
            return QString::fromUtf8(kUnlinkDaemonNoAnswer);
        case LinkedActionKind::Destroy:
            return QString::fromUtf8(kDestroyDaemonNoAnswer);
        case LinkedActionKind::StopWaiting:
        case LinkedActionKind::None:
            break;
    }
    return QString::fromUtf8(kStopWaitingFailed);
}

QString NotTheAnswerLine(LinkedActionKind kind) {
    switch (kind) {
        case LinkedActionKind::Verify:
            return QString::fromUtf8(kVerifyNotSent);
        case LinkedActionKind::Unlink:
        case LinkedActionKind::Destroy:
            return QString::fromUtf8(kUnlinkNotDone);
        case LinkedActionKind::StopWaiting:
        case LinkedActionKind::None:
            break;
    }
    return QString::fromUtf8(kStopWaitingFailed);
}

void Finish(LinkedAction& action, const QString& note, bool cardGone = false) {
    action.noteKind = action.kind;
    action.note = note;
    action.cardGone = cardGone;
    action.kind = LinkedActionKind::None;
    action.pin.clear();
    action.want = false;
    action.ask = AskOut{};
}

bool Matches(const LinkedAction& action, const QString& requestId) {
    return action.kind != LinkedActionKind::None && !action.ask.id.isEmpty() && action.ask.id == requestId;
}

bool IsLinked(const LinkedDevicesPart& part, const QString& peerId) {
    if (peerId.isEmpty() || !part.devices) {
        return false;
    }
    for (const LinkedDevice& device : *part.devices) {
        if (device.peerId == peerId) {
            return true;
        }
    }
    return false;
}

struct Press {
    LinkedActionKind kind = LinkedActionKind::None;
    QString peerId;
    QString pin;
};

bool Begin(Store& store, const Press& press) {
    const LinkedActionKind kind = press.kind;
    const QString& peerId = press.peerId;
    const QString& pin = press.pin;
    LinkedDevicesPart& part = store.linkedDevices;
    if (part.run && kind != LinkedActionKind::StopWaiting) {
        qCDebug(lcLinkedAction) << "action" << KindTag(kind) << "ignored; a run stands";
        return false;
    }
    if (ActionBusy(part)) {
        qCDebug(lcLinkedAction) << "action" << KindTag(kind) << "refused; another is out";
        return false;
    }
    LinkedAction& action = part.action;
    action.peerId = peerId;
    action.noteKind = kind;
    action.cardGone = false;
    if (!store.session.haomaConnected) {
        action.note = QString::fromUtf8(kNoDaemon);
        qCDebug(lcLinkedAction) << "action" << KindTag(kind) << "refused; haoma not connected";
        return true;
    }
    const bool withPin = kind == LinkedActionKind::Verify || kind == LinkedActionKind::Destroy;
    const QString trimmed = pin.trimmed();
    if (withPin && !FourDigits(trimmed)) {
        action.note = QString::fromUtf8(kPinFourDigits);
        qCDebug(lcLinkedAction) << "action" << KindTag(kind) << "refused; the PIN is not four digits";
        return true;
    }
    action.kind = kind;
    action.pin = withPin ? trimmed : QString();
    action.want = true;
    action.ask = AskOut{};
    ForgetActionNote(action);
    qCDebug(lcLinkedAction) << "action" << KindTag(kind) << "wanted";
    return true;
}

}  

QString ActionLabel(LinkedActionKind kind) {
    switch (kind) {
        case LinkedActionKind::Verify:
            return QString::fromUtf8(kActionVerify);
        case LinkedActionKind::Unlink:
            return QString::fromUtf8(kActionUnlink);
        case LinkedActionKind::Destroy:
            return QString::fromUtf8(kActionDestroy);
        case LinkedActionKind::StopWaiting:
            return QString::fromUtf8(kActionStopWaiting);
        case LinkedActionKind::None:
            break;
    }
    return {};
}

QString BusyLine(LinkedActionKind kind) { return ActionLabel(kind) + QStringLiteral(": waiting for the answer."); }

QString UnlinkConfirmText(const QString& peerId) {
    return QStringLiteral(
               "Unlink %1?\n\nThis device stops treating it as one of yours. That device keeps everything it "
               "already holds.\n\nThe link cannot be undone. Linking again sets a new destroy PIN.")
        .arg(ShortPeerId(peerId));
}

QString DestroyConfirmText(const QString& peerId) {
    return QStringLiteral(
               "Destroy %1?\n\nThat device is told to erase everything and return to first-run. It loses its reach "
               "and its data. This device unlinks it either way.\n\nIt cannot be undone. A device that is switched "
               "off cannot be erased, and a wrong PIN changes nothing.")
        .arg(ShortPeerId(peerId));
}

QString DestroyWaitRemaining(qint64 deadline, qint64 now) {
    const qint64 left = deadline - now;
    if (left <= 0) {
        return QStringLiteral("00:00");
    }
    const qint64 minutes = (left + kSecondsPerMinute - 1) / kSecondsPerMinute;
    return QStringLiteral("%1:%2")
        .arg(minutes / kMinutesPerHour, kClockDigits, kDecimal, QLatin1Char('0'))
        .arg(minutes % kMinutesPerHour, kClockDigits, kDecimal, QLatin1Char('0'));
}

QString DestroyWaitText(const QString& remaining) {
    return QStringLiteral(
               "Holding this device's address another %1 so that device can be told it was removed.\n\nIt is "
               "already off this identity. If it was switched off when you destroyed it, this is how it finds out "
               "and erases itself — the first time it reaches this device.\n\nUntil the window ends you cannot link "
               "another device, because you can only have one.\n\nStopping now lets you link a new device. It does "
               "not undo the destroy, and that device will never be told, so whether it erased itself stays "
               "unknown.")
        .arg(remaining);
}

QString VerifyOutcome(const QJsonObject& body) {
    const QString reason = body.value(QLatin1StringView("reason")).toString();
    if (!reason.isEmpty()) {
        return VerifyReasonLine(reason);
    }
    if (!body.value(QLatin1StringView("answered")).toBool()) {
        return QString::fromUtf8(kVerifyNoAnswer);
    }
    if (!body.value(QLatin1StringView("verified")).toBool()) {
        return QString::fromUtf8(kVerifyRefused);
    }
    return QString::fromUtf8(kVerifyAccepted);
}

QString UnlinkOutcome(const QJsonObject& body, bool destroy) {
    const QString reason = body.value(QLatin1StringView("reason")).toString();
    if (reason == QLatin1StringView("wrong_destroy_pin")) {
        return QString::fromUtf8(kDestroyWrongPin);
    }
    if (reason == QLatin1StringView("no_salt_for_sibling")) {
        return QString::fromUtf8(kDestroyNoDetails);
    }
    if (reason == QLatin1StringView("not_my_device")) {
        return QString::fromUtf8(kUnlinkNotMyDevice);
    }
    if (reason == QLatin1StringView("bad_pin_shape")) {
        return QString::fromUtf8(kPinFourDigits);
    }
    if (!body.value(QLatin1StringView("unlinked")).toBool()) {
        return QString::fromUtf8(kUnlinkNotDone);
    }
    if (!destroy) {
        return QString::fromUtf8(kUnlinkDone);
    }
    if (body.value(QLatin1StringView("receipted")).toBool()) {
        return QString::fromUtf8(kDestroyAnswered);
    }
    if (body.value(QLatin1StringView("sent")).toBool()) {
        return QString::fromUtf8(kDestroySentNoAnswer);
    }
    return QString::fromUtf8(kDestroyNotReached);
}

bool ActionBusy(const LinkedDevicesPart& part) { return part.action.kind != LinkedActionKind::None; }

void ForgetActionNote(LinkedAction& action) {
    action.note.clear();
    action.noteKind = LinkedActionKind::None;
    action.cardGone = false;
}

QString NoteAfterTheCard(const LinkedDevicesPart& part) {
    return part.action.cardGone ? part.action.note : QString();
}

bool Verify(Store& store, const QString& peerId, const QString& pin) {
    if (!IsLinked(store.linkedDevices, peerId)) {
        qCDebug(lcLinkedAction) << "verify ignored; the device is not linked";
        return false;
    }
    return Begin(store, {.kind = LinkedActionKind::Verify, .peerId = peerId, .pin = pin});
}

bool Unlink(Store& store, const QString& peerId) {
    if (!IsLinked(store.linkedDevices, peerId)) {
        qCDebug(lcLinkedAction) << "unlink ignored; the device is not linked";
        return false;
    }
    return Begin(store, {.kind = LinkedActionKind::Unlink, .peerId = peerId, .pin = {}});
}

bool Destroy(Store& store, const QString& peerId, const QString& pin) {
    if (!IsLinked(store.linkedDevices, peerId)) {
        qCDebug(lcLinkedAction) << "destroy ignored; the device is not linked";
        return false;
    }
    return Begin(store, {.kind = LinkedActionKind::Destroy, .peerId = peerId, .pin = pin});
}

bool StopWaiting(Store& store) {
    const std::optional<DestroyGuard>& guard = store.linkedDevices.guard;
    if (!guard || !guard->waiting) {
        qCDebug(lcLinkedAction) << "stop waiting ignored; no destroy is waited on";
        return false;
    }
    return Begin(store, {.kind = LinkedActionKind::StopWaiting, .peerId = guard->waiting->peerId, .pin = {}});
}

std::optional<QJsonObject> UnlinkRequest(const Store& store) {
    const LinkedAction& action = store.linkedDevices.action;
    if (!action.want || (action.kind != LinkedActionKind::Unlink && action.kind != LinkedActionKind::Destroy)) {
        return std::nullopt;
    }
    QJsonObject body{{QStringLiteral("peer_id"), action.peerId}};
    if (action.kind == LinkedActionKind::Destroy) {
        if (action.pin.isEmpty()) {
            return std::nullopt;
        }
        body.insert(QStringLiteral("pin"), action.pin);
    }
    return body;
}

std::optional<QJsonObject> StopWaitingRequest(const Store& store) {
    const LinkedAction& action = store.linkedDevices.action;
    if (!action.want || action.kind != LinkedActionKind::StopWaiting) {
        return std::nullopt;
    }
    return QJsonObject();
}

bool TakeUnlinked(Store& store, const QString& requestId, const QJsonObject& body) {
    LinkedAction& action = store.linkedDevices.action;
    if (!Matches(action, requestId) ||
        (action.kind != LinkedActionKind::Unlink && action.kind != LinkedActionKind::Destroy)) {
        return false;
    }
    const bool destroy = action.kind == LinkedActionKind::Destroy;
    qCDebug(lcLinkedAction) << "unlink_device destroy" << destroy << "unlinked"
                            << body.value(QLatin1StringView("unlinked")).toBool() << "sent"
                            << body.value(QLatin1StringView("sent")).toBool() << "receipted"
                            << body.value(QLatin1StringView("receipted")).toBool() << "reason"
                            << body.value(QLatin1StringView("reason")).toString();
    Finish(action, UnlinkOutcome(body, destroy), body.value(QLatin1StringView("unlinked")).toBool());
    return true;
}

bool TakeWaitingStopped(Store& store, const QString& requestId) {
    LinkedAction& action = store.linkedDevices.action;
    if (!Matches(action, requestId) || action.kind != LinkedActionKind::StopWaiting) {
        return false;
    }
    qCDebug(lcLinkedAction) << "stopped waiting for a destroy receipt";
    Finish(action, QString::fromUtf8(kStopWaitingDone),  true);
    return true;
}

bool ActionWants(const LinkedDevicesPart& part, std::string_view request) {
    return part.action.want && part.action.kind != LinkedActionKind::None && RequestOf(part.action.kind) == request;
}

bool ActionWritten(Store& store, std::string_view request, const QString& requestId, qint64 nowMs) {
    if (!ActionWants(store.linkedDevices, request)) {
        return false;
    }
    LinkedAction& action = store.linkedDevices.action;
    action.want = false;
    action.pin.clear();
    if (requestId.isEmpty()) {
        qCDebug(lcLinkedAction) << "action" << KindTag(action.kind) << "not sent: no answer";
        Finish(action, NoAnswerLine(action.kind));
        return true;
    }
    action.ask = AskOut{.id = requestId, .sentAt = nowMs};
    qCDebug(lcLinkedAction) << "action" << KindTag(action.kind) << "out:" << requestId;
    return true;
}

bool ActionVerified(Store& store, const QString& requestId, const QJsonObject& body) {
    LinkedAction& action = store.linkedDevices.action;
    if (!Matches(action, requestId) || action.kind != LinkedActionKind::Verify) {
        return false;
    }
    qCDebug(lcLinkedAction) << "verify_destroy_pin answered, reason"
                            << body.value(QLatin1StringView("reason")).toString();
    Finish(action, VerifyOutcome(body));
    return true;
}

bool ActionRefused(Store& store, const ErrorAnswer& answer) {
    LinkedAction& action = store.linkedDevices.action;
    const std::string_view request = RequestOf(action.kind);
    if (!Matches(action, answer.requestId) ||
        answer.request != QLatin1StringView(request.data(), static_cast<qsizetype>(request.size()))) {
        return false;
    }
    qCDebug(lcLinkedAction) << "action" << KindTag(action.kind) << "refused:" << answer.code;
    Finish(action, answer.code == QLatin1StringView("no_answer") ? NoAnswerLine(action.kind)
                                                                  : NotTheAnswerLine(action.kind));
    return true;
}

bool ActionTick(Store& store, qint64 nowMs) {
    LinkedAction& action = store.linkedDevices.action;
    if (action.kind == LinkedActionKind::None || action.ask.id.isEmpty() ||
        nowMs - action.ask.sentAt < TimeoutOf(action.kind)) {
        return false;
    }
    qCDebug(lcLinkedAction) << "action" << KindTag(action.kind) << "timed out";
    Finish(action, NoAnswerLine(action.kind));
    return true;
}

bool ActionConnectionLost(Store& store) {
    LinkedAction& action = store.linkedDevices.action;
    if (action.kind == LinkedActionKind::None || action.ask.id.isEmpty()) {
        return false;
    }
    qCDebug(lcLinkedAction) << "action" << KindTag(action.kind) << "lost with the connection";
    Finish(action, NoAnswerLine(action.kind));
    return true;
}

bool ActionLock(Store& store, bool haomaStops) {
    LinkedAction& action = store.linkedDevices.action;
    if (haomaStops) {
        if (action == LinkedAction{}) {
            return false;
        }
        action = LinkedAction{};
        return true;
    }
    if (action.want) {
        qCDebug(lcLinkedAction) << "action" << KindTag(action.kind) << "dropped at a lock before it went";
        action.kind = LinkedActionKind::None;
        action.pin.clear();
        action.want = false;
        return true;
    }
    if (action.pin.isEmpty()) {
        return false;
    }
    action.pin.clear();
    return true;
}

}  
