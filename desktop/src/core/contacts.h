
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <cstdint>
#include <optional>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::contacts {

[[nodiscard]] QList<PeerEntry> ToDraw(const QList<PeerEntry>& peers);

[[nodiscard]] bool Retired(const PeerEntry& peer);
[[nodiscard]] bool Unnamed(const PeerEntry& peer);
[[nodiscard]] QString ShortId(const QString& id);
[[nodiscard]] QString Label(const PeerEntry& peer);
[[nodiscard]] QString Name(const PeerEntry& peer);

enum class Tone : std::uint8_t {
    Retired,
    Unreachable,
    Busy,
    Fresh,
    Available,
    Away,
    Unnamed,
    Plain,
};
[[nodiscard]] Tone NameTone(const PeerEntry& peer, bool fresh = false);

[[nodiscard]] QString Ago(qint64 now, qint64 ts);
[[nodiscard]] QString SeenLine(const PeerEntry& peer, qint64 now);

inline constexpr const char* kUnreachableWarning =
    "This contact does not answer. If you know they are gone, use Delete peer at the bottom of this page. "
    "THIS ALSO DELETES THE CHAT HISTORY.";
[[nodiscard]] QString WarningFor(const PeerEntry& peer);

[[nodiscard]] QString Grouped(const QString& hex);
[[nodiscard]] QString FingerprintText(const ContactFingerprint& fingerprint);
[[nodiscard]] bool FingerprintShown(const ContactFingerprint& fingerprint);

[[nodiscard]] const ChatEntry* ChatOf(const Store& store, const QString& peerId);

bool OpenChat(Store& store, const QString& peerId);
void EnsureSent(Store& store, const QString& requestId);
bool TakeEnsured(Store& store, const QString& requestId, const QJsonObject& body);
bool EnsureRefused(Store& store, const QString& requestId);
bool ForgetOpening(Store& store);

bool OpenPage(Store& store, const QString& peerId);
void FingerprintSent(Store& store, const QString& requestId);
bool TakeFingerprint(Store& store, const QString& requestId, const QJsonObject& body);
bool FingerprintRefused(Store& store, const QString& requestId);

bool Sent(Store& store, std::string_view request, const QString& requestId, const QJsonObject& payload);
bool TakeAnswer(Store& store, const QString& requestId, const QJsonObject& body);
bool Refused(Store& store, const QString& requestId, const QString& code);
bool ForgetPeer(Store& store, const QString& peerId);
bool TakeConnectionLost(Store& store);

inline constexpr std::string_view kNoAnswer = "no_answer";
inline constexpr std::string_view kNotSent = "not_sent";
[[nodiscard]] QString Reason(const QString& code);

[[nodiscard]] std::optional<bool> VerifiedAsked(const Store& store, const QString& peerId);
[[nodiscard]] QString RefusalOf(const Store& store, const QString& peerId, std::string_view request);

[[nodiscard]] std::optional<QJsonObject> AliasRequest(const Store& store, const QJsonObject& args);
[[nodiscard]] std::optional<QJsonObject> VerifiedRequest(const Store& store, const QJsonObject& args);
[[nodiscard]] std::optional<QJsonObject> PeerActionRequest(const Store& store, std::string_view action,
                                                           const QJsonObject& args);

}  
