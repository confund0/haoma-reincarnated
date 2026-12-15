#include "src/core/files.h"

#include <QDateTime>
#include <QFile>
#include <QLatin1StringView>
#include <QStringView>
#include <QLoggingCategory>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

#include "src/core/bubble_text.h"
#include "src/core/clipboard.h"
#include "src/core/events_map.h"
#include "src/core/files_list.h"
#include "src/core/image_decode.h"
#include "src/core/timeline.h"

namespace haoma::desktop::files {
namespace {

Q_LOGGING_CATEGORY(lcFiles, "haoma.files")

constexpr QLatin1StringView kStateReady("ready");
constexpr QLatin1StringView kStateFailedTransient("failed_transient");
constexpr QLatin1StringView kChatId("chat_id");
constexpr QLatin1StringView kMsgId("msg_id");
constexpr QLatin1StringView kDefaultName("attachment");

bool Unlocked(const Store& store) {
    return store.lock.mode == QLatin1StringView(keeper::kModeUnlocked.data(),
                                                static_cast<qsizetype>(keeper::kModeUnlocked.size()));
}

QString State(const TimelineRow& row) { return row.body.value(QLatin1StringView("state")).toString(); }

bool LiveFile(const TimelineRow& row) { return row.kind == kKindFile && row.deletedAt <= 0 && !row.msgId.isEmpty(); }

const TimelineRow* RowOf(const Store& store, const FileAt& at) {
    const auto chat = store.timeline.chats.constFind(at.chatId);
    if (at.msgId.isEmpty() || chat == store.timeline.chats.cend()) {
        return nullptr;
    }
    const auto row = std::ranges::find(chat->rows, at.msgId, &TimelineRow::msgId);
    return row == chat->rows.cend() ? nullptr : &*row;
}

const TimelineRow* RowAtClick(const Store& store, const FileAt& at, bool (*gate)(const TimelineRow&)) {
    if (!Unlocked(store) || at.chatId.isEmpty() || store.timeline.openChat != at.chatId) {
        qCDebug(lcFiles) << "chat" << at.chatId << "msg" << at.msgId << ": not unlocked or not open; not sent";
        return nullptr;
    }
    const TimelineRow* row = RowOf(store, at);
    if (row == nullptr || !gate(*row)) {
        qCDebug(lcFiles) << "chat" << at.chatId << "msg" << at.msgId << ": row gone or refused; not sent";
        return nullptr;
    }
    return row;
}

bool AllowedAtClick(const Store& store, const FileAt& at, bool (*gate)(const TimelineRow&),
                    bool (*listGate)(const FileEntry&)) {
    if (RowOf(store, at) != nullptr) {
        return RowAtClick(store, at, gate) != nullptr;
    }
    const FileEntry* entry = ListedRow(store, at);
    if (!Unlocked(store) || store.timeline.openChat != at.chatId || entry == nullptr || !listGate(*entry)) {
        qCDebug(lcFiles) << "chat" << at.chatId << "msg" << at.msgId << ": not held, not listed or refused; not sent";
        return false;
    }
    return true;
}

QString SizeAndMime(const Store& store, const FileAt& at) {
    const TimelineRow* row = RowOf(store, at);
    if (row == nullptr) {
        return QStringLiteral("(row not held)");
    }
    return QStringLiteral("size %1 mime %2")
        .arg(row->body.value(QLatin1StringView("size")).toInteger())
        .arg(row->body.value(QLatin1StringView("mime")).toString());
}

void SetWords(FilesPart& part, const QString& words) {
    part.words = words;
    ++part.wordsCount;
}

void Append(QStringList& list, const QString& msgId) {
    if (!list.contains(msgId)) {
        list.append(msgId);
    }
}

bool PlainName(const QString& name) {
    return !name.isEmpty() && !name.contains(QLatin1Char('/')) && name != QLatin1StringView(".") &&
           name != QLatin1StringView("..");
}

bool Dropped(const char32_t point) {
    const QChar::Category category = QChar::category(point);
    return category == QChar::Other_Control || category == QChar::Other_Format;
}

bool WipeTransient(FilesPart& part, const QString& msgId) {
    if (part.transients.removeAll(msgId) == 0) {
        return false;
    }
    Append(part.wipeAsk, msgId);
    return true;
}

bool DropImages(FilesPart& part) {
    const bool changed = !part.images.isEmpty() || !part.imageOut.msgId.isEmpty() || !part.noImage.isEmpty() ||
                         !part.view.msgId.isEmpty() || !part.inView.isEmpty() || !part.copy.msgId.isEmpty();
    if (!part.images.isEmpty()) {
        part.images.clear();
        ++part.imagesCount;
    }
    part.heldOrder.clear();
    part.imageOut = ImageOut{};
    part.noImage.clear();
    part.inView.clear();
    part.view = ImageView{};
    part.copy = ImageCopy{};
    return changed;
}

void CapImages(FilesPart& part) {
    QStringList kept;
    for (const QString& msgId : std::as_const(part.heldOrder)) {
        if (!part.images.contains(msgId)) {
            continue;
        }
        if (part.images.size() > kMaxHeldImages && !part.inView.contains(msgId)) {
            part.images.remove(msgId);
            qCDebug(lcFiles) << "msg" << msgId << ": over" << kMaxHeldImages << "pictures, not in view; dropped";
            continue;
        }
        kept.append(msgId);
    }
    part.heldOrder = kept;
}

bool DropImageOf(FilesPart& part, const QString& msgId) {
    bool changed = part.noImage.remove(msgId);
    part.heldOrder.removeOne(msgId);
    if (part.images.remove(msgId) > 0) {
        ++part.imagesCount;
        changed = true;
    }
    if (part.imageOut.msgId == msgId) {
        part.imageOut = ImageOut{};
        changed = true;
    }
    if (part.view.msgId == msgId) {
        part.view = ImageView{};
        changed = true;
    }
    if (part.copy.msgId == msgId) {
        part.copy = ImageCopy{};
        changed = true;
    }
    if (changed) {
        qCDebug(lcFiles) << "msg" << msgId << ": row gone; its picture goes";
    }
    return changed;
}

constexpr QLatin1StringView kNotCopied("The picture could not be copied.");

QImage ImageOf(const QJsonObject& reply, int maxSide) {
    const QString sniffed = reply.value(QLatin1StringView("sniffed_mime")).toString();
    if (!reply.value(QLatin1StringView("mime_matches")).toBool()) {
        qCDebug(lcFiles) << "image_stream_ready: sniffed" << sniffed << "does not match the declared mime";
        return {};
    }
    QByteArray bytes = QByteArray::fromBase64(reply.value(QLatin1StringView("bytes_b64")).toString().toLatin1());
    QImage image = image_decode::Decode(bytes, sniffed, maxSide);
    bytes.fill('\0');
    return image;
}

}  

bool CanOpen(const TimelineRow& row) { return LiveFile(row) && !row.decryptFailed && State(row) == kStateReady; }

bool CanSaveAs(const TimelineRow& row) { return CanOpen(row); }

bool CanRetry(const TimelineRow& row) { return LiveFile(row) && State(row) == kStateFailedTransient; }

bool ImageMime(const QString& mime) {
    return mime == QLatin1StringView("image/jpeg") || mime == QLatin1StringView("image/png") ||
           mime == QLatin1StringView("image/gif") || mime == QLatin1StringView("image/webp");
}

QString SafeName(const QString& senderName) {
    QString name;
    for (const char32_t point : senderName.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1).toUcs4()) {
        if (!Dropped(point)) {
            name.append(QStringView(QChar::fromUcs4(point)));
        }
    }
    name = name.trimmed();
    while (name.startsWith(QLatin1Char('.'))) {
        name.remove(0, 1);
    }
    return name.isEmpty() ? QString(kDefaultName) : name;
}

