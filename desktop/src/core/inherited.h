
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <optional>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::inherited {

inline constexpr const char* kSectionTitle = "linked device";
inline constexpr const char* kSynchronized = "synchronized";
inline constexpr const char* kPairAction = "Pair";
inline constexpr const char* kPairAnywayAction = "Pair anyway";
inline constexpr const char* kPairAllAction = "Pair all";
inline constexpr const char* kStopAction = "Stop";
inline constexpr const char* kReadAgainAction = "Read again";
inline constexpr const char* kPairAllTitle = "pair all";
inline constexpr const char* kRetireTitle = "pair";
inline constexpr const char* kRetireAction = "Offer a new one";
inline constexpr const char* kSyncAction = "sync";
inline constexpr const char* kSyncEverything = "sync everything";
inline constexpr const char* kTorSlow = "Tor is slow at the moment. Try again in a couple of minutes.";
inline constexpr const char* kNoPairedContacts = "No paired contacts on this device yet.";

inline constexpr qint64 kOfferTimeout = 330;
inline constexpr qint64 kListTimeout = 10;
inline constexpr qint64 kSyncTimeout = 30;
inline constexpr qint64 kSyncFinishWait = 11 * 60;
inline constexpr int kTimerMs = 10000;

[[nodiscard]] bool ShowPart(const InheritedPairing& pairing);
[[nodiscard]] PairState StateOf(const InheritedPairing& pairing, const QString& fingerprint, qint64 now);
[[nodiscard]] QStringList DetailsOf(const InheritedPairing& pairing, const QString& fingerprint, qint64 now);
[[nodiscard]] QString StateWords(PairState state);
[[nodiscard]] QString Name(const InheritedContact& contact);
[[nodiscard]] QString ShortFingerprint(const QString& fingerprint);
[[nodiscard]] QString InfoLine(const InheritedContact& contact);
[[nodiscard]] QString RetireQuestion(PairState state);
[[nodiscard]] QStringList PairAllCandidates(const InheritedPairing& pairing, qint64 now);
[[nodiscard]] int LeftAloneByPairAll(const InheritedPairing& pairing, qint64 now);
[[nodiscard]] QString PairAllText(int candidates, int leftAlone);
[[nodiscard]] bool Queued(const InheritedPairing& pairing);

[[nodiscard]] QString NormalisedCode(const QString& code);
[[nodiscard]] QString OfferedUnreadable();
[[nodiscard]] QString Unworded(const QString& norm);

struct Refusal {
    QString headline;
    QStringList guidance;
    bool worded = true;

    [[nodiscard]] QStringList Lines() const;
};
[[nodiscard]] Refusal ExplainOffer(const QString& code);
[[nodiscard]] Refusal ExplainList(const QString& code);
[[nodiscard]] Refusal ExplainSync(const QString& code);
[[nodiscard]] QString FinishedWords(const QJsonObject& body);

bool Pair(Store& store, const QString& fingerprint, bool anyway, qint64 now);
bool PairAll(Store& store, qint64 now);
bool Stop(Store& store);
bool ReadAgain(Store& store);
bool SyncPressed(Store& store, bool full);

bool TakeWelcome(Store& store);

[[nodiscard]] std::optional<QJsonObject> OfferRequest(const Store& store);
[[nodiscard]] bool InvitationsWanted(const Store& store);
[[nodiscard]] bool RequeueReadWanted(const Store& store);
[[nodiscard]] std::optional<QJsonObject> SyncRequest(const Store& store);

bool OfferSent(Store& store, const QString& requestId, qint64 now);
bool ReadSent(Store& store, const QString& requestId, qint64 now);
bool InvitationsSent(Store& store, const QString& requestId, qint64 now);
bool SyncSent(Store& store, const QString& requestId, qint64 now);
bool Written(Store& store, std::string_view request, const QString& requestId, qint64 now);
[[nodiscard]] bool Unwanted(const Store& store, std::string_view request);

bool TakeList(Store& store, const QString& requestId, const QJsonObject& body, qint64 now);
bool TakeOffered(Store& store, const QString& requestId, const QJsonObject& body, qint64 now);
bool TakeInvitations(Store& store, const QString& requestId, const QJsonObject& body, qint64 now);
bool TakeSyncSent(Store& store, const QString& requestId, const QJsonObject& body, qint64 now);
struct ErrorAnswer {
    QString requestId;
    QString code;
};
bool Refused(Store& store, const ErrorAnswer& answer, qint64 now);

bool TakePush(Store& store, const QJsonObject& body, qint64 now);
bool TakeSyncFinished(Store& store, const QJsonObject& body, qint64 now);

bool Tick(Store& store, qint64 now);
bool TakeConnectionLost(Store& store, qint64 now);
bool TakeLock(Store& store);

}  
