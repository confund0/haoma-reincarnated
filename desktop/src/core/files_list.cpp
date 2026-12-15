#include "src/core/files_list.h"

#include <QJsonArray>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>

#include "src/core/events_map.h"

namespace haoma::desktop::files {
namespace {

Q_LOGGING_CATEGORY(lcFiles, "haoma.files")

constexpr QLatin1StringView kChatId("chat_id");
constexpr QLatin1StringView kStateReady("ready");

bool Unlocked(const Store& store) {
    return store.lock.mode == QLatin1StringView(keeper::kModeUnlocked.data(),
                                                static_cast<qsizetype>(keeper::kModeUnlocked.size()));
}

FileEntry EntryOf(const QJsonObject& file) {
    return {.msgId = file.value(QLatin1StringView("msg_id")).toString(),
            .direction = file.value(QLatin1StringView("direction")).toString(),
            .originalName = file.value(QLatin1StringView("original_name")).toString(),
            .mime = file.value(QLatin1StringView("mime")).toString(),
            .size = file.value(QLatin1StringView("size")).toInteger(),
            .displayTs = file.value(QLatin1StringView("display_ts")).toInteger(),
            .state = file.value(QLatin1StringView("state")).toString(),
            .deliveryState = file.value(QLatin1StringView("delivery_state")).toString(),
            .deletable = file.value(QLatin1StringView("deletable")).toBool()};
}

}  

bool AskList(Store& store, const QString& chatId) {
    if (!Unlocked(store) || chatId.isEmpty() || store.timeline.openChat != chatId) {
        qCDebug(lcFiles) << "view files of chat" << chatId << ": not unlocked or not open; not asked";
        return false;
    }
    if (!store.files.list.requestId.isEmpty()) {
        qCDebug(lcFiles) << "view files of chat" << chatId << "replaces list_files id" << store.files.list.requestId;
    }
    store.files.list = FilesList{};
    store.files.list.chatId = chatId;
    return true;
}

std::optional<QJsonObject> ListFilesBody(const Store& store) {
    const FilesList& list = store.files.list;
    if (!Unlocked(store) || list.chatId.isEmpty() || list.asked || store.timeline.openChat != list.chatId) {
        return std::nullopt;
    }
    return QJsonObject{{kChatId, list.chatId}};
}

bool ListSent(Store& store, const QString& requestId) {
    FilesList& list = store.files.list;
    list.asked = true;
    list.requestId = requestId;
    if (requestId.isEmpty()) {
        qCDebug(lcFiles) << "list_files chat" << list.chatId << ": not written";
        list.failed = true;
        return true;
    }
    qCDebug(lcFiles) << "list_files id" << requestId << "chat" << list.chatId;
    return false;
}

bool TakeList(Store& store, const QString& requestId, const QJsonObject& reply) {
    FilesList& list = store.files.list;
    if (requestId.isEmpty() || list.requestId != requestId) {
        qCDebug(lcFiles) << "files_list id" << requestId << ": no list_files out; dropped";
        return false;
    }
    list.requestId.clear();
    if (!Unlocked(store) || store.timeline.openChat != list.chatId ||
        reply.value(kChatId).toString() != list.chatId) {
        qCDebug(lcFiles) << "files_list id" << requestId << ": chat left, locked or another chat; dropped";
        list = FilesList{};
        return true;
    }
    list.rows.clear();
    for (const QJsonValue& file : reply.value(QLatin1StringView("files")).toArray()) {
        list.rows.append(EntryOf(file.toObject()));
    }
    list.loaded = true;
    qCDebug(lcFiles) << "files_list id" << requestId << "chat" << list.chatId << ":" << list.rows.size() << "rows";
    return true;
}

bool ListRefused(Store& store, const QString& requestId, const QString& code) {
    FilesList& list = store.files.list;
    if (requestId.isEmpty() || list.requestId != requestId) {
        qCDebug(lcFiles) << "list_files id" << requestId << "refused:" << code << "; no list_files out";
        return false;
    }
    list.requestId.clear();
    list.failed = true;
    qCDebug(lcFiles) << "list_files id" << requestId << "chat" << list.chatId << "refused:" << code;
    return true;
}

bool DropListed(FilesPart& part, const QString& msgId) {
    const qsizetype dropped = part.list.rows.removeIf([&msgId](const FileEntry& entry) { return entry.msgId == msgId; });
    if (dropped > 0) {
        qCDebug(lcFiles) << "msg" << msgId << ": row deleted; it leaves the file list";
    }
    return dropped > 0;
}

const FileEntry* ListedRow(const Store& store, const FileAt& at) {
    const FilesList& list = store.files.list;
    if (at.msgId.isEmpty() || at.chatId.isEmpty() || list.chatId != at.chatId || !list.loaded) {
        return nullptr;
    }
    const auto row = std::ranges::find(list.rows, at.msgId, &FileEntry::msgId);
    return row == list.rows.cend() ? nullptr : &*row;
}

bool CanOpen(const FileEntry& entry) { return entry.state == kStateReady; }

bool CanSaveAs(const FileEntry& entry) { return CanOpen(entry); }

bool CanView(const FileEntry& entry) { return CanOpen(entry) && ImageMime(entry.mime); }

QString ListedWhen(std::int64_t displayTs, const QDateTime& now) {
    if (displayTs <= 0) {
        return {};
    }
    const QDateTime when = QDateTime::fromSecsSinceEpoch(displayTs).toLocalTime();
    return when.date() == now.toLocalTime().date() ? when.toString(QStringLiteral("HH:mm"))
                                                   : when.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

}  