std::optional<QJsonObject> OpenFileBody(const Store& store, const FileAt& at) {
    if (!AllowedAtClick(store, at, CanOpen, CanOpen)) {
        return std::nullopt;
    }
    return QJsonObject{{kChatId, at.chatId}, {kMsgId, at.msgId}};
}

std::optional<QJsonObject> SaveFileBody(const Store& store, const SaveAt& at) {
    if (!AllowedAtClick(store, {.chatId = at.chatId, .msgId = at.msgId}, CanSaveAs, CanSaveAs)) {
        return std::nullopt;
    }
    if (at.destDir.isEmpty() || !PlainName(at.name)) {
        qCDebug(lcFiles) << "save of" << at.msgId << "in chat" << at.chatId << ": no folder or no plain name; not sent";
        return std::nullopt;
    }
    return QJsonObject{{kChatId, at.chatId}, {kMsgId, at.msgId}, {QLatin1StringView("dest_dir"), at.destDir}};
}

std::optional<QJsonObject> RetryFilesBody(const Store& store, const FileAt& at) {
    if (RowAtClick(store, at, CanRetry) == nullptr) {
        return std::nullopt;
    }
    return QJsonObject{};
}

std::optional<QJsonObject> WipeBody(const Store& store) {
    if (store.files.wipeAsk.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{kMsgId, store.files.wipeAsk.first()}};
}

