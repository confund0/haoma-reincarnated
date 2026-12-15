
#include "src/core/send.h"

#include <QDateTime>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <cstdint>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/timeline.h"

namespace haoma::desktop::send {
namespace {

Q_LOGGING_CATEGORY(lcSend, "haoma.send")

bool Unlocked(const Store& store) {
    return store.lock.mode == QLatin1StringView(keeper::kModeUnlocked.data(),
                                                static_cast<qsizetype>(keeper::kModeUnlocked.size()));
}

QString SendTextRefusal(const QString& code) {
    if (code == QLatin1StringView("unknown_target")) {
        return QStringLiteral("reply target message not found");
    }
    if (code == QLatin1StringView("wrong_chat")) {
        return QStringLiteral("reply target belongs to a different chat");
    }
    if (code == QLatin1StringView("unsupported_kind")) {
        return QStringLiteral("can only reply to text messages");
    }
    if (code == QLatin1StringView("reply_target_deleted")) {
        return QStringLiteral("reply target has been deleted");
    }
    return RefusalReason(code);
}

QString EditRefusal(const QString& code) {
    if (code == QLatin1StringView("unknown_target")) {
        return QStringLiteral("message to edit not found");
    }
    if (code == QLatin1StringView("lookup_failed")) {
        return QStringLiteral("message to edit could not be read");
    }
    if (code == QLatin1StringView("wrong_chat")) {
        return QStringLiteral("message to edit belongs to a different chat");
    }
    if (code == QLatin1StringView("not_author")) {
        return QStringLiteral("can only edit your own messages");
    }
    if (code == QLatin1StringView("unsupported_kind")) {
        return QStringLiteral("only text messages can be edited");
    }
    if (code == QLatin1StringView("edit_window_expired")) {
        return QStringLiteral("edit window (24h) has passed");
    }
    return RefusalReason(code);
}

const TimelineRow* EditTarget(const Store& store, const EditAt& at) {
    const auto chat = store.timeline.chats.constFind(at.chatId);
    if (chat == store.timeline.chats.cend() || at.msgId.isEmpty()) {
        return nullptr;
    }
    const auto row = std::ranges::find(chat->rows, at.msgId, &TimelineRow::msgId);
    return row == chat->rows.cend() ? nullptr : &*row;
}

QString EditGate(const Store& store, const EditAt& at, std::int64_t now) {
    const TimelineRow* row = EditTarget(store, at);
    if (row == nullptr) {
        return QStringLiteral("unknown_target");
    }
    if (CanEdit(*row, now)) {
        return {};
    }
    if (row->deletedAt > 0) {
        return QStringLiteral("unknown_target");
    }
    return CanEdit(*row, row->displayTs) ? QStringLiteral("edit_window_expired") : QStringLiteral("not_author");
}

OpenEdit* EditOf(Store& store, const EditAt& at) {
    if (!store.drafts.edit || store.drafts.edit->chatId != at.chatId || store.drafts.edit->msgId != at.msgId) {
        return nullptr;
    }
    return &*store.drafts.edit;
}

}  

bool Type(Store& store, const BoxText& box) {
    if (box.chatId.isEmpty() || !Unlocked(store)) {
        return false;
    }
    if (store.drafts.edit && store.drafts.edit->chatId == box.chatId) {
        if (store.drafts.edit->text == box.text) {
            return false;
        }
        store.drafts.edit->text = box.text;
        return true;
    }
    if (box.text.isEmpty()) {
        return store.drafts.messages.remove(box.chatId) > 0;
    }
    if (store.drafts.messages.value(box.chatId) == box.text) {
        return false;
    }
    store.drafts.messages.insert(box.chatId, box.text);
    return true;
}

bool Ask(Store& store, const BoxText& box) {
    store.timeline.sendAsk.reset();
    const QString& chatId = box.chatId;
    const QString trimmed = box.text.trimmed();
    if (!Unlocked(store)) {
        qCDebug(lcSend) << "send to chat" << chatId << ": not unlocked; nothing sent";
        return false;
    }
    if (chatId.isEmpty() || trimmed.isEmpty()) {
        qCDebug(lcSend) << "send to chat" << chatId << ": no chat or a blank text; nothing sent";
        return false;
    }
    store.drafts.messages.remove(chatId);
    PendingText pending;
    pending.chatId = chatId;
    pending.text = trimmed;
    pending.replyTo = store.drafts.replies.take(chatId).msgId;
    pending.at = QDateTime::currentSecsSinceEpoch();
    const std::uint64_t serial = AddPendingText(store.timeline, std::move(pending));
    const auto chat = std::ranges::find(store.chats.rows, chatId, &ChatEntry::chatId);
    if (chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        FailPendingText(store.timeline, serial, kChatNotFound);
        qCDebug(lcSend) << "send to chat" << chatId << "text" << serial << ": chat not held or no peer id; failed";
        return true;
    }
    if (!store.session.haomaConnected) {
        FailPendingText(store.timeline, serial, kNotConnected);
        qCDebug(lcSend) << "send to chat" << chatId << "text" << serial << ": haoma not connected; failed";
        return true;
    }
    store.timeline.sendAsk = serial;
    qCDebug(lcSend) << "send to chat" << chatId << "text" << serial << ": asked";
    return true;
}

bool StartReply(Store& store, const ReplyAt& at) {
    if (!Unlocked(store) || at.chatId.isEmpty() || store.timeline.openChat != at.chatId) {
        qCDebug(lcSend) << "reply in chat" << at.chatId << "to" << at.msgId << ": not unlocked or not open; dropped";
        return false;
    }
    const auto chat = store.timeline.chats.constFind(at.chatId);
    if (chat == store.timeline.chats.cend()) {
        qCDebug(lcSend) << "reply in chat" << at.chatId << "to" << at.msgId << ": chat not held; dropped";
        return false;
    }
    const auto row = std::ranges::find(chat->rows, at.msgId, &TimelineRow::msgId);
    if (at.msgId.isEmpty() || row == chat->rows.cend() || !CanReply(*row)) {
        qCDebug(lcSend) << "reply in chat" << at.chatId << "to" << at.msgId << ": row gone or refused; dropped";
        return false;
    }
    const StagedReply staged{.msgId = at.msgId, .text = row->body.value(QLatin1StringView("text")).toString()};
    const bool editDropped = store.drafts.edit.has_value();
    store.drafts.edit.reset();
    if (store.drafts.replies.value(at.chatId) == staged) {
        return editDropped;
    }
    store.drafts.replies.insert(at.chatId, staged);
    qCDebug(lcSend) << "reply in chat" << at.chatId << "to" << at.msgId << ": staged"
                    << (editDropped ? "; the open edit dropped" : "");
    return true;
}

bool StartEdit(Store& store, const EditAt& at) {
    if (!Unlocked(store) || at.chatId.isEmpty() || store.timeline.openChat != at.chatId) {
        qCDebug(lcSend) << "edit in chat" << at.chatId << "of" << at.msgId << ": not unlocked or not open; dropped";
        return false;
    }
    const TimelineRow* row = EditTarget(store, at);
    if (row == nullptr || !CanEdit(*row, QDateTime::currentSecsSinceEpoch())) {
        qCDebug(lcSend) << "edit in chat" << at.chatId << "of" << at.msgId << ": row gone or refused; dropped";
        return false;
    }
    if (EditOf(store, at) != nullptr) {
        return false;
    }
    const QString before = row->body.value(QLatin1StringView("text")).toString();
    store.drafts.edit = OpenEdit{.chatId = at.chatId,
                                 .msgId = at.msgId,
                                 .before = before,
                                 .text = before,
                                 .requestId = {},
                                 .saving = false,
                                 .refused = {}};
    const bool replyDropped = store.drafts.replies.remove(at.chatId) > 0;
    qCDebug(lcSend) << "edit in chat" << at.chatId << "of" << at.msgId << ": open"
                    << (replyDropped ? "; the staged reply dropped" : "");
    return true;
}

bool CancelEdit(Store& store, const QString& chatId) {
    const bool dropped = store.drafts.edit && store.drafts.edit->chatId == chatId;
    if (dropped) {
        store.drafts.edit.reset();
    }
    qCDebug(lcSend) << "edit in chat" << chatId << ":" << (dropped ? "cancelled" : "none open");
    return dropped;
}

bool SaveEdit(Store& store, const EditSave& save) {
    const EditAt at{.chatId = save.chatId, .msgId = save.msgId};
    OpenEdit* edit = Unlocked(store) ? EditOf(store, at) : nullptr;
    if (edit == nullptr || edit->saving) {
        qCDebug(lcSend) << "save edit in chat" << at.chatId << "of" << at.msgId
                        << ": no such edit open, or saving; nothing sent";
        return false;
    }
    edit->text = save.text;
    if (save.text.trimmed().isEmpty()) {
        edit->refused = QStringLiteral("edit text is empty");
        qCDebug(lcSend) << "save edit in chat" << at.chatId << "of" << at.msgId << ": refused here, a blank text";
        return true;
    }
    QString code;
    const auto chat = std::ranges::find(store.chats.rows, at.chatId, &ChatEntry::chatId);
    if (chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        code = QStringLiteral("unknown_peer");
    } else {
        code = EditGate(store, at, QDateTime::currentSecsSinceEpoch());
    }
    if (!code.isEmpty()) {
        edit->refused = EditRefusal(code);
        qCDebug(lcSend) << "save edit in chat" << at.chatId << "of" << at.msgId << ": refused here, code" << code;
        return true;
    }
    edit->refused.clear();
    edit->saving = true;
    qCDebug(lcSend) << "save edit in chat" << at.chatId << "of" << at.msgId << ": asked";
    return true;
}

std::optional<QJsonObject> SendEditBody(const Store& store, const EditSave& save) {
    const std::optional<OpenEdit>& edit = store.drafts.edit;
    if (!edit || !edit->saving || !edit->requestId.isEmpty() || edit->chatId != save.chatId ||
        edit->msgId != save.msgId) {
        return std::nullopt;
    }
    const QString text = save.text.trimmed();
    const auto chat = std::ranges::find(store.chats.rows, edit->chatId, &ChatEntry::chatId);
    if (text.isEmpty() || chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("peer_id"), chat->peerId},
                       {QLatin1StringView("target_msg_id"), edit->msgId},
                       {QLatin1StringView("text"), text}};
}

