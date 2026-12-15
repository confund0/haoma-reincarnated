
#include "src/core/timeline.h"

#include <QJsonValue>

#include <algorithm>
#include <tuple>
#include <type_traits>

#include "src/core/ladder.h"

namespace haoma::desktop {
namespace {

std::int64_t Int(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toInteger(); }

QString Text(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toString(); }

bool IsOutbound(const TimelineRow& row) { return row.direction == kDirectionOut; }

std::int64_t ReactionAt(const TimelineRow& row) {
    const std::int64_t at = Int(row.body, QLatin1StringView("at"));
    return at > 0 ? at : row.displayTs;
}

void Insert(QList<TimelineRow>& rows, TimelineRow row) {
    const auto place = std::ranges::upper_bound(rows, OrderKey(row), {}, OrderKey);
    rows.insert(place, std::move(row));
}

}  

TimelineRow RowFromEvent(const QJsonObject& event) {
    TimelineRow row;
    row.recvSeq = static_cast<std::uint64_t>(std::max<std::int64_t>(0, Int(event, QLatin1StringView("recv_seq"))));
    row.chatId = Text(event, QLatin1StringView("chat_id"));
    row.direction = Text(event, QLatin1StringView("direction"));
    row.kind = Text(event, QLatin1StringView("kind"));
    row.displayTs = Int(event, QLatin1StringView("display_ts"));
    row.decryptFailed = Text(event, QLatin1StringView("decrypt_status")) == QLatin1StringView("failed");
    row.failReason = Text(event, QLatin1StringView("fail_reason"));
    row.senderPeerId = Text(event, QLatin1StringView("sender_peer_id"));
    row.envelopeId = Text(event, QLatin1StringView("envelope_id"));
    row.msgId = Text(event, QLatin1StringView("msg_id"));
    row.deliveryState = Text(event, QLatin1StringView("delivery_state"));
    row.mirroredFromSibling = event.value(QLatin1StringView("mirrored_from_sibling")).toBool();
    row.editedAt = Int(event, QLatin1StringView("edited_at"));
    row.deletedAt = Int(event, QLatin1StringView("deleted_at"));
    row.body = event.value(QLatin1StringView("body")).toObject();
    return row;
}

std::pair<std::int64_t, std::uint64_t> OrderKey(const TimelineRow& row) { return {row.displayTs, row.recvSeq}; }

bool FoldReaction(Reactions& reactions, const TimelineRow& row) {
    if (row.kind != kKindReaction) {
        return false;
    }
    const QString target = Text(row.body, QLatin1StringView("target_msg_id"));
    if (target.isEmpty()) {
        return false;
    }
    const Reaction next{Text(row.body, QLatin1StringView("emoji")), ReactionAt(row)};
    const auto byPeer = reactions.find(target);
    if (byPeer != reactions.end()) {
        const auto held = byPeer->constFind(row.senderPeerId);
        if (held != byPeer->cend() && (held->at > next.at || *held == next)) {
            return false;
        }
    }
    if (next.emoji.isEmpty()) {
        if (byPeer == reactions.end() || byPeer->remove(row.senderPeerId) == 0) {
            return false;
        }
        if (byPeer->isEmpty()) {
            reactions.erase(byPeer);
        }
        return true;
    }
    reactions[target].insert(row.senderPeerId, next);
    return true;
}

Reactions FoldReactions(const QList<TimelineRow>& rows) {
    QList<const TimelineRow*> reactionRows;
    for (const TimelineRow& row : rows) {
        if (row.kind == kKindReaction) {
            reactionRows.append(&row);
        }
    }
    std::ranges::stable_sort(reactionRows, {}, [](const TimelineRow* row) {
        return std::make_tuple(ReactionAt(*row), row->recvSeq);
    });
    Reactions reactions;
    for (const TimelineRow* row : reactionRows) {
        FoldReaction(reactions, *row);
    }
    return reactions;
}

qsizetype FindHeldRow(const QList<TimelineRow>& rows, const TimelineRow& row) {
    if (!row.msgId.isEmpty()) {
        const auto found =
            std::ranges::find_if(rows, [&](const TimelineRow& held) { return held.msgId == row.msgId; });
        if (found != rows.end()) {
            return found - rows.begin();
        }
    }
    if (row.recvSeq > 0) {
        const auto found =
            std::ranges::find_if(rows, [&](const TimelineRow& held) { return held.recvSeq == row.recvSeq; });
        if (found != rows.end()) {
            return found - rows.begin();
        }
    }
    return -1;
}

QString UpdatedDeliveryState(const TimelineRow& held, const TimelineRow& next) {
    if (!IsOutbound(next)) {
        return next.deliveryState;
    }
    if (ladder::DeliveryOutranks(next.deliveryState, held.deliveryState)) {
        return held.deliveryState;
    }
    if (next.deliveryState == ladder::kFailed && !ladder::DeliveryAdvances(held.deliveryState, next.deliveryState)) {
        return held.deliveryState;
    }
    return next.deliveryState;
}

bool ScrubTombstone(TimelineRow& row) {
    if (row.deletedAt <= 0) {
        return false;
    }
    const bool brought = !row.body.isEmpty() || row.editedAt != 0;
    row.body = QJsonObject();
    row.editedAt = 0;
    return brought;
}

bool KeepTombstone(const TimelineRow& held, TimelineRow& next) {
    if (held.deletedAt > 0 && next.deletedAt <= 0) {
        next.deletedAt = held.deletedAt;
    }
    return ScrubTombstone(next);
}

MergeResult MergeRow(TimelinePart& part, TimelineRow row) {
    MergeResult result;
    ChatTimeline& chat = part.chats[row.chatId];
    const bool reaction = row.kind == kKindReaction;
    const qsizetype place = FindHeldRow(chat.rows, row);
    if (place < 0) {
        result.tombstoneKept = ScrubTombstone(row);
        result.inserted = true;
        result.changed = true;
        result.pendingDropped = DropPendingForRow(chat, row);
        Insert(chat.rows, std::move(row));
    } else {
        const TimelineRow& held = chat.rows.at(place);
        const QString state = UpdatedDeliveryState(held, row);
        result.heldStateKept = state != row.deliveryState;
        row.deliveryState = state;
        result.tombstoneKept = KeepTombstone(held, row);
        result.pendingDropped = DropPendingForRow(chat, row);
        if (row != held) {
            result.changed = true;
            if (OrderKey(row) == OrderKey(held)) {
                chat.rows[place] = std::move(row);
            } else {
                chat.rows.removeAt(place);
                Insert(chat.rows, std::move(row));
            }
        }
    }
    if (reaction) {
        Reactions folded = FoldReactions(chat.rows);
        if (folded != chat.reactions) {
            chat.reactions = std::move(folded);
            result.changed = true;
        }
    }
    result.changed = result.changed || result.pendingDropped;
    return result;
}

DeliveryOutcome ApplyDeliveryStatus(TimelinePart& part, const QJsonObject& payload) {
    const QString envelopeId = Text(payload, QLatin1StringView("envelope_id"));
    const QString state = Text(payload, QLatin1StringView("state"));
    if (envelopeId.isEmpty()) {
        return DeliveryOutcome::NoRow;
    }
    for (ChatTimeline& chat : part.chats) {
        for (TimelineRow& row : chat.rows) {
            if (!IsOutbound(row) || row.envelopeId != envelopeId) {
                continue;
            }
            if (!ladder::DeliveryAdvances(row.deliveryState, state)) {
                return DeliveryOutcome::Refused;
            }
            row.deliveryState = state;
            return DeliveryOutcome::Applied;
        }
    }
    return DeliveryOutcome::NoRow;
}

bool RemoveRow(TimelinePart& part, const QString& chatId, std::uint64_t recvSeq) {
    if (recvSeq == 0) {
        return false;
    }
    const auto chat = part.chats.find(chatId);
    if (chat == part.chats.end()) {
        return false;
    }
    const auto found =
        std::ranges::find_if(chat->rows, [&](const TimelineRow& row) { return row.recvSeq == recvSeq; });
    if (found == chat->rows.end()) {
        return false;
    }
    const bool reaction = found->kind == kKindReaction;
    chat->rows.erase(found);
    if (reaction) {
        chat->reactions = FoldReactions(chat->rows);
    }
    return true;
}

std::uint64_t AddPendingText(TimelinePart& part, PendingText text) {
    text.serial = ++part.pendingSerial;
    ChatTimeline& chat = part.chats[text.chatId];
    chat.pending.append(std::move(text));
    return part.pendingSerial;
}

namespace {

template <typename Part>
using TextOf = std::conditional_t<std::is_const_v<Part>, const PendingText, PendingText>;

template <typename Part>
TextOf<Part>* TextBySerial(Part& part, std::uint64_t serial) {
    for (auto& chat : part.chats) {
        for (auto& text : chat.pending) {
            if (text.serial == serial) {
                return &text;
            }
        }
    }
    return nullptr;
}

}  

const PendingText* AskedText(const TimelinePart& part) {
    if (!part.sendAsk) {
        return nullptr;
    }
    return TextBySerial(part, *part.sendAsk);
}

bool TextOut(TimelinePart& part, const QString& requestId) {
    if (!part.sendAsk) {
        return false;
    }
    const std::uint64_t serial = *part.sendAsk;
    part.sendAsk.reset();
    PendingText* text = TextBySerial(part, serial);
    if (text == nullptr) {
        return true;
    }
    if (requestId.isEmpty()) {
        text->failReason = kNotConnected;
    } else {
        text->requestId = requestId;
    }
    return true;
}

QString RefusalReason(const QString& code) {
    if (code == QLatin1StringView("encrypt_failed")) {
        return QStringLiteral("no session with the contact yet");
    }
    if (code == QLatin1StringView("backend_send")) {
        return QStringLiteral("could not send");
    }
    if (code == QLatin1StringView("unknown_peer")) {
        return QStringLiteral("contact not found");
    }
    if (code == QLatin1StringView("not_ready")) {
        return QStringLiteral("haoma is not ready");
    }
    if (code == QLatin1StringView("stage_failed")) {
        return QStringLiteral("could not prepare the file");
    }
    if (code == QLatin1StringView("build_failed")) {
        return QStringLiteral("could not build the message");
    }
    if (code == QLatin1StringView("storage_error")) {
        return QStringLiteral("could not store the file");
    }
    if (code == QLatin1StringView("wrong_chat")) {
        return QStringLiteral("the message is in another chat");
    }
    if (code == QLatin1StringView("name_failed")) {
        return QStringLiteral("could not name the file");
    }
    return code.isEmpty() ? QStringLiteral("not sent") : code;
}

bool DropPendingForRow(ChatTimeline& chat, const TimelineRow& row) {
    if (!IsOutbound(row) || row.msgId.isEmpty()) {
        return false;
    }
    return chat.pending.removeIf([&](const PendingText& text) { return text.msgId == row.msgId; }) > 0;
}

bool DropSentPending(TimelinePart& part, const QString& chatId) {
    const auto chat = part.chats.find(chatId);
    if (chat == part.chats.end()) {
        return false;
    }
    return chat->pending.removeIf([](const PendingText& text) { return !text.msgId.isEmpty(); }) > 0;
}

SentOutcome TakeTextSent(TimelinePart& part, const QString& requestId, const QJsonObject& reply) {
    if (requestId.isEmpty()) {
        return SentOutcome::NoText;
    }
    const QString msgId = Text(reply, QLatin1StringView("msg_id"));
    for (ChatTimeline& chat : part.chats) {
        const auto text = std::ranges::find_if(
            chat.pending, [&](const PendingText& pending) { return pending.requestId == requestId; });
        if (text == chat.pending.end()) {
            continue;
        }
        const bool rowCame = !msgId.isEmpty() && std::ranges::any_of(chat.rows, [&](const TimelineRow& row) {
            return row.msgId == msgId;
        });
        if (msgId.isEmpty() || rowCame) {
            chat.pending.erase(text);
            return SentOutcome::Dropped;
        }
        text->msgId = msgId;
        return SentOutcome::Waits;
    }
    return SentOutcome::NoText;
}

bool MarkPendingFailed(TimelinePart& part, const SendFailure& failure) {
    if (failure.requestId.isEmpty()) {
        return false;
    }
    for (ChatTimeline& chat : part.chats) {
        for (PendingText& text : chat.pending) {
            if (text.requestId == failure.requestId && text.failReason.isEmpty()) {
                text.failReason = failure.reason;
                return true;
            }
        }
    }
    return false;
}

bool FailPendingText(TimelinePart& part, std::uint64_t serial, const QString& reason) {
    PendingText* text = TextBySerial(part, serial);
    if (text == nullptr || !text->failReason.isEmpty()) {
        return false;
    }
    text->failReason = reason;
    return true;
}

bool FailUnanswered(TimelinePart& part) {
    bool changed = false;
    for (ChatTimeline& chat : part.chats) {
        for (PendingText& text : chat.pending) {
            if (!text.requestId.isEmpty() && text.msgId.isEmpty() && text.failReason.isEmpty()) {
                text.failReason = kNoAnswer;
                changed = true;
            }
        }
    }
    return changed;
}

HeadColour DeliveryHeadColour(const TimelineRow& row) {
    const bool file = row.kind == kKindFile;
    if (!IsOutbound(row) || (!file && row.kind != kKindText)) {
        return HeadColour::None;
    }
    const QString& state = row.deliveryState;
    HeadColour colour = HeadColour::None;
    if (state == ladder::kFailed) {
        colour = HeadColour::Red;
    } else if (state.isEmpty() || state == ladder::kPending || state == ladder::kEnqueued) {
        colour = HeadColour::Grey;
    } else if (state == ladder::kSent) {
        colour = file ? HeadColour::Grey : HeadColour::Green;
    } else if (state == ladder::kDelivered || state == ladder::kRead) {
        colour = HeadColour::Green;
    }
    if (colour == HeadColour::Green && row.mirroredFromSibling) {
        return HeadColour::Purple;
    }
    return colour;
}

namespace {

bool IsReadable(const TimelineRow& row) { return !row.decryptFailed && row.deletedAt <= 0; }

bool IsLiveTarget(const TimelineRow& row) { return !row.msgId.isEmpty() && IsReadable(row); }

bool InWindow(const TimelineRow& row, std::int64_t now) { return now - row.displayTs <= kMutationWindowSec; }

}  

bool CanEdit(const TimelineRow& row, std::int64_t now) {
    return row.kind == kKindText && IsOutbound(row) && IsLiveTarget(row) && InWindow(row, now);
}

bool CanDelete(const TimelineRow& row, std::int64_t now) {
    return (row.kind == kKindText || row.kind == kKindFile) && IsOutbound(row) && IsLiveTarget(row) &&
           InWindow(row, now);
}

bool CanReact(const TimelineRow& row) {
    return (row.kind == kKindText || row.kind == kKindFile) && IsLiveTarget(row);
}

bool CanReply(const TimelineRow& row) { return row.kind == kKindText && IsLiveTarget(row); }

bool CanCopy(const TimelineRow& row) {
    return row.kind == kKindText && IsReadable(row) && !Text(row.body, QLatin1StringView("text")).isEmpty();
}

bool ClearTimeline(TimelinePart& part) {
    if (part.chats.isEmpty()) {
        return false;
    }
    part = TimelinePart{};
    return true;
}

}  