void OpenSent(Store& store, const FileAt& at, const QString& requestId) {
    if (requestId.isEmpty()) {
        qCDebug(lcFiles) << "open_file of" << at.msgId << "in chat" << at.chatId << ": not written";
        return;
    }
    store.files.opens.insert(at.msgId, {.chatId = at.chatId, .requestId = requestId, .visit = store.files.visit});
    qCDebug(lcFiles).noquote() << "open_file id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                               << SizeAndMime(store, {.chatId = at.chatId, .msgId = at.msgId});
}

void SaveSent(Store& store, const SaveAt& at, const QString& requestId) {
    if (requestId.isEmpty()) {
        qCDebug(lcFiles) << "save_file of" << at.msgId << "in chat" << at.chatId << ": not written";
        return;
    }
    store.files.saves.insert(requestId, {.chatId = at.chatId, .msgId = at.msgId, .wantedName = at.name});
    qCDebug(lcFiles).noquote() << "save_file id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                               << SizeAndMime(store, {.chatId = at.chatId, .msgId = at.msgId});
}

bool WipeSent(Store& store, const QString& requestId) {
    if (store.files.wipeAsk.isEmpty()) {
        return false;
    }
    if (requestId.isEmpty()) {
        qCDebug(lcFiles) << "wipe_open_transient msg" << store.files.wipeAsk.first() << ": not written; held,"
                         << store.files.wipeAsk.size() << "held";
        return false;
    }
    qCDebug(lcFiles) << "wipe_open_transient id" << requestId << "msg" << store.files.wipeAsk.first();
    store.files.wipeAsk.removeFirst();
    return !store.files.wipeAsk.isEmpty();
}

void NewVisit(Store& store) { ++store.files.visit; }

bool LeaveChat(Store& store, const QString& leftChat) {
    FilesPart& part = store.files;
    bool changed = DropImages(part);
    if (part.list != FilesList{}) {
        part.list = FilesList{};
        changed = true;
    }
    if (const auto chat = store.timeline.chats.find(leftChat); chat != store.timeline.chats.end()) {
        changed = chat->files.removeIf([](const PendingFile& file) { return !file.failReason.isEmpty(); }) > 0 ||
                  changed;
    }
    if (part.transients.isEmpty()) {
        return changed;
    }
    qCDebug(lcFiles) << "chat left:" << part.transients.size() << "open copies go";
    for (const QString& msgId : part.transients) {
        Append(part.wipeAsk, msgId);
    }
    part.transients.clear();
    return true;
}

bool RowGone(Store& store, const QString& msgId) {
    if (msgId.isEmpty()) {
        return false;
    }
    const bool image = DropImageOf(store.files, msgId);
    const bool listed = DropListed(store.files, msgId);
    if (!WipeTransient(store.files, msgId)) {
        return image || listed;
    }
    qCDebug(lcFiles) << "msg" << msgId << ": row deleted; its open copy goes";
    return true;
}

bool CancelOpen(Store& store, const QString& msgId) {
    const bool moved = !msgId.isEmpty() && WipeTransient(store.files, msgId);
    qCDebug(lcFiles) << "msg" << msgId << ": open cancelled;" << (moved ? "its open copy goes" : "no open copy held");
    return moved;
}

bool TakeLock(Store& store, bool haomaStops) {
    store.timeline.fileAsk.reset();
    FilesPart& part = store.files;
    const FilesPart before = part;
    if (haomaStops) {
        part = FilesPart{};
        part.visit = before.visit;
        part.imagesCount = before.imagesCount + (before.images.isEmpty() ? 0U : 1U);
    } else {
        for (const QString& msgId : before.transients) {
            Append(part.wipeAsk, msgId);
        }
        part.transients.clear();
        part.saves.clear();
        part.ready = OpenReady{};
        part.words.clear();
        DropImages(part);
        part.list = FilesList{};
    }
    part.ready.count = before.ready.count;
    part.wordsCount = before.wordsCount;
    const bool changed = part != before;
    ++part.visit;
    if (!changed) {
        return false;
    }
    qCDebug(lcFiles) << "lock:" << (haomaStops ? "the part dropped" : "open copies go, saves dropped");
    return true;
}

