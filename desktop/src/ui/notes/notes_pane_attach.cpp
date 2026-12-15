
#include "src/ui/notes/notes_pane.h"

#include <QDesktopServices>
#include <QJsonValue>
#include <QLoggingCategory>

#include <algorithm>
#include <cstdint>

#include "src/core/events_map.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcPane, "haoma.notes.pane")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QLatin1StringView kKeyArg{"key"};

}  

void NotesPane::TakeAttached(const QJsonObject& attached) { emit AttachedArrived(attached); }

void NotesPane::TakeFoundAttachment(const QJsonObject& found) { emit FoundAttachmentArrived(found); }

void NotesPane::OpenAttachment(LumosNoteEditor* editor, const QString& url, bool image) {
    const char* const what = image ? "image" : "link";
    const QString key = KeyOfEditor(editor);
    if (!part_->running || key.isEmpty()) {
        qCDebug(lcPane) << "open:" << what << "of a closed tab or after the stop; nothing sent";
        return;
    }
    const auto open = part_->openNotes.constFind(key);
    if (open == part_->openNotes.cend() || open->loading) {
        qCDebug(lcPane).noquote() << "open:" << what << "of" << key << "while it loads; nothing sent";
        return;
    }
    ClearLine(key, NoteBanner::Kind::AttachRefused);
    const QString id =
        request_ ? request_(disk::kFindAttachment, {{kKeyArg, key}, {QStringLiteral("url"), url}}) : QString();
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "open:" << what << "of" << key << "not sent";
        return;
    }
    pendingOpenings_.insert(id, editor);
    qCDebug(lcPane).noquote() << "open" << id << ":" << what << "of" << key << "sent";
}

void NotesPane::OpenWebLink(LumosNoteEditor* editor, const QString& url) {
    const QString key = KeyOfEditor(editor);
    if (!part_->running || key.isEmpty()) {
        qCDebug(lcPane) << "open: web link of a closed tab or after the stop; nothing opens";
        return;
    }
    ClearLine(key, NoteBanner::Kind::AttachRefused);
    const QUrl link(url);
    const bool opened = opener_ ? opener_(link) : QDesktopServices::openUrl(link);
    qCDebug(lcPane).noquote() << "open:" << link.scheme() << "link of" << key << ":"
                              << (opened ? "opened" : "no app opened it");
    if (!opened) {
        ShowLine(key, NoteBanner::Kind::AttachRefused, QStringLiteral("Not opened: no app opens this kind of link."));
    }
}

void NotesPane::HandleFoundAttachment(QJsonObject found) {
    const QString id = found.value(QStringLiteral("id")).toString();
    const auto pending = pendingOpenings_.constFind(id);
    if (pending == pendingOpenings_.cend()) {
        qCDebug(lcPane).noquote() << "open" << id << ": not asked for; dropped";
        return;
    }
    LumosNoteEditor* editor = pending->data();
    pendingOpenings_.erase(pending);
    const QString key = KeyOfEditor(editor);
    if (editor == nullptr || key.isEmpty()) {
        qCDebug(lcPane).noquote() << "open" << id << ": the tab is closed; nothing opens";
        return;
    }
    if (!found.value(QStringLiteral("ok")).toBool()) {
        const QString code = found.value(QStringLiteral("code")).toString();
        qCDebug(lcPane).noquote() << "open" << id << ": refused" << code;
        ShowLine(key, NoteBanner::Kind::AttachRefused, OpenRefusedSentence(code));
        return;
    }
    const QUrl url(found.value(QStringLiteral("open")).toString());
    const bool opened = opener_ ? opener_(url) : QDesktopServices::openUrl(url);
    qCDebug(lcPane).noquote() << "open" << id << ":" << (opened ? "opened" : "no app opened it");
    if (!opened) {
        ShowLine(key, NoteBanner::Kind::AttachRefused, QStringLiteral("Not opened: no app opens this kind of file."));
    }
}

bool NotesPane::CanAttach(const NoteEditor* editor) const {
    const QString key = KeyOfEditor(editor);
    if (!part_->running || key.isEmpty() || dynamic_cast<const LumosNoteEditor*>(editor) == nullptr ||
        editor->IsReadOnly()) {
        return false;
    }
    const auto open = part_->openNotes.constFind(key);
    return open != part_->openNotes.cend() && !open->loading && !IsTrashedOpenNote(key) && !IsGoneNote(key);
}

