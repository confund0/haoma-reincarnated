
#pragma once

#include <QJsonObject>
#include <QString>

#include <chrono>
#include <cstdint>
#include <optional>

#include "src/core/store.h"

namespace haoma::desktop::status {

enum class Lamp : std::uint8_t {
    Ok,
    Warn,
    Bad,
    Expired,
};

inline constexpr std::chrono::seconds kReachFresh{30};
inline constexpr std::chrono::seconds kReachStale{180};

[[nodiscard]] Lamp ReachLamp(std::optional<ReachState> reach, qint64 nowSecs);
[[nodiscard]] std::optional<ReachState> TopReach(const StatusPart& status, const QString& shownPeer);
[[nodiscard]] std::optional<ReachState> MiddleReach(const StatusPart& status);

bool TakeBackendStatus(Store& store, const QJsonObject& body);
bool TakePeerSelfReach(Store& store, const QJsonObject& body);
bool TakeExternalReach(Store& store, const QJsonObject& body);
bool TakeShownPeer(Store& store, const QString& peerId);
[[nodiscard]] QString SelfProbePeer(const Store& store, quint32 pick);
[[nodiscard]] bool ExternalBurstDue(const StatusPart& status, qint64 nowSecs);
bool TakeLock(Store& store, bool haomaStops);
bool TakeReset(Store& store);
void ResetSent(Store& store, const QString& requestId);
bool TakeSystemInfo(Store& store, const QJsonObject& body);
bool AskBinaries(Store& store);
bool TakeBinaries(Store& store, const QJsonObject& args);
bool TakeMissingParts(Store& store, const QJsonObject& args);
bool ResetEnded(Store& store, const char* why);
void ExportSent(Store& store, const QString& requestId, const QJsonObject& request);
struct ExportAnswer {
    QString id{};
    QString code{};
    qint64 files = 0;
};
bool ExportAnswered(Store& store, const ExportAnswer& answer);
bool ExportEnded(Store& store, const char* why);

bool NoticesTakeLock(Store& store, bool haomaStops, bool hardLock);
bool TakePassphraseIsDefault(Store& store, const QJsonObject& body);
bool TakeNoticeFields(Store& store, const QJsonObject& body, bool withSnooze);
bool TakeDestroyAttempts(Store& store, const QJsonObject& body);
void SnoozeSent(Store& store, const QString& requestId);
bool SnoozeAnswered(Store& store, const QString& requestId, const std::optional<QJsonObject>& reply);

}  