bool TakeOpenReady(Store& store, const QString& requestId, const QJsonObject& reply) {
    FilesPart& part = store.files;
    auto open = part.opens.begin();
    while (open != part.opens.end() && open->requestId != requestId) {
        ++open;
    }
    if (requestId.isEmpty() || open == part.opens.end()) {
        qCDebug(lcFiles) << "file_open_ready id" << requestId << ": no open out; dropped";
        return false;
    }
    const FileAt at{.chatId = open->chatId, .msgId = open.key()};
    const bool sameVisit = open->visit == part.visit;
    part.opens.erase(open);
    const QString sniffed = reply.value(QLatin1StringView("sniffed_mime")).toString();
    const bool matches = reply.value(QLatin1StringView("mime_matches")).toBool();
    if (!sameVisit || !Unlocked(store) || store.timeline.openChat != at.chatId) {
        Append(part.wipeAsk, at.msgId);
        qCDebug(lcFiles) << "file_open_ready id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                         << ": chat left or locked since the Open; the copy goes";
        return true;
    }
    Append(part.transients, at.msgId);
    const TimelineRow* row = RowOf(store, at);
    const FileEntry* listed = row == nullptr ? ListedRow(store, at) : nullptr;
    QString declared;
    if (row != nullptr) {
        declared = row->body.value(QLatin1StringView("mime")).toString();
    } else if (listed != nullptr) {
        declared = listed->mime;
    }
    part.ready = {.chatId = at.chatId,
                  .msgId = at.msgId,
                  .path = reply.value(QLatin1StringView("full_path")).toString(),
                  .sniffedMime = sniffed,
                  .declaredMime = declared,
                  .mimeMatches = matches,
                  .count = part.ready.count + 1};
    qCDebug(lcFiles).noquote() << "file_open_ready id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                               << SizeAndMime(store, at) << "sniffed" << sniffed << "matches" << matches;
    return true;
}

bool TakeSaved(Store& store, const QString& requestId, const QJsonObject& reply) {
    FilesPart& part = store.files;
    const auto save = part.saves.constFind(requestId);
    if (requestId.isEmpty() || save == part.saves.cend()) {
        qCDebug(lcFiles) << "file_saved id" << requestId << ": no save out; dropped, haoma's file stays";
        return false;
    }
    const FileSave saved = *save;
    part.saves.erase(save);
    if (!Unlocked(store)) {
        qCDebug(lcFiles) << "file_saved id" << requestId << ": locked; dropped, haoma's file stays";
        return true;
    }
    const std::filesystem::path from(
        QFile::encodeName(reply.value(QLatin1StringView("full_path")).toString()).toStdString());
    const QString haomaName = QFile::decodeName(QByteArray::fromStdString(from.filename().string()));
    std::error_code error;
    if (PlainName(saved.wantedName) && saved.wantedName != haomaName) {
        std::filesystem::rename(from, from.parent_path() / QFile::encodeName(saved.wantedName).toStdString(), error);
    }
    const FileAt at{.chatId = saved.chatId, .msgId = saved.msgId};
    if (error) {
        qCDebug(lcFiles).noquote() << "file_saved id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                                   << SizeAndMime(store, at) << ": rename failed, errno" << error.value()
                                   << "; haoma's file stays";
        SetWords(part, QStringLiteral("Saved as %1.").arg(haomaName));
        return true;
    }
    qCDebug(lcFiles).noquote() << "file_saved id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                               << SizeAndMime(store, at) << ": saved";
    SetWords(part, QStringLiteral("Saved."));
    return true;
}

void TakeRetried(const QString& requestId, const QJsonObject& reply) {
    qCDebug(lcFiles) << "retry_files_result id" << requestId << "enqueued"
                     << reply.value(QLatin1StringView("enqueued")).toInteger();
}

QString RefusalWords(const QString& code) {
    if (code == QLatin1StringView("not_ready")) {
        return QStringLiteral("The file is not ready.");
    }
    if (code == QLatin1StringView("unknown_msg")) {
        return QStringLiteral("The file is gone.");
    }
    if (code == QLatin1StringView("dest_missing") || code == QLatin1StringView("dest_not_dir") ||
        code == QLatin1StringView("dest_stat_failed")) {
        return QStringLiteral("That folder is gone.");
    }
    if (code == QLatin1StringView("internal")) {
        return QStringLiteral("Something went wrong.");
    }
    if (code == QLatin1StringView("write_failed")) {
        return QStringLiteral("The file could not be written.");
    }
    if (code == QLatin1StringView("unseal_failed")) {
        return QStringLiteral("The file could not be read.");
    }
    return RefusalReason(code);
}

bool Refused(Store& store, const Refusal& refusal) {
    FilesPart& part = store.files;
    if (refusal.request == QLatin1StringView(wire::kOpenFile.data(), static_cast<qsizetype>(wire::kOpenFile.size()))) {
        part.opens.removeIf([&](const QHash<QString, FileOpen>::iterator& entry) {
            return entry->requestId == refusal.requestId;
        });
    } else if (refusal.request ==
               QLatin1StringView(wire::kSaveFile.data(), static_cast<qsizetype>(wire::kSaveFile.size()))) {
        part.saves.remove(refusal.requestId);
    }
    qCDebug(lcFiles).noquote() << refusal.request << "id" << refusal.requestId << "refused:" << refusal.code;
    if (!Unlocked(store)) {
        return false;
    }
    SetWords(part, RefusalWords(refusal.code));
    return true;
}

