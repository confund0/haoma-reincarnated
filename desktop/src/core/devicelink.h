
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstdint>
#include <optional>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::devicelink {

inline constexpr const char* kSectionTitle = "Linked devices";
inline constexpr const char* kTabInvite = "Invite a device";
inline constexpr const char* kTabJoin = "Join a device";
inline constexpr const char* kJoiningTitle = "Joining";
inline constexpr const char* kWipePath = "Settings → Advanced → Erase";
inline constexpr const char* kJoinNotOffered =
    "This device already has contacts or chats, so it cannot join another device. A joining device takes on the "
    "other device's identity whole, which only works from a device you have not set up yet. Invite from here "
    "instead.\n\nTo make this device empty, erase it: Settings → Advanced → Erase.";
inline constexpr const char* kFieldMyPin = "This device's destroy PIN";
inline constexpr const char* kFieldOtherPin = "Your other device's destroy PIN";
inline constexpr const char* kFieldWords = "The seven words from your other device";
inline constexpr const char* kActionInvite = "Invite";
inline constexpr const char* kActionJoin = "Join";
inline constexpr const char* kActionClose = "Close";
inline constexpr const char* kActionCancel = "Cancel";
inline constexpr const char* kActionSetDestroyPin = "Set destroy PIN";
inline constexpr const char* kPinHelp =
    "Both PINs are typed now, while you are holding both devices. They are written after the link comes up. The "
    "two must differ.";
inline constexpr const char* kWordsHeld = "The words appear here once the offer is live.";
inline constexpr const char* kShowQr = "Show QR";
inline constexpr const char* kMarkDone = "✓";
inline constexpr const char* kMarkFailed = "✗";
inline constexpr const char* kMarkWarning = "!";
inline constexpr const char* kGuardHeld = "This device holds a destroy PIN.";
inline constexpr const char* kGuardNotHeld = "This device holds no destroy PIN.";
inline constexpr const char* kSaltHeld = "This device holds your other device's details, so its PIN can be checked.";
inline constexpr const char* kSaltNotHeld =
    "This device does not hold your other device's details yet, so its PIN cannot be checked.";

inline constexpr const char* kPinFourDigits = "Each PIN is four digits.";
inline constexpr const char* kPinMustDiffer = "The two PINs must differ.";
inline constexpr const char* kWordsNeeded = "The seven words are needed to join.";
inline constexpr const char* kJoinWordsWrong = "One of the words is wrong, so check the seven words and try again.";
inline constexpr const char* kOfferPublishing = "publishing the invitation";
inline constexpr const char* kOfferWaitingForJoin = "waiting for your other device to join";
inline constexpr const char* kProbeReachable =
    "Reachable. The new device can find this one now. Enter the words there.";
inline constexpr const char* kProbeUnconfirmed =
    "Could not confirm this device is reachable. The words above are still live, so enter them on the new device.";
inline constexpr const char* kJoinContacting = "contacting your other device";
inline constexpr const char* kJoinFingerprintPrefix = "Both devices now share this identity: ";
inline constexpr const char* kContactsCleared = "local leftovers were cleared so this device starts clean";
inline constexpr const char* kPinsNotCollected = "The PINs were not collected, so this device has no guard.";
inline constexpr const char* kGuardSetting = "setting this device's destroy PIN";
inline constexpr const char* kGuardWaiting = "waiting for your other device";
inline constexpr const char* kGuardChecking = "checking your other device's PIN";
inline constexpr const char* kGuardNotTaken =
    "This device did not take that PIN. The two are linked; set it again from this screen.";
inline constexpr const char* kGuardNoDetails =
    "linked, and this device's PIN is set. Your other device's PIN: details not received yet. Check it later from "
    "this screen.";
inline constexpr const char* kVerifyNotSent = "The check could not be sent.";
inline constexpr const char* kVerifyNoAnswer = "Your other device did not answer.";
inline constexpr const char* kVerifyRefused = "Your other device did not accept that PIN.";
inline constexpr const char* kVerifyAnswerBad = "Your other device's answer did not check out.";
inline constexpr const char* kVerifyNoDetails =
    "Your other device has not sent its details yet, so its PIN cannot be checked.";
inline constexpr const char* kVerifyNotMyDevice = "That is not one of your devices.";
inline constexpr const char* kVerifyDaemonNoAnswer = "No answer came back from the daemon, so the check did not finish.";
inline constexpr const char* kLinkedVerifyLater =
    "Linked. Please press [Verify destroy PIN] later to check your other device's PIN.";
