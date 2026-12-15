
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstdint>
#include <optional>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::invites {

inline constexpr const char* kInviteForm = "Invite a friend";
inline constexpr const char* kAcceptForm = "Accept an invite";
inline constexpr const char* kInviteTitle = "Invite";
inline constexpr const char* kInviteAction = "Invite";
inline constexpr const char* kInviteText =
    "Generate a 7-word invite, share it with the person you want to get connected — they paste it into the "
    "Accept section of their app to pair with you.";
inline constexpr const char* kAcceptTitle = "Accept";
inline constexpr const char* kAcceptAction = "Accept";
inline constexpr const char* kAccepting = "Accepting…";
inline constexpr const char* kAcceptText =
    "Received an invitation from your new contact? Enter the 7 words here (or scan their QR) and tap Accept.";
inline constexpr const char* kWordsPlaceholder = "Enter 7 words here";
inline constexpr const char* kRecentTitle = "Recent";
inline constexpr const char* kNameThisInvite = "Name this invite";
inline constexpr const char* kUntitled = "Untitled";
inline constexpr const char* kPublishing = "Publishing onion (~30–60s)…";
inline constexpr const char* kShareWords = "Share these 7 words OOB.";
inline constexpr const char* kShareSlow = "Descriptor publication slow — share words anyway.";
inline constexpr const char* kCopyWords = "Copy words";
inline constexpr const char* kShowQr = "QR code";
inline constexpr const char* kScanToAccept = "Scan to accept invite";
inline constexpr const char* kInviteQrCode = "Invite QR code";
inline constexpr const char* kHideQr = "Hide";
inline constexpr const char* kReadQr = "Scan QR";
inline constexpr const char* kQrFromFile = "From a file…";
inline constexpr const char* kQrFromClipboard = "From the clipboard";
inline constexpr const char* kQrPictures = "Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.webp)";
inline constexpr const char* kNoQrCode = "No QR code in that picture.";
inline constexpr const char* kQrTooBig = "That picture is too big to read.";
inline constexpr const char* kTor = "Tor";
inline constexpr const char* kDht = "DHT";
inline constexpr const char* kJoinTorSlow =
    "Tor is slow at the moment. Try again in a couple of minutes, or check the seven words.";
inline constexpr const char* kJoinWordsWrong = "One of the words is wrong, so check the seven words and try again.";
inline constexpr const char* kJoinInvitationSpent =
    "This invitation was already used or has run out, so ask for a new one.";
inline constexpr const char* kJoinNoAnswer =
    "No answer came back, so it is not known whether you are paired. Check your contacts before you try again.";
inline constexpr const char* kJoinWaitNoAnswer = "Waiting for Tor: no answer yet.";
inline constexpr const char* kWordsNeeded = "Need the 7 words from the invite.";
inline constexpr const char* kNotConnected = "daemon not connected";

inline constexpr int kEndedCap = 5;
inline constexpr qint64 kJoinerDialSeconds = 120;
inline constexpr qint64 kJoinTimeoutMs = (kJoinerDialSeconds + 60) * 1000;

[[nodiscard]] QStringList SplitWords(const QString& text);
[[nodiscard]] bool LooksValid(const QStringList& words);
[[nodiscard]] QString DefaultNickBanner(const QString& nick);
[[nodiscard]] QString ActiveTitle(int count);

enum class Pill : std::uint8_t {
    Publishing,
    ReadySlow,
    Ready,
};
[[nodiscard]] Pill PillOf(const LiveInvite& invite);
[[nodiscard]] QString PillWords(Pill pill);
[[nodiscard]] QString HandleLine(const LiveInvite& invite, qint64 now);
[[nodiscard]] QString Remaining(qint64 now, qint64 expiresAt);

[[nodiscard]] QString EndedGlyph(InviteOutcome outcome);
[[nodiscard]] QString EndedName(const EndedInvite& ended);
[[nodiscard]] QString EndedDetail(const EndedInvite& ended);
[[nodiscard]] QString EndedAgo(qint64 now, qint64 at);

[[nodiscard]] qint64 JoinSecondsLeft(qint64 startedMs, qint64 nowMs);
[[nodiscard]] QString JoinWaitLine(qint64 startedMs, qint64 nowMs);
[[nodiscard]] std::optional<QString> JoinFailureLine(const QString& code);
[[nodiscard]] bool TorSlow(const QString& error);

struct InviteName {
    QString handleId;
    QString alias;
};
bool Rename(Store& store, const InviteName& name);
bool Dismiss(Store& store, const QString& handleId);
bool EditWords(Store& store, const QString& text);
bool Accept(Store& store, qint64 nowMs);
bool ClearFresh(Store& store, const QString& peerId);

[[nodiscard]] std::optional<QJsonObject> InviteRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> AcceptRequest(const Store& store);
[[nodiscard]] std::optional<QJsonObject> CancelRequest(const Store& store, const QJsonObject& args);

bool Written(Store& store, std::string_view request, const QString& requestId, const QJsonObject& payload,
             qint64 nowMs);
[[nodiscard]] bool Unwanted(const Store& store, std::string_view request);

bool TakeStarted(Store& store, const QJsonObject& body);
bool TakeAccepted(Store& store, const QString& requestId, const QJsonObject& body);
bool TakeCancelled(Store& store, const QString& requestId, qint64 now);
struct Refusal {
    QString request;
    QString requestId;
    QString code;
};
bool Refused(Store& store, const Refusal& refusal);

bool TakeProbe(Store& store, const QJsonObject& body);
bool TakeCompleted(Store& store, const QJsonObject& body, qint64 now);
bool TakeFailed(Store& store, const QJsonObject& body, qint64 now);

bool Tick(Store& store, qint64 nowMs);
bool TakeConnectionLost(Store& store);
struct LockMove {
    bool locked = false;
    bool haomaStops = false;
};
bool TakeLock(Store& store, const LockMove& move);

}  