bool WantsImage(const Store& store, const TimelineRow& row) {
    return CanOpen(row) && ImageMime(row.body.value(QLatin1StringView("mime")).toString()) &&
           !store.files.images.contains(row.msgId) && !store.files.noImage.contains(row.msgId);
}

bool TakeInView(Store& store, const QString& chatId, const QStringList& msgIds) {
    if (!Unlocked(store) || chatId.isEmpty() || store.timeline.openChat != chatId) {
        qCDebug(lcFiles) << "in view of chat" << chatId << ": not unlocked or not open; dropped";
        return false;
    }
    store.files.inView = msgIds;
    return false;
}

bool OpenView(Store& store, const ViewAt& at) {
    if (!AllowedAtClick(store, {.chatId = at.chatId, .msgId = at.msgId}, CanOpen, CanView) || at.maxSide <= 0) {
        return false;
    }
    store.files.view = {.chatId = at.chatId,
                        .msgId = at.msgId,
                        .maxSide = at.maxSide,
                        .asked = false,
                        .requestId = {},
                        .image = {},
                        .failed = false};
    qCDebug(lcFiles).noquote() << "viewer of chat" << at.chatId << "msg" << at.msgId << "opens, side" << at.maxSide
                               << SizeAndMime(store, {.chatId = at.chatId, .msgId = at.msgId});
    return true;
}

bool CloseView(Store& store) {
    if (store.files.view.msgId.isEmpty()) {
        return false;
    }
    qCDebug(lcFiles) << "viewer of msg" << store.files.view.msgId << "closed; its picture goes";
    store.files.view = ImageView{};
    return true;
}

bool IsImage(const TimelineRow& row) {
    return LiveFile(row) && ImageMime(row.body.value(QLatin1StringView("mime")).toString());
}

bool CanCopyImage(const TimelineRow& row) { return IsImage(row) && CanOpen(row); }

bool CopyImage(Store& store, const FileAt& at) {
    if (RowAtClick(store, at, CanCopyImage) == nullptr) {
        return false;
    }
    if (!store.files.copy.requestId.isEmpty()) {
        qCDebug(lcFiles) << "copy of msg" << at.msgId << "replaces image_stream id" << store.files.copy.requestId;
    }
    store.files.copy = {.chatId = at.chatId, .msgId = at.msgId, .asked = false, .requestId = {}};
    qCDebug(lcFiles).noquote() << "copy of chat" << at.chatId << "msg" << at.msgId << "asks its picture"
                               << SizeAndMime(store, at);
    return true;
}

std::optional<QJsonObject> ImageStreamBody(const Store& store) {
    const FilesPart& part = store.files;
    const QString& chatId = store.timeline.openChat;
    if (!Unlocked(store) || chatId.isEmpty()) {
        return std::nullopt;
    }
    if (!part.view.msgId.isEmpty() && !part.view.asked && part.view.chatId == chatId) {
        return QJsonObject{{kChatId, chatId}, {kMsgId, part.view.msgId}};
    }
    if (!part.copy.msgId.isEmpty() && !part.copy.asked && part.copy.chatId == chatId) {
        return QJsonObject{{kChatId, chatId}, {kMsgId, part.copy.msgId}};
    }
    const auto chat = store.timeline.chats.constFind(chatId);
    if (!part.imageOut.requestId.isEmpty() || part.inView.isEmpty() || chat == store.timeline.chats.cend()) {
        return std::nullopt;
    }
    for (auto row = chat->rows.crbegin(); row != chat->rows.crend(); ++row) {
        if (part.inView.contains(row->msgId) && WantsImage(store, *row)) {
            return QJsonObject{{kChatId, chatId}, {kMsgId, row->msgId}};
        }
    }
    return std::nullopt;
}