inline constexpr const char* kCeremonyDone = "linked, and both PINs check out";
inline constexpr const char* kCeremonyLinkedUnchecked =
    "linked, and this device's PIN is set. Your other device's PIN was not checked. Check it from this screen.";
inline constexpr const char* kNotLinked = "This device is not linked, so there is nothing to guard.";
inline constexpr const char* kLinkedDevicesNotRead = "The linked devices could not be read. Press Close to try again.";
inline constexpr const char* kFailureFallback = "The device link did not go through.";
inline constexpr const char* kOfferRanOut = "The offer ran out before the other device joined.";
inline constexpr const char* kNothingLinked = "Nothing was linked.";
inline constexpr const char* kReconnected = "The connection to the daemon dropped and came back.";
inline constexpr const char* kLinkedWhileAway =
    "The link came up while the connection was down. Carrying on with the PINs.";
inline constexpr const char* kNoDaemon = "There is no daemon to ask.";

inline constexpr const char* kActionVerify = "Verify destroy PIN";
inline constexpr const char* kActionUnlink = "Unlink";
inline constexpr const char* kActionDestroy = "Destroy";
inline constexpr const char* kActionStopWaiting = "Stop waiting";
inline constexpr const char* kActionCheck = "Check";
inline constexpr const char* kActionsTitle = "Actions";
inline constexpr const char* kDangerTitle = "DANGER";
inline constexpr const char* kRisks = "I understand risks";
inline constexpr const char* kWaitingTitle = "Holding the address for that device";
inline constexpr const char* kWaitingAck = "I know what I am doing";
inline constexpr const char* kSetPinHelp =
    "The two devices are linked, but this one never got its destroy PIN. Linking did not finish. You can finish it "
    "from here — the devices stay linked and nothing is set up again.";
inline constexpr const char* kVerifyBody = "This checks your other device's destroy PIN. Nothing is changed either way.";
inline constexpr const char* kVerifyAccepted = "Your other device accepted that PIN.";
inline constexpr const char* kVerifyValid = "VALID";
inline constexpr const char* kVerifyWrong = "WRONG";
inline constexpr const char* kVerifySilent = "NO ANSWER";
inline constexpr const char* kUnlinkDone = "Unlinked. This device has forgotten your other device.";
inline constexpr const char* kUnlinkNotDone = "The unlink could not be done.";
inline constexpr const char* kUnlinkNotMyDevice = "That is not one of your devices.";
inline constexpr const char* kUnlinkDaemonNoAnswer =
    "No answer came back from the daemon. The unlink may have been done; check the state again.";
inline constexpr const char* kDestroyDaemonNoAnswer =
    "No answer came back from the daemon. The destroy may have been done; check the state again.";
inline constexpr const char* kDestroyWrongPin = "That device did not accept that PIN. Nothing was changed.";
inline constexpr const char* kDestroyNoDetails = "That device has not sent what is needed yet. Nothing was changed.";
inline constexpr const char* kDestroyAnswered = "Unlinked. That device answered that it erased itself.";
inline constexpr const char* kDestroySentNoAnswer = "Unlinked. The command went out and no answer came back.";
inline constexpr const char* kDestroyNotReached = "Unlinked. That device could not be reached, so nothing was commanded.";
inline constexpr const char* kStopWaitingDone =
    "Stopped waiting. That device is off this identity and you can link another one. Whether it erased itself is "
    "not known.";
inline constexpr const char* kStopWaitingFailed = "The wait could not be stopped.";
[[nodiscard]] QString ProbeStillWaiting(int attempt);
inline constexpr const char* kJoinWaitLinkNoAnswer =
    "Waiting for Tor: no answer yet. Cancel does not stop a join that was already sent.";

inline constexpr qint64 kRequestTimeoutMs = 90 * 1000;
inline constexpr qint64 kVerifyTimeoutMs = 180 * 1000;
inline constexpr qint64 kDestroyTimeoutMs = 240 * 1000;
inline constexpr qint64 kJoinTimeoutMs = (120 + 30 + 180 + 60) * 1000;
inline constexpr qint64 kSaltWaitMs = 90 * 1000;
inline constexpr qint64 kSaltPollMs = 2 * 1000;
inline constexpr qint64 kCloseRetryMs = 1000;
inline constexpr int kTimerMs = 1000;

