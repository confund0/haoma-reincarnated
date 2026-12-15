
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <optional>
#include <string_view>

#include "src/core/inherited.h"
#include "src/core/store.h"

namespace haoma::desktop::invitations {

inline constexpr const char* kSectionTitle = "invitations";
inline constexpr const char* kAcceptAction = "Accept";
inline constexpr const char* kUnnamedContact = "(unnamed contact)";
inline constexpr const char* kNotStanding = "that invitation cannot be accepted — it no longer stands";
inline constexpr const char* kNotSent = "The daemon is not reachable, so nothing was sent. Try again when it is back.";
inline constexpr const char* kReadAgainNoDaemon = "The daemon is not reachable. Read again when it is back.";

inline constexpr qint64 kAcceptTimeout = 330;

[[nodiscard]] bool Standing(const OfferedInvitation& invitation, qint64 now);
[[nodiscard]] QList<OfferedInvitation> Acceptable(const OfferedToMe& offered, qint64 now);
[[nodiscard]] bool ShowSection(const OfferedToMe& offered, qint64 now);
[[nodiscard]] QString RowName(const OfferedInvitation& invitation);
[[nodiscard]] QString OfferedLine(qint64 expiresAt);
[[nodiscard]] QString Deadline(qint64 expiresAt);
[[nodiscard]] QString AcceptingLine(const QString& name);
[[nodiscard]] QString AskForAnother(const QString& name);

[[nodiscard]] inherited::Refusal ExplainAccept(const QString& code);
[[nodiscard]] inherited::Refusal ExplainList(const QString& code);
[[nodiscard]] bool DialFailed(const QString& code);

void TakeRows(OfferedToMe& offered, const QJsonArray& entries);
void ListFailed(OfferedToMe& offered, const QString& code);

bool Accept(Store& store, const QString& msgId, qint64 now);
bool ReadAgain(Store& store);
bool Dismiss(Store& store);

[[nodiscard]] std::optional<QJsonObject> AcceptRequest(const Store& store);
bool Written(Store& store, std::string_view request, const QString& requestId, qint64 now);
[[nodiscard]] bool Unwanted(const Store& store, std::string_view request);

bool TakeAccepted(Store& store, const QString& requestId);
bool Refused(Store& store, const inherited::ErrorAnswer& answer);

bool Tick(Store& store, qint64 now);
bool TakeConnectionLost(Store& store);
bool TakeLock(Store& store, bool haomaStops);

}  