bool ImageSent(Store& store, const FileAt& at, const QString& requestId) {
    FilesPart& part = store.files;
    const bool viewer = !part.view.asked && part.view.msgId == at.msgId && part.view.chatId == at.chatId;
    const bool copy =
        !viewer && !part.copy.asked && part.copy.msgId == at.msgId && part.copy.chatId == at.chatId;
    const char* forWhom = "for the timeline";
    if (viewer) {
        forWhom = "for the viewer";
    } else if (copy) {
        forWhom = "for a copy";
    }
    qCDebug(lcFiles).noquote() << "image_stream id" << requestId << "chat" << at.chatId << "msg" << at.msgId
                               << SizeAndMime(store, at) << forWhom << (requestId.isEmpty() ? ": not written" : "");
    if (viewer) {
        part.view.asked = true;
        part.view.requestId = requestId;
        part.view.failed = requestId.isEmpty();
        return false;
    }
    if (copy) {
        if (requestId.isEmpty()) {
            part.copy = ImageCopy{};
            SetWords(part, QString(kNotCopied));
            return true;
        }
        part.copy.asked = true;
        part.copy.requestId = requestId;
        return false;
    }
    if (requestId.isEmpty()) {
        return false;
    }
    part.imageOut = {.chatId = at.chatId, .msgId = at.msgId, .requestId = requestId};
    return false;
}

bool TakeImage(Store& store, const QString& requestId, const QJsonObject& reply) {
    FilesPart& part = store.files;
    if (requestId.isEmpty()) {
        return false;
    }
    if (part.view.requestId == requestId) {
        part.view.requestId.clear();
        if (!Unlocked(store) || store.timeline.openChat != part.view.chatId) {
            qCDebug(lcFiles) << "image_stream_ready id" << requestId << ": chat left or locked; dropped";
            part.view = ImageView{};
            return true;
        }
        part.view.image = ImageOf(reply, part.view.maxSide);
        part.view.failed = part.view.image.isNull();
        qCDebug(lcFiles) << "image_stream_ready id" << requestId << "chat" << part.view.chatId << "msg"
                         << part.view.msgId << "for the viewer:" << (part.view.failed ? "no picture" : "shown");
        return true;
    }
    if (part.copy.requestId == requestId) {
        const ImageCopy copy = part.copy;
        part.copy = ImageCopy{};
        if (!Unlocked(store) || store.timeline.openChat != copy.chatId) {
            qCDebug(lcFiles) << "image_stream_ready id" << requestId << "for a copy: chat left or locked; dropped";
            return false;
        }
        const QImage image = image_decode::PixelsOnly(ImageOf(reply, kCopyImageSide));
        if (image.isNull() || !clipboard::Take(store, {.text = {}, .html = {}, .image = image})) {
            qCDebug(lcFiles) << "image_stream_ready id" << requestId << "chat" << copy.chatId << "msg" << copy.msgId
                             << "for a copy: no picture; nothing put";
            SetWords(part, QString(kNotCopied));
            return true;
        }
        qCDebug(lcFiles) << "image_stream_ready id" << requestId << "chat" << copy.chatId << "msg" << copy.msgId
                         << "for a copy: put, size" << image.size();
        return true;
    }
    if (part.imageOut.requestId != requestId) {
        qCDebug(lcFiles) << "image_stream_ready id" << requestId << ": no image_stream out; dropped";
        return false;
    }
    const ImageOut out = part.imageOut;
    part.imageOut = ImageOut{};
    if (!Unlocked(store) || store.timeline.openChat != out.chatId) {
        qCDebug(lcFiles) << "image_stream_ready id" << requestId << "chat" << out.chatId << "msg" << out.msgId
                         << ": chat left or locked; dropped";
        return false;
    }
    const QImage image = ImageOf(reply, kInlineImageSide);
    if (image.isNull()) {
        part.noImage.insert(out.msgId);
        qCDebug(lcFiles) << "image_stream_ready id" << requestId << "chat" << out.chatId << "msg" << out.msgId
                         << ": no picture; not asked again";
        return false;
    }
    part.images.insert(out.msgId, image);
    part.heldOrder.append(out.msgId);
    CapImages(part);
    ++part.imagesCount;
    qCDebug(lcFiles) << "image_stream_ready id" << requestId << "chat" << out.chatId << "msg" << out.msgId
                     << ": held" << image.size();
    return true;
}

bool ImageRefused(Store& store, const QString& requestId, const QString& code) {
    FilesPart& part = store.files;
    if (!requestId.isEmpty() && part.view.requestId == requestId) {
        part.view.requestId.clear();
        part.view.failed = true;
        qCDebug(lcFiles) << "image_stream id" << requestId << "for the viewer refused:" << code;
        return true;
    }
    if (!requestId.isEmpty() && part.copy.requestId == requestId) {
        part.copy = ImageCopy{};
        SetWords(part, QString(kNotCopied));
        qCDebug(lcFiles) << "image_stream id" << requestId << "for a copy refused:" << code << "; nothing put";
        return true;
    }
    if (requestId.isEmpty() || part.imageOut.requestId != requestId) {
        qCDebug(lcFiles) << "image_stream id" << requestId << "refused:" << code << "; no image_stream out";
        return false;
    }
    part.noImage.insert(part.imageOut.msgId);
    qCDebug(lcFiles) << "image_stream id" << requestId << "chat" << part.imageOut.chatId << "msg"
                     << part.imageOut.msgId << "refused:" << code << "; not asked again";
    part.imageOut = ImageOut{};
    return false;
}