std::optional<QJsonObject> SendReactionBody(const Store& store, const ReactPick& pick) {
    const auto chat = std::ranges::find(store.chats.rows, pick.chatId, &ChatEntry::chatId);
    if (pick.chatId.isEmpty() || pick.msgId.isEmpty() || pick.emoji.isEmpty() || chat == store.chats.rows.end() ||
        chat->peerId.isEmpty()) {
        qCDebug(lcSend) << "reaction on" << pick.msgId << "in chat" << pick.chatId << ": not held; not sent";
        return std::nullopt;
    }
    const auto timeline = store.timeline.chats.constFind(pick.chatId);
    const bool same = timeline != store.timeline.chats.cend() &&
                      timeline->reactions.value(pick.msgId).value(QString()).emoji == pick.emoji;
    qCDebug(lcSend) << "reaction on" << pick.msgId << (same ? ": mine; removed" : ": set");
    return QJsonObject{{QLatin1StringView("peer_id"), chat->peerId},
                       {QLatin1StringView("target_msg_id"), pick.msgId},
                       {QLatin1StringView("emoji"), same ? QString() : pick.emoji}};
}

bool EditSent(Store& store, const QString& requestId) {
    std::optional<OpenEdit>& edit = store.drafts.edit;
    if (!edit || !edit->saving || !edit->requestId.isEmpty()) {
        return false;
    }
    if (requestId.isEmpty()) {
        edit->saving = false;
        edit->refused = kNotConnected;
        qCDebug(lcSend) << "send_edit of" << edit->msgId << ": not written; the edit stays open";
        return true;
    }
    edit->requestId = requestId;
    qCDebug(lcSend) << "send_edit id" << requestId << "of" << edit->msgId;
    return false;
}

