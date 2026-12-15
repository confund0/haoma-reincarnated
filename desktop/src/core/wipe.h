
#pragma once

#include <QJsonObject>
#include <QString>
#include <QtGlobal>

#include <array>
#include <optional>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::wipe {

inline constexpr const char* kConfirmWord = "ERASE";
inline constexpr const char* kBlockLabel = "Erase this device";
inline constexpr const char* kBodyGoes = "Erase this device:";
inline constexpr std::array<const char*, 3> kBodyItems{"identity & contacts", "chats & attachments",
                                                       "passphrase & PIN"};
inline constexpr const char* kBodyNoUndo = "It cannot be undone. There is no backup.";
inline constexpr const char* kBodyStays =
    "After the erase this device is empty, like a new install.\n"
    "Your other devices stay intact.\n"
    "The messenger closes when the erase starts. Your notes stay.";
inline constexpr const char* kBodySavedFiles = "Attachments you saved manually will remain where they are.";
inline constexpr const char* kFieldUnlock = "Unlock PIN";
inline constexpr const char* kFieldWord = "Type ERASE";
inline constexpr const char* kHintUnlock = "The PIN you type on the cover.";
inline constexpr const char* kAction = "Erase this device";
inline constexpr const char* kWrongWord = "Not erased. Type ERASE in capitals.";
inline constexpr const char* kWrongPin = "Not erased. Wrong PIN.";
inline constexpr const char* kNoUnlockCheck = "Not erased. This device cannot check the PIN just now.";
inline constexpr const char* kNoDaemon = "Not erased. There is no daemon to ask.";
inline constexpr const char* kAsking = "The erase request was sent. Waiting for the daemon.";
inline constexpr const char* kRefused = "Not erased. The daemon refused the request. This device is unchanged.";
inline constexpr const char* kNoAnswer =
    "The erase may have started. If the messenger closes, it went through. "
    "If your chats are still there, it did not.";
inline constexpr const char* kStarted = "Erasing this device…";
inline constexpr const char* kDestroyReasonUnstated = "the other device commanded it";

inline constexpr int kDestroyNoticeMs = 2500;
inline constexpr qint64 kAskTimeoutMs = 90'000;

[[nodiscard]] bool Busy(const WipePart& part);
[[nodiscard]] QString DestroySentence(const QString& reason);

bool Press(Store& store, const QString& word);
bool PinSent(Store& store, const QString& requestId);
bool PinChecked(Store& store, const QString& requestId, bool match);
bool PinRefused(Store& store, const QString& requestId);
[[nodiscard]] std::optional<QJsonObject> WipeRequest(const Store& store);
bool Written(Store& store, std::string_view request, const QString& requestId, qint64 nowMs);
bool Answered(Store& store, const QString& requestId, const QJsonObject& body);
struct Refusal {
    QString requestId;
    QString code;
};
bool Refused(Store& store, const Refusal& refusal);
bool Tick(Store& store, qint64 nowMs);
[[nodiscard]] bool TimerWanted(const Store& store);
bool ConnectionLost(Store& store);
bool TakeLock(Store& store, bool haomaStops);
bool KeeperGone(Store& store);

bool TakeDestroy(Store& store, const QJsonObject& body);
[[nodiscard]] std::optional<QJsonObject> EraseRequest(const Store& store);
bool EraseWritten(Store& store);
bool EraseRefused(Store& store);
bool TakeErased(Store& store);

}  