bool ConnectionLost(Store& store) {
    FilesPart& part = store.files;
    const bool viewerOut = !part.view.requestId.isEmpty();
    bool changed = viewerOut;
    part.imageOut = ImageOut{};
    if (!part.opens.isEmpty() || !part.saves.isEmpty()) {
        qCDebug(lcFiles) << "connection lost:" << part.opens.size() << "opens and" << part.saves.size()
                         << "saves dropped; the opens' copies go";
        for (auto open = part.opens.cbegin(); open != part.opens.cend(); ++open) {
            Append(part.wipeAsk, open.key());
        }
        part.opens.clear();
        part.saves.clear();
        changed = true;
    }
    if (viewerOut) {
        part.view.requestId.clear();
        part.view.failed = true;
        qCDebug(lcFiles) << "connection lost: the viewer's picture does not come";
    }
    if (!part.sendsOut.isEmpty()) {
        qCDebug(lcFiles) << "connection lost:" << part.sendsOut.size() << "send_file ids do not answer";
        part.sendsOut.clear();
        changed = true;
    }
    if (!part.list.requestId.isEmpty()) {
        qCDebug(lcFiles) << "connection lost: list_files id" << part.list.requestId << "does not answer";
        part.list.requestId.clear();
        part.list.failed = true;
        changed = true;
    }
    if (!part.copy.requestId.isEmpty()) {
        qCDebug(lcFiles) << "connection lost: image_stream id" << part.copy.requestId << "for a copy dropped";
        part.copy = ImageCopy{};
        SetWords(part, QString(kNotCopied));
        changed = true;
    }
    store.timeline.fileAsk.reset();
    bool failed = false;
    for (ChatTimeline& chat : store.timeline.chats) {
        for (PendingFile& file : chat.files) {
            if (file.failReason.isEmpty()) {
                file.failReason = kNoAnswer;
                failed = true;
            }
        }
    }
    if (failed) {
        qCDebug(lcFiles) << "connection lost: the files sent and not answered failed";
    }
    return changed || failed;
}

namespace {

constexpr QLatin1StringView kChatGone("The chat is gone.");
constexpr QLatin1StringView kNoPeer("This chat has no peer to send to.");
constexpr QLatin1StringView kNoHaoma("Not connected to haoma.");

PendingFile* SentWith(TimelinePart& part, const QString& requestId) {
    if (requestId.isEmpty()) {
        return nullptr;
    }
    for (ChatTimeline& chat : part.chats) {
        const auto file = std::ranges::find(chat.files, requestId, &PendingFile::requestId);
        if (file != chat.files.end()) {
            return &*file;
        }
    }
    return nullptr;
}

bool LinkedDeviceChat(const Store& store, const QString& chatId) {
    const auto chat = std::ranges::find(store.chats.rows, chatId, &ChatEntry::chatId);
    if (chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        return false;
    }
    const auto peer = std::ranges::find(store.contacts.rows, chat->peerId, &PeerEntry::id);
    return peer != store.contacts.rows.end() && peer->sibling;
}

QString SendRefusalWords(const Store& store, const QString& chatId, const QString& code) {
    if (code == QLatin1StringView("too_large")) {
        return kTooLarge;
    }
    if (code == QLatin1StringView("file_open")) {
        return kNotReadable;
    }
    if (code == QLatin1StringView("bad_request") && LinkedDeviceChat(store, chatId)) {
        return kLinkedDeviceChat;
    }
    return RefusalReason(code);
}

bool RefuseAsk(Store& store, const SendAt& at, QLatin1StringView words) {
    qCDebug(lcFiles) << "send_file to chat" << at.chatId << ":" << words << "; not sent";
    if (!Unlocked(store)) {
        return false;
    }
    SetWords(store.files, words);
    return true;
}

}  