bool EditDone(Store& store, const QString& requestId) {
    const bool ended = store.drafts.edit && !requestId.isEmpty() && store.drafts.edit->requestId == requestId;
    if (ended) {
        store.drafts.edit.reset();
    }
    qCDebug(lcSend) << "edit_sent id" << requestId << ":" << (ended ? "the edit ends" : "no edit waits");
    return ended;
}

bool EditRefused(Store& store, const Refusal& refusal) {
    std::optional<OpenEdit>& edit = store.drafts.edit;
    const bool waits = edit && !refusal.requestId.isEmpty() && edit->requestId == refusal.requestId;
    qCDebug(lcSend) << "send_edit id" << refusal.requestId << "refused, code" << refusal.code << ":"
                    << (waits ? "the edit stays open" : "no edit waits");
    if (!waits) {
        return false;
    }
    edit->saving = false;
    edit->requestId.clear();
    edit->refused = EditRefusal(refusal.code);
    return true;
}

bool CancelReply(Store& store, const QString& chatId) {
    const bool dropped = store.drafts.replies.remove(chatId) > 0;
    qCDebug(lcSend) << "reply in chat" << chatId << ":" << (dropped ? "cancelled" : "none staged");
    return dropped;
}

bool Refused(Store& store, const Refusal& refusal) {
    const bool failed =
        MarkPendingFailed(store.timeline, {.requestId = refusal.requestId, .reason = SendTextRefusal(refusal.code)});
    qCDebug(lcSend) << "send_text id" << refusal.requestId << "refused, code" << refusal.code << ":"
                    << (failed ? "its text failed" : "no text waits");
    return failed;
}

bool ConnectionLost(Store& store) {
    const bool failed = FailUnanswered(store.timeline);
    if (failed) {
        qCDebug(lcSend) << "connection lost: the texts not answered failed";
    }
    std::optional<OpenEdit>& edit = store.drafts.edit;
    const bool editWaited = edit && edit->saving;
    if (editWaited) {
        edit->saving = false;
        edit->requestId.clear();
        edit->refused = kNotConnected;
        qCDebug(lcSend) << "connection lost: the saving edit of" << edit->msgId << "stays open";
    }
    return failed || editWaited;
}

}  
