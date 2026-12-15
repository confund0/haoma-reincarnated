
#include "src/core/chat_search.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>

#include "src/core/chats.h"

namespace haoma::desktop::chat_search {
namespace {

Q_LOGGING_CATEGORY(lcSearch, "haoma.search")

void TargetCursor(ChatSearch& search) {
    search.target = search.matches.at(search.cursor).msgId;
    ++search.targetCount;
    search.pagesAsked = 0;
    search.targetFound = false;
}

void Unanswered(ChatSearch& search, const char* why) {
    search.ask = false;
    search.requestId.clear();
    search.failed = true;
    qCDebug(lcSearch) << "chat" << search.chatId << ": search" << why;
}

}  

bool Open(Store& store, const QString& chatId) {
    if (chatId.isEmpty() || chatId != store.timeline.openChat) {
        qCDebug(lcSearch) << "open search of chat" << chatId << ": not the open chat; dropped";
        return false;
    }
    if (store.timeline.search && store.timeline.search->chatId == chatId && !Jump(*store.timeline.search)) {
        qCDebug(lcSearch) << "open search of chat" << chatId << ": open already";
        return false;
    }
    store.timeline.search = ChatSearch{};
    store.timeline.search->chatId = chatId;
    qCDebug(lcSearch) << "chat" << chatId << ": search open";
    return true;
}

bool Run(Store& store, const SearchAsk& ask) {
    const QString& chatId = ask.chatId;
    std::optional<ChatSearch>& search = store.timeline.search;
    if (!search || search->chatId != chatId) {
        qCDebug(lcSearch) << "search chat" << chatId << ": no search of it open; dropped";
        return false;
    }
    const QString trimmed = ask.query.trimmed();
    if (trimmed.isEmpty()) {
        const ChatSearch before = *search;
        search = ChatSearch{};
        search->chatId = chatId;
        search->targetCount = before.targetCount;
        qCDebug(lcSearch) << "chat" << chatId << ": empty query; matches cleared";
        return *search != before;
    }
    if (trimmed == search->query && Loading(*search)) {
        qCDebug(lcSearch) << "chat" << chatId << ": the same query is out; dropped";
        return false;
    }
    if (trimmed == search->query && !search->matches.isEmpty()) {
        const auto count = search->matches.size();
        const qsizetype delta = ask.delta < 0 ? -1 : 1;
        search->cursor = ((search->cursor + delta) % count + count) % count;
        TargetCursor(*search);
        qCDebug(lcSearch) << "chat" << chatId << ": match" << search->cursor + 1 << "of" << count;
        Chase(store);
        return true;
    }
    search->query = trimmed;
    search->matches.clear();
    search->cursor = 0;
    search->truncated = false;
    search->target.clear();
    search->requestId.clear();
    search->failed = false;
    if (!store.session.haomaConnected) {
        Unanswered(*search, "not asked: haoma not connected");
        return true;
    }
    search->ask = true;
    qCDebug(lcSearch) << "chat" << chatId << ": search asked, query length" << trimmed.size();
    return true;
}

bool Close(Store& store) {
    if (!store.timeline.search) {
        return false;
    }
    qCDebug(lcSearch) << "chat" << store.timeline.search->chatId << ": search closed";
    store.timeline.search.reset();
    return true;
}

void Sent(Store& store, const QString& requestId) {
    std::optional<ChatSearch>& search = store.timeline.search;
    if (!search || !search->ask) {
        return;
    }
    if (requestId.isEmpty()) {
        Unanswered(*search, "not sent; none out");
        return;
    }
    search->ask = false;
    search->requestId = requestId;
}

bool TakeReply(Store& store, const QString& requestId, const QJsonObject& body) {
    std::optional<ChatSearch>& search = store.timeline.search;
    if (requestId.isEmpty() || !search || search->requestId != requestId) {
        qCDebug(lcSearch) << "search reply id" << requestId << ": no search waits for it; dropped";
        return false;
    }
    search->requestId.clear();
    search->truncated = body.value(QLatin1StringView("truncated")).toBool();
    search->matches.clear();
    for (const QJsonValue& value : body.value(QLatin1StringView("matches")).toArray()) {
        const QJsonObject match = value.toObject();
        const QString msgId = match.value(QLatin1StringView("msg_id")).toString();
        if (msgId.isEmpty()) {
            continue;
        }
        search->matches.append(
            SearchMatch{msgId, match.value(QLatin1StringView("display_ts")).toInteger()});
    }
    search->cursor = 0;
    qCDebug(lcSearch) << "chat" << search->chatId << ":" << search->matches.size() << "matches"
                      << (search->truncated ? "(truncated)" : "");
    if (search->matches.isEmpty()) {
        search->target.clear();
        return true;
    }
    TargetCursor(*search);
    Chase(store);
    return true;
}

bool Refused(Store& store, const QString& requestId) {
    std::optional<ChatSearch>& search = store.timeline.search;
    if (requestId.isEmpty() || !search || search->requestId != requestId) {
        return false;
    }
    Unanswered(*search, "refused");
    return true;
}

bool NoSearchOut(Store& store) {
    std::optional<ChatSearch>& search = store.timeline.search;
    if (!search || !Loading(*search)) {
        return false;
    }
    Unanswered(*search, "out at a connection lost or made; none out");
    return true;
}

bool Chase(Store& store) {
    std::optional<ChatSearch>& search = store.timeline.search;
    if (!search || search->target.isEmpty() || search->targetFound) {
        return false;
    }
    const QString chatId = search->chatId;
    const QList<TimelineRow> rows = store.timeline.chats.value(chatId).rows;
    if (std::ranges::find(rows, search->target, &TimelineRow::msgId) != rows.cend()) {
        qCDebug(lcSearch) << "chat" << chatId << ": the match's row is held";
        search->targetFound = true;
        return true;
    }
    const ChatPaging paging = store.timeline.paging.value(chatId);
    if (paging.out != ChatPaging::Out::None) {
        qCDebug(lcSearch) << "chat" << chatId << ": a page is out; the match waits for it";
        return false;
    }
    if (!store.session.haomaConnected) {
        qCDebug(lcSearch) << "chat" << chatId << ": haoma not connected; the match waits";
        return false;
    }
    if (paging.hasMore && search->pagesAsked < kChasePages && chats::AskOlder(store, chatId)) {
        ++search->pagesAsked;
        qCDebug(lcSearch) << "chat" << chatId << ": older page" << search->pagesAsked << "asked for the match";
        return true;
    }
    qCDebug(lcSearch) << "chat" << chatId << ": the match's row was not found after" << search->pagesAsked
                      << "pages; missed";
    if (Jump(*search)) {
        ReplyMiss& miss = store.timeline.replyMiss;
        miss.chatId = chatId;
        miss.msgId = search->target;
        ++miss.count;
        qCDebug(lcSearch) << "chat" << chatId << ": reply jump to" << miss.msgId << "missed; miss" << miss.count;
        search.reset();
        return true;
    }
    search->target.clear();
    return true;
}

bool OpenReply(Store& store, const ReplyAt& at) {
    if (at.chatId.isEmpty() || at.msgId.isEmpty() || at.chatId != store.timeline.openChat) {
        qCDebug(lcSearch) << "open reply in chat" << at.chatId << "to" << at.msgId << ": not the open chat; dropped";
        return false;
    }
    std::optional<ChatSearch>& search = store.timeline.search;
    if (!search || search->chatId != at.chatId || Loading(*search)) {
        search = ChatSearch{};
        search->chatId = at.chatId;
        search->jump = true;
    }
    search->target = at.msgId;
    ++search->targetCount;
    search->pagesAsked = 0;
    search->targetFound = false;
    qCDebug(lcSearch) << "chat" << at.chatId << ": open reply to" << at.msgId << (Jump(*search) ? "(jump)" : "");
    Chase(store);
    return true;
}

bool Jump(const ChatSearch& search) { return search.jump && !search.target.isEmpty(); }

bool Loading(const ChatSearch& search) { return search.ask || !search.requestId.isEmpty(); }

QString Counter(const ChatSearch& search) {
    if (search.matches.isEmpty()) {
        if (search.query.isEmpty() || search.failed) {
            return QStringLiteral("—/—");
        }
        return Loading(search) ? QStringLiteral("…") : QStringLiteral("0/0");
    }
    return QStringLiteral("%1/%2%3")
        .arg(search.cursor + 1)
        .arg(search.matches.size())
        .arg(search.truncated ? QStringLiteral("+") : QString());
}

}  