bool AskSend(Store& store, const SendAt& at) {
    store.timeline.fileAsk.reset();
    if (!Unlocked(store) || at.chatId.isEmpty() || at.path.isEmpty()) {
        qCDebug(lcFiles) << "send_file to chat" << at.chatId << ": not unlocked, or no chat or file; not sent";
        return false;
    }
    const auto chat = std::ranges::find(store.chats.rows, at.chatId, &ChatEntry::chatId);
    if (chat == store.chats.rows.end()) {
        return RefuseAsk(store, at, kChatGone);
    }
    if (chat->peerId.isEmpty()) {
        return RefuseAsk(store, at, kNoPeer);
    }
    if (!store.session.haomaConnected) {
        return RefuseAsk(store, at, kNoHaoma);
    }
    const std::filesystem::path path(QFile::encodeName(at.path).toStdString());
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        return RefuseAsk(store, at, kNotReadable);
    }
    if (size > static_cast<std::uintmax_t>(kMaxSendBytes)) {
        qCDebug(lcFiles) << "send_file to chat" << at.chatId << "size" << size << ": too large";
        return RefuseAsk(store, at, kTooLarge);
    }
    store.timeline.fileAsk = FileAsk{.chatId = at.chatId,
                                     .path = at.path,
                                     .caption = at.caption,
                                     .size = static_cast<qint64>(size),
                                     .compressed = at.compressed};
    qCDebug(lcFiles) << "send_file to chat" << at.chatId << "size" << size << "compressed" << at.compressed
                     << ": asked";
    return true;
}

std::optional<QJsonObject> SendFileBody(const Store& store) {
    const std::optional<FileAsk>& ask = store.timeline.fileAsk;
    if (!ask) {
        return std::nullopt;
    }
    const auto chat = std::ranges::find(store.chats.rows, ask->chatId, &ChatEntry::chatId);
    if (chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        qCDebug(lcFiles) << "send_file to chat" << ask->chatId << ": chat not held; not sent";
        return std::nullopt;
    }
    QJsonObject body{{QLatin1StringView("peer_id"), chat->peerId},
                     {QLatin1StringView("path"), ask->path},
                     {QLatin1StringView("image_mode"),
                      ask->compressed ? QLatin1StringView("compressed") : QLatin1StringView("original")}};
    const QString caption = ask->caption.trimmed();
    if (!caption.isEmpty()) {
        body.insert(QLatin1StringView("caption"), caption);
    }
    return body;
}

bool FileOut(Store& store, const QString& requestId) {
    const std::optional<FileAsk> ask = std::exchange(store.timeline.fileAsk, std::nullopt);
    if (!ask) {
        return false;
    }
    if (requestId.isEmpty()) {
        qCDebug(lcFiles) << "send_file to chat" << ask->chatId << ": not written";
        SetWords(store.files, kNoHaoma);
        return true;
    }
    qCDebug(lcFiles) << "send_file id" << requestId << "to chat" << ask->chatId << "size" << ask->size
                     << ": sending";
    store.files.sendsOut.insert(requestId);
    const auto chat = store.timeline.chats.find(ask->chatId);
    if (chat == store.timeline.chats.end()) {
        return false;
    }
    chat->files.append(PendingFile{.requestId = requestId,
                                   .chatId = ask->chatId,
                                   .size = ask->size,
                                   .at = QDateTime::currentSecsSinceEpoch(),
                                   .failReason = {}});
    return true;
}

bool TakeFileSent(Store& store, const QString& requestId, const QJsonObject& reply) {
    const qint64 size = reply.value(QLatin1StringView("size")).toInteger();
    const bool out = store.files.sendsOut.remove(requestId);
    bool changed = false;
    for (ChatTimeline& chat : store.timeline.chats) {
        changed = chat.files.removeIf([&](const PendingFile& file) { return file.requestId == requestId; }) > 0 ||
                  changed;
    }
    qCDebug(lcFiles) << "file_sent id" << requestId << "msg" << reply.value(QLatin1StringView("msg_id")).toString()
                     << "size" << size << "mime" << reply.value(QLatin1StringView("mime")).toString() << ":"
                     << (changed ? "its strip goes" : "no strip held");
    if (!changed || !Unlocked(store)) {
        return changed || out;
    }
    SetWords(store.files, QStringLiteral("Sent (%1).").arg(bubble::HumanBytes(size)));
    return true;
}

bool SendRefused(Store& store, const Refusal& refusal) {
    PendingFile* file = SentWith(store.timeline, refusal.requestId);
    const QString chatId = file == nullptr ? QString() : file->chatId;
    const QString words = SendRefusalWords(store, chatId, refusal.code);
    qCDebug(lcFiles) << "send_file id" << refusal.requestId << "chat" << chatId << "refused:" << refusal.code;
    bool changed = store.files.sendsOut.remove(refusal.requestId);
    if (file != nullptr && file->failReason.isEmpty()) {
        file->failReason = words;
        changed = true;
    }
    if (!Unlocked(store)) {
        return changed;
    }
    SetWords(store.files, words);
    return true;
}

}  
