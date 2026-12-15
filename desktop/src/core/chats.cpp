
#include "src/core/chats.h"

#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>
#include <utility>

#include "src/core/chat_search.h"
#include "src/core/files.h"
#include "src/core/timeline.h"

namespace haoma::desktop::chats {
namespace {

Q_LOGGING_CATEGORY(lcChats, "haoma.chats")

QString Text(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toString(); }

QString ChatIdOf(const QJsonObject& body) { return Text(body, QLatin1StringView("chat_id")); }

ChatEntry* Find(ChatsPart& chats, const QString& chatId) {
    const auto found = std::ranges::find(chats.rows, chatId, &ChatEntry::chatId);
    return found == chats.rows.end() ? nullptr : &*found;
}

template <typename T>
bool Set(T& field, const T& value) {
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

qint64 Number(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toInteger(); }

bool Flag(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toBool(); }

bool CloseSearchOf(Store& store, const QString& chatId) {
    return store.timeline.search && store.timeline.search->chatId == chatId && chat_search::Close(store);
}

bool DropEditOf(Store& store, const QString& chatId) {
    if (!store.drafts.edit || store.drafts.edit->chatId != chatId) {
        return false;
    }
    qCDebug(lcChats) << "chat" << chatId << ": the open edit of" << store.drafts.edit->msgId << "dropped";
    store.drafts.edit.reset();
    return true;
}

bool Forget(Store& store, const QString& chatId) {
    bool changed = store.timeline.chats.remove(chatId) > 0;
    changed = store.timeline.paging.remove(chatId) > 0 || changed;
    changed = store.drafts.messages.remove(chatId) > 0 || changed;
    changed = store.drafts.replies.remove(chatId) > 0 || changed;
    changed = DropEditOf(store, chatId) || changed;
    if (store.timeline.openChat == chatId) {
        store.timeline.openChat.clear();
        files::LeaveChat(store, chatId);
        qCDebug(lcChats) << "chat" << chatId << ": was open; closed";
        changed = true;
    }
    return CloseSearchOf(store, chatId) || changed;
}

bool AskHead(Store& store, const ChatEntry& chat) {
    if (!store.session.haomaConnected) {
        qCDebug(lcChats) << "chat" << chat.chatId << ": haoma not connected; no page asked";
        return false;
    }
    if (chat.peerId.isEmpty()) {
        qCDebug(lcChats) << "chat" << chat.chatId << ": no peer id; no page asked";
        return false;
    }
    ChatPaging& paging = store.timeline.paging[chat.chatId];
    if (paging.out != ChatPaging::Out::None) {
        qCDebug(lcChats) << "chat" << chat.chatId << ": a page is out; no page asked";
        return false;
    }
    const QList<TimelineRow>& rows = store.timeline.chats.value(chat.chatId).rows;
    paging.out = ChatPaging::Out::Head;
    paging.headAbove = rows.isEmpty() ? 0 : rows.constLast().displayTs;
    store.timeline.pageAsk = PageAsk{chat.chatId, chat.peerId, 0};
    qCDebug(lcChats) << "chat" << chat.chatId << ": newest page asked";
    return true;
}

}  

ChatEntry EntryFromJson(const QJsonObject& chat) {
    ChatEntry row;
    row.chatId = ChatIdOf(chat);
    row.kind = Text(chat, QLatin1StringView("kind")) == QLatin1StringView("group") ? ChatKind::Group : ChatKind::Direct;
    row.peerId = Text(chat, QLatin1StringView("peer_id"));
    row.groupName = Text(chat, QLatin1StringView("group_name"));
    row.groupAlias = Text(chat, QLatin1StringView("group_alias"));
    row.label = Text(chat, QLatin1StringView("label"));
    row.retentionTtl = Number(chat, QLatin1StringView("retention_ttl"));
    row.disableReadReceipts = Flag(chat, QLatin1StringView("disable_read_receipts"));
    row.notificationsMuted = Flag(chat, QLatin1StringView("notifications_muted"));
    row.nickOverride = Text(chat, QLatin1StringView("nick_override"));
    for (const QJsonValue& member : chat.value(QLatin1StringView("members")).toArray()) {
        row.members.append(member.toString());
    }
    row.createdAt = Number(chat, QLatin1StringView("created_at"));
    row.lastActivityAt = Number(chat, QLatin1StringView("last_activity_at"));
    row.unreadCount = Number(chat, QLatin1StringView("unread_count"));
    row.accepting = Flag(chat, QLatin1StringView("accepting"));
    row.sending = Flag(chat, QLatin1StringView("sending"));
    row.chatty = Text(chat, QLatin1StringView("chatty"));
    row.effective = Text(chat, QLatin1StringView("effective"));
    row.waitingForSession = Flag(chat, QLatin1StringView("waiting_for_session"));
    row.waitingForContact = Flag(chat, QLatin1StringView("waiting_for_contact"));
    row.chatStartedAt = Number(chat, QLatin1StringView("chat_started_at"));
    return row;
}

bool TakeList(Store& store, const QJsonArray& chats) {
    QList<ChatEntry> rows;
    rows.reserve(chats.size());
    for (const QJsonValue& value : chats) {
        ChatEntry row = EntryFromJson(value.toObject());
        if (row.chatId.isEmpty()) {
            qCDebug(lcChats) << "listed chat with no chat_id; dropped";
            continue;
        }
        if (std::ranges::find(rows, row.chatId, &ChatEntry::chatId) != rows.end()) {
            qCDebug(lcChats) << "chat" << row.chatId << ": listed twice; the first kept";
            continue;
        }
        rows.append(std::move(row));
    }
    bool changed = false;
    for (const ChatEntry& held : std::as_const(store.chats.rows)) {
        if (std::ranges::find(rows, held.chatId, &ChatEntry::chatId) == rows.end()) {
            qCDebug(lcChats) << "chat" << held.chatId << ": no longer listed";
            changed = Forget(store, held.chatId) || changed;
        }
    }
    qCDebug(lcChats) << "chats listed:" << rows.size();
    return Set(store.chats.rows, rows) || changed;
}

bool TakeUpdated(Store& store, const QJsonObject& chat) {
    ChatEntry row = EntryFromJson(chat);
    if (row.chatId.isEmpty()) {
        qCDebug(lcChats) << "updated chat with no chat_id; dropped";
        return false;
    }
    if (ChatEntry* held = Find(store.chats, row.chatId)) {
        const bool changed = Set(*held, row);
        qCDebug(lcChats) << "chat" << row.chatId << ":" << (changed ? "updated" : "no change");
        return changed;
    }
    qCDebug(lcChats) << "chat" << row.chatId << ": added";
    store.chats.rows.append(std::move(row));
    return true;
}

bool TakeActivity(Store& store, const QJsonObject& body) {
    ChatEntry* held = Find(store.chats, ChatIdOf(body));
    if (held == nullptr) {
        qCDebug(lcChats) << "activity of chat" << ChatIdOf(body) << ": not held; dropped";
        return false;
    }
    return Set(held->lastActivityAt, body.value(QLatin1StringView("last_activity_at")).toInteger());
}

bool TakeUnread(Store& store, const QJsonObject& body) {
    ChatEntry* held = Find(store.chats, ChatIdOf(body));
    if (held == nullptr) {
        qCDebug(lcChats) << "unread of chat" << ChatIdOf(body) << ": not held; dropped";
        return false;
    }
    return Set(held->unreadCount, body.value(QLatin1StringView("unread_count")).toInteger());
}

bool TakePresence(Store& store, const QJsonObject& body) {
    ChatEntry* held = Find(store.chats, ChatIdOf(body));
    if (held == nullptr) {
        qCDebug(lcChats) << "presence of chat" << ChatIdOf(body) << ": not held; dropped";
        return false;
    }
    bool changed = Set(held->accepting, Flag(body, QLatin1StringView("accepting")));
    changed = Set(held->sending, Flag(body, QLatin1StringView("sending"))) || changed;
    changed = Set(held->chatty, Text(body, QLatin1StringView("chatty"))) || changed;
    return Set(held->effective, Text(body, QLatin1StringView("effective"))) || changed;
}

bool TakeSettings(Store& store, const QJsonObject& body) {
    ChatEntry* held = Find(store.chats, ChatIdOf(body));
    if (held == nullptr) {
        qCDebug(lcChats) << "settings of chat" << ChatIdOf(body) << ": not held; dropped";
        return false;
    }
    bool changed = Set(held->retentionTtl, Number(body, QLatin1StringView("retention_ttl")));
    changed = Set(held->disableReadReceipts, Flag(body, QLatin1StringView("disable_read_receipts"))) || changed;
    changed = Set(held->notificationsMuted, Flag(body, QLatin1StringView("notifications_muted"))) || changed;
    changed = Set(held->nickOverride, Text(body, QLatin1StringView("nick_override"))) || changed;
    qCDebug(lcChats) << "settings of chat" << held->chatId << ":" << (changed ? "changed" : "no change");
    return changed;
}

bool Delete(Store& store, const QString& chatId) {
    const bool removed = store.chats.rows.removeIf([&](const ChatEntry& row) { return row.chatId == chatId; }) > 0;
    qCDebug(lcChats) << "chat" << chatId << ":" << (removed ? "deleted" : "not held");
    return Forget(store, chatId) || removed;
}

bool DeletePeer(Store& store, const QString& peerId) {
    if (peerId.isEmpty()) {
        return false;
    }
    QStringList gone;
    for (const ChatEntry& row : std::as_const(store.chats.rows)) {
        if (row.peerId == peerId) {
            gone.append(row.chatId);
        }
    }
    bool changed = false;
    for (const QString& chatId : std::as_const(gone)) {
        changed = Delete(store, chatId) || changed;
    }
    return changed;
}

bool Clear(Store& store, const QString& chatId) {
    bool changed = store.timeline.chats.remove(chatId) > 0;
    changed = store.timeline.paging.remove(chatId) > 0 || changed;
    changed = store.drafts.replies.remove(chatId) > 0 || changed;
    changed = DropEditOf(store, chatId) || changed;
    if (store.timeline.openChat == chatId) {
        changed = files::LeaveChat(store, chatId) || changed;
    }
    qCDebug(lcChats) << "chat" << chatId << ":" << (changed ? "cleared" : "nothing held");
    return CloseSearchOf(store, chatId) || changed;
}

bool Select(Store& store, const QString& chatId) {
    store.timeline.pageAsk.reset();
    const ChatEntry* chat = Find(store.chats, chatId);
    if (chat == nullptr) {
        qCDebug(lcChats) << "select chat" << chatId << ": not held; dropped";
        return false;
    }
    const QString before = store.timeline.openChat;
    bool changed = Set(store.timeline.openChat, chatId);
    if (before != chatId) {
        changed = CloseSearchOf(store, before) || changed;
    }
    if (store.drafts.edit && store.drafts.edit->chatId != chatId) {
        changed = DropEditOf(store, store.drafts.edit->chatId) || changed;
    }
    qCDebug(lcChats) << "chat" << chatId << ": open";
    changed = AskHead(store, *chat) || changed;
    return changed;
}

bool AskOlder(Store& store, const QString& chatId) {
    store.timeline.pageAsk.reset();
    if (chatId.isEmpty() || chatId != store.timeline.openChat) {
        qCDebug(lcChats) << "older page of chat" << chatId << ": not the open chat; dropped";
        return false;
    }
    const ChatEntry* chat = Find(store.chats, chatId);
    const ChatTimeline timeline = store.timeline.chats.value(chatId);
    ChatPaging& paging = store.timeline.paging[chatId];
    if (chat == nullptr || chat->peerId.isEmpty() || !store.session.haomaConnected) {
        qCDebug(lcChats) << "older page of chat" << chatId << ": no peer id or not connected; not asked";
        return false;
    }
    if (paging.out != ChatPaging::Out::None || !paging.hasMore || timeline.rows.isEmpty()) {
        qCDebug(lcChats) << "older page of chat" << chatId << ": a page is out, none left or no row; not asked";
        return false;
    }
    paging.out = ChatPaging::Out::Older;
    store.timeline.pageAsk = PageAsk{chatId, chat->peerId, timeline.rows.constFirst().displayTs + 1};
    qCDebug(lcChats) << "chat" << chatId << ": older page asked";
    return true;
}

bool AskHeadAgain(Store& store) {
    store.timeline.pageAsk.reset();
    const ChatEntry* chat = Find(store.chats, store.timeline.openChat);
    return chat != nullptr && AskHead(store, *chat);
}

bool TakePage(Store& store, const QString& chatId, bool hasMore, qsizetype added) {
    if (chatId.isEmpty() || Find(store.chats, chatId) == nullptr) {
        qCDebug(lcChats) << "page of chat" << chatId << ": not held; pages kept";
        return false;
    }
    ChatPaging& paging = store.timeline.paging[chatId];
    const ChatPaging before = paging;
    const bool more = hasMore && (paging.out != ChatPaging::Out::Older || added > 0);
    paging.out = ChatPaging::Out::None;
    paging.requestId.clear();
    paging.hasMore = more;
    qCDebug(lcChats) << "page of chat" << chatId << ": added" << added << (more ? "; more left" : "; none left");
    return paging != before;
}

void PageSent(Store& store, const QString& requestId) {
    if (!store.timeline.pageAsk) {
        return;
    }
    const QString chatId = store.timeline.pageAsk->chatId;
    store.timeline.pageAsk.reset();
    const auto paging = store.timeline.paging.find(chatId);
    if (paging == store.timeline.paging.end()) {
        return;
    }
    if (requestId.isEmpty()) {
        qCDebug(lcChats) << "chat" << chatId << ": page not sent; none out";
        paging->out = ChatPaging::Out::None;
        return;
    }
    paging->requestId = requestId;
}

QString ChatOfPage(const Store& store, const QString& requestId) {
    if (requestId.isEmpty()) {
        return {};
    }
    for (auto paging = store.timeline.paging.cbegin(); paging != store.timeline.paging.cend(); ++paging) {
        if (paging->requestId == requestId && paging->out != ChatPaging::Out::None &&
            std::ranges::find(store.chats.rows, paging.key(), &ChatEntry::chatId) != store.chats.rows.cend()) {
            return paging.key();
        }
    }
    return {};
}

bool ForgetBelowAGap(Store& store, const QString& chatId, std::int64_t oldestTs, bool hasMore) {
    const ChatPaging paging = store.timeline.paging.value(chatId);
    if (!hasMore || paging.out != ChatPaging::Out::Head || paging.headAbove == 0 || oldestTs <= paging.headAbove) {
        return false;
    }
    const auto held = store.timeline.chats.find(chatId);
    if (held == store.timeline.chats.end()) {
        return false;
    }
    const qsizetype dropped =
        held->rows.removeIf([&](const TimelineRow& row) { return row.displayTs <= paging.headAbove; });
    if (dropped == 0) {
        return false;
    }
    held->reactions = FoldReactions(held->rows);
    qCDebug(lcChats) << "chat" << chatId << ": a gap below the newest page;" << dropped << "older rows dropped";
    return true;
}

bool PageRefused(Store& store, const QString& requestId) {
    const QString chatId = ChatOfPage(store, requestId);
    if (chatId.isEmpty()) {
        qCDebug(lcChats) << "refused page: no page out has its id";
        return false;
    }
    ChatPaging& paging = store.timeline.paging[chatId];
    paging.out = ChatPaging::Out::None;
    paging.requestId.clear();
    qCDebug(lcChats) << "chat" << chatId << ": page refused";
    return true;
}

bool NoPageOut(Store& store) {
    bool changed = false;
    for (ChatPaging& paging : store.timeline.paging) {
        changed = Set(paging.out, ChatPaging::Out::None) || changed;
        paging.requestId.clear();
    }
    if (changed) {
        qCDebug(lcChats) << "no page out";
    }
    return changed;
}

bool TakeLock(Store& store, bool unlocked, bool haomaStops) {
    bool changed = false;
    if (!unlocked && !store.timeline.openChat.isEmpty()) {
        qCDebug(lcChats) << "chat" << store.timeline.openChat << ": closed at a lock";
        CloseSearchOf(store, store.timeline.openChat);
        store.timeline.openChat.clear();
        changed = true;
    }
    if (haomaStops && store.drafts.edit) {
        qCDebug(lcChats) << "the open edit of" << store.drafts.edit->msgId << ": dropped at a lock";
        store.drafts.edit.reset();
        changed = true;
    }
    if (haomaStops) {
        changed = !store.chats.rows.isEmpty() || !store.timeline.paging.isEmpty() ||
                  !store.drafts.messages.isEmpty() || !store.drafts.replies.isEmpty() || changed;
        store.chats = ChatsPart{};
        store.timeline.paging.clear();
        store.timeline.pageAsk.reset();
        store.drafts.messages.clear();
        store.drafts.replies.clear();
    }
    return changed;
}

}  