enum class View : std::uint8_t {
    Waiting,
    Run,
    Linked,
    Form,
};
[[nodiscard]] View ViewOf(const LinkedDevicesPart& part);
[[nodiscard]] bool JoinOffered(const Store& store);
[[nodiscard]] QString PinNote(const QString& mine, const QString& other);
[[nodiscard]] bool FourDigits(const QString& pin);
[[nodiscard]] QString RunTitle(LinkMode mode);
[[nodiscard]] QString RunAction(LinkMode mode);

struct LogRow {
    QString text;
    QString mark;
    bool aside = false;
    bool spinner = false;
    bool torSlow = false;
};
[[nodiscard]] QList<LogRow> LogRows(const LinkRun& run);
[[nodiscard]] QString JoinWaitLine(qint64 startedMs, qint64 nowMs);

[[nodiscard]] QString ShortPeerId(const QString& peerId);
[[nodiscard]] QString LinkedAtLine(qint64 linkedAt, qint64 now);
[[nodiscard]] bool SaltHeld(const LinkedDevicesPart& part, const QString& peerId);

struct FailureText {
    QString headline;
    QStringList guidance;
};
[[nodiscard]] FailureText ExplainFailure(const QString& code);
[[nodiscard]] QString VerifyReasonLine(const QString& reason);

bool SetTab(Store& store, bool join);
bool EditPins(Store& store, const QString& mine, const QString& other);
bool EditWords(Store& store, const QString& text);
bool Start(Store& store, LinkMode mode, qint64 nowMs);
bool Proceed(Store& store, qint64 nowMs);
bool Cancel(Store& store);
bool Close(Store& store);
bool RetryPin(Store& store, qint64 nowMs);
bool StartGuardOnly(Store& store);
[[nodiscard]] bool GuardOnlyOffered(const LinkedDevicesPart& part);

bool TakeWelcome(Store& store);

[[nodiscard]] std::optional<QJsonObject> OfferRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> AcceptRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> CancelRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> SetPinRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> CheckRequest(const Store& store);
[[nodiscard]] bool GuardReadWanted(const Store& store);
[[nodiscard]] bool DevicesReadWanted(const Store& store);
[[nodiscard]] std::optional<QJsonObject> SyncRequest(const Store& store);

bool Written(Store& store, std::string_view request, const QString& requestId, qint64 nowMs);
[[nodiscard]] bool Unwanted(const Store& store, std::string_view request);

bool TakeStarted(Store& store, const QString& requestId, const QJsonObject& body);
bool TakeAccepted(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs);
bool TakePinSet(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs);
bool TakeGuard(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs);
bool TakeVerified(Store& store, const QString& requestId, const QJsonObject& body);
bool TakeDevices(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs);
struct ErrorAnswer {
    QString request;
    QString requestId;
    QString code;
};
bool Refused(Store& store, const ErrorAnswer& answer, qint64 nowMs);

bool TakeProbe(Store& store, const QJsonObject& body);
bool TakeCompleted(Store& store, const QJsonObject& body, qint64 nowMs);
bool TakeFailed(Store& store, const QJsonObject& body);
[[nodiscard]] bool CompletionReadWanted(const Store& store);

bool Tick(Store& store, qint64 nowMs);
[[nodiscard]] bool TimerWanted(const Store& store);
bool TakeConnectionLost(Store& store, qint64 nowMs);
bool TakeLock(Store& store, bool haomaStops);

[[nodiscard]] QString ActionLabel(LinkedActionKind kind);
[[nodiscard]] QString BusyLine(LinkedActionKind kind);
[[nodiscard]] QString UnlinkConfirmText(const QString& peerId);
[[nodiscard]] QString DestroyConfirmText(const QString& peerId);
[[nodiscard]] QString DestroyWaitRemaining(qint64 deadline, qint64 now);
[[nodiscard]] QString DestroyWaitText(const QString& remaining);
[[nodiscard]] QString VerifyOutcome(const QJsonObject& body);
[[nodiscard]] QString UnlinkOutcome(const QJsonObject& body, bool destroy);
[[nodiscard]] bool ActionBusy(const LinkedDevicesPart& part);
[[nodiscard]] QString NoteAfterTheCard(const LinkedDevicesPart& part);

bool Verify(Store& store, const QString& peerId, const QString& pin);
bool Unlink(Store& store, const QString& peerId);
bool Destroy(Store& store, const QString& peerId, const QString& pin);
bool StopWaiting(Store& store);

[[nodiscard]] std::optional<QJsonObject> UnlinkRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> StopWaitingRequest(const Store& store);

bool TakeUnlinked(Store& store, const QString& requestId, const QJsonObject& body);
bool TakeWaitingStopped(Store& store, const QString& requestId);

}  
