
#pragma once

#include <QJsonObject>
#include <QLatin1StringView>
#include <QList>
#include <QString>

#include <cstdint>
#include <utility>

#include "src/core/store.h"

namespace haoma::desktop {

inline constexpr QLatin1StringView kDirectionOut("out");
inline constexpr QLatin1StringView kKindText("text");
inline constexpr QLatin1StringView kKindFile("file");
inline constexpr QLatin1StringView kKindReaction("reaction");
inline constexpr QLatin1StringView kKindInvitation("invitation");

[[nodiscard]] TimelineRow RowFromEvent(const QJsonObject& event);

[[nodiscard]] std::pair<std::int64_t, std::uint64_t> OrderKey(const TimelineRow& row);

bool FoldReaction(Reactions& reactions, const TimelineRow& row);
[[nodiscard]] Reactions FoldReactions(const QList<TimelineRow>& rows);

[[nodiscard]] qsizetype FindHeldRow(const QList<TimelineRow>& rows, const TimelineRow& row);

[[nodiscard]] QString UpdatedDeliveryState(const TimelineRow& held, const TimelineRow& next);

bool KeepTombstone(const TimelineRow& held, TimelineRow& next);
bool ScrubTombstone(TimelineRow& row);

struct MergeResult {
    bool changed = false;
    bool inserted = false;
    bool heldStateKept = false;
    bool tombstoneKept = false;
    bool pendingDropped = false;
};

MergeResult MergeRow(TimelinePart& part, TimelineRow row);

enum class DeliveryOutcome : std::uint8_t { NoRow, Refused, Applied };
DeliveryOutcome ApplyDeliveryStatus(TimelinePart& part, const QJsonObject& payload);

bool RemoveRow(TimelinePart& part, const QString& chatId, std::uint64_t recvSeq);

std::uint64_t AddPendingText(TimelinePart& part, PendingText text);
[[nodiscard]] const PendingText* AskedText(const TimelinePart& part);
bool TextOut(TimelinePart& part, const QString& requestId);
inline constexpr QLatin1StringView kChatNotFound("chat not found");
inline constexpr QLatin1StringView kNotConnected("not connected to haoma");
inline constexpr QLatin1StringView kNoAnswer("no answer from haoma");
[[nodiscard]] QString RefusalReason(const QString& code);
bool DropPendingForRow(ChatTimeline& chat, const TimelineRow& row);
bool DropSentPending(TimelinePart& part, const QString& chatId);
enum class SentOutcome : std::uint8_t { NoText, Dropped, Waits };
SentOutcome TakeTextSent(TimelinePart& part, const QString& requestId, const QJsonObject& reply);
struct SendFailure {
    QString requestId;
    QString reason;
};
bool MarkPendingFailed(TimelinePart& part, const SendFailure& failure);
bool FailPendingText(TimelinePart& part, std::uint64_t serial, const QString& reason);
bool FailUnanswered(TimelinePart& part);

enum class HeadColour : std::uint8_t { None, Grey, Green, Purple, Red };
[[nodiscard]] HeadColour DeliveryHeadColour(const TimelineRow& row);

inline constexpr std::int64_t kMutationWindowSec = 24 * 60 * 60;

[[nodiscard]] bool CanEdit(const TimelineRow& row, std::int64_t now);
[[nodiscard]] bool CanDelete(const TimelineRow& row, std::int64_t now);
[[nodiscard]] bool CanReact(const TimelineRow& row);
[[nodiscard]] bool CanReply(const TimelineRow& row);
[[nodiscard]] bool CanCopy(const TimelineRow& row);

bool ClearTimeline(TimelinePart& part);

}  