void NotesPane::Attach(LumosNoteEditor* editor, const QStringList& files, AttachMode mode) {
    if (files.isEmpty()) {
        return;
    }
    if (!CanAttach(editor)) {
        qCDebug(lcPane).noquote() << "attach:" << files.size() << "files; the note takes no file now; nothing sent";
        return;
    }
    const QString key = KeyOfEditor(editor);
    ClearLine(key, NoteBanner::Kind::AttachRefused);
    const std::uint64_t batch = ++attachBatches_;
    const QString word = mode == AttachMode::Picture ? QStringLiteral("picture") : QStringLiteral("file");
    for (const QString& file : files) {
        const QString id =
            request_ ? request_(disk::kAttachFile,
                                {{kKeyArg, key}, {QStringLiteral("source"), file}, {QStringLiteral("mode"), word}})
                     : QString();
        if (id.isEmpty()) {
            qCDebug(lcPane).noquote() << "attach for" << key << ": not sent";
            continue;
        }
        pendingAttaches_.insert(id, {.editor = editor, .batch = batch});
        qCDebug(lcPane).noquote() << "attach" << id << ": sent for" << key << "as" << word;
    }
}

void NotesPane::HandleAttached(QJsonObject attached) {
    const QString id = attached.value(QStringLiteral("id")).toString();
    const auto pending = pendingAttaches_.constFind(id);
    if (pending == pendingAttaches_.cend()) {
        qCDebug(lcPane).noquote() << "attach" << id << ": not asked for; dropped";
        return;
    }
    LumosNoteEditor* editor = pending->editor.data();
    const std::uint64_t batch = pending->batch;
    pendingAttaches_.erase(pending);
    const bool breakBefore = insertedBatches_.contains(batch);
    const bool lastOfBatch =
        std::ranges::none_of(pendingAttaches_, [batch](const PendingAttach& one) { return one.batch == batch; });
    if (lastOfBatch) {
        insertedBatches_.remove(batch);
    }
    const QString key = KeyOfEditor(editor);
    if (editor == nullptr || key.isEmpty()) {
        qCDebug(lcPane).noquote() << "attach" << id << ": the tab is closed; the file stays with no link";
        return;
    }
    if (!attached.value(QStringLiteral("ok")).toBool()) {
        const QString code = attached.value(QStringLiteral("code")).toString();
        qCDebug(lcPane).noquote() << "attach" << id << ": refused" << code;
        ShowLine(key, NoteBanner::Kind::AttachRefused, AttachRefusedSentence(code));
        return;
    }
    if (!CanAttach(editor)) {
        qCDebug(lcPane).noquote() << "attach" << id << ": the note takes no text now; the file stays with no link";
        return;
    }
    const QString link = attached.value(QStringLiteral("link")).toString();
    const bool image = attached.value(QStringLiteral("image")).toBool();
    const QString label = attached.value(QStringLiteral("label")).toString();
    if (!editor->InsertAttachment(link, label, image, breakBefore)) {
        qCDebug(lcPane).noquote() << "attach" << id << ": the link does not apply at the cursor; the file stays";
        return;
    }
    if (!lastOfBatch) {
        insertedBatches_.insert(batch);
    }
    qCDebug(lcPane).noquote() << "attach" << id << ": inserted into" << key;
}

QString NotesPane::AttachRefusedSentence(const QString& code) {
    if (code == ToQString(disk::kCodeTooLarge)) {
        return QStringLiteral("Not attached: the file is too large.");
    }
    if (code == ToQString(disk::kCodeNotSupported)) {
        return QStringLiteral("Not attached: this kind of file cannot be attached.");
    }
    if (code == ToQString(disk::kCodeNotFound)) {
        return QStringLiteral("Not attached: the file or its note was not found.");
    }
    return QStringLiteral("Not attached: the copy failed.");
}

QString NotesPane::OpenRefusedSentence(const QString& code) {
    if (code == ToQString(disk::kCodeNotFound)) {
        return QStringLiteral("Not opened: the file was not found.");
    }
    return QStringLiteral("Not opened: this file cannot be opened from a note.");
}

}  
