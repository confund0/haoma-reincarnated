
#include "src/ui/notes/notes_pane.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>

#include <cstdint>
#include <optional>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/notes_items.h"
#include "src/ui/notes/notes_sort_model.h"
#include "src/ui/notes/notes_tree_model.h"
#include "src/ui/notes/version_window.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcPane, "haoma.notes.pane")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QLatin1StringView kKeyArg{"key"};
constexpr QLatin1StringView kCheckArg{"check"};

NotesRowKind RowKindOf(const QModelIndex& source) {
    return static_cast<NotesRowKind>(source.data(NotesTreeModel::RowKindRole).toInt());
}

}  

void NotesPane::TakeOpened(const QJsonObject& note) {
    const QString key = note.value(kKeyArg).toString();
    pendingOpened_.append(
        {note, QPointer<NoteEditor>(pages_.value(key).editor), part_->openNotes.value(key).diskChanges});
    emit OpenedArrived(note);
}
void NotesPane::TakeSaved(const QJsonObject& saved) { emit SavedArrived(saved); }
void NotesPane::TakeRefused(const QJsonObject& refused) { emit RefusedArrived(refused); }
void NotesPane::TakeReloadRefused(const QJsonObject& refused) {
    const QString key = refused.value(kKeyArg).toString();
    pendingReloadRefused_.append({refused, QPointer<NoteEditor>(pages_.value(key).editor)});
    emit ReloadRefusedArrived(refused);
}
void NotesPane::TakeDraft(const QJsonObject& draft) { emit DraftArrived(draft); }
void NotesPane::TakeRead(const QJsonObject& read) { emit ReadArrived(read); }
void NotesPane::TakeRestored(const QJsonObject& restored) { emit RestoredArrived(restored); }
void NotesPane::TakeSearchReply(const QJsonObject& search) { emit SearchReplyArrived(search); }

void NotesPane::HandleReloadRefused(QJsonObject refused) {
    const QPointer<NoteEditor> editorAtTake =
        pendingReloadRefused_.isEmpty() ? QPointer<NoteEditor>() : pendingReloadRefused_.takeFirst().editor;
    const QString key = KeyOfEditor(editorAtTake.data());
    const auto page = pages_.constFind(key);
    if (editorAtTake.isNull() || key.isEmpty() || page == pages_.cend()) {
        qCDebug(lcPane).noquote() << "reload" << refused.value(kKeyArg).toString() << ": refused; no open tab; dropped";
        return;
    }
    NoteSave& save = saves_[key];
    if (refused.value(kCheckArg).toBool()) {
        save.checkOut = false;
        if (std::exchange(save.reloadDue, false)) {
            qCDebug(lcPane).noquote() << "check" << key << ": a reload is due; outcome dropped";
            SendReloadNote(key);
            SendDueCheck(key);
            UpdateTabTitle(key);
            emit Changed();
            return;
        }
        const QString code = refused.value(QStringLiteral("code")).toString();
        if (code == ToQString(disk::kCodeTooLarge)) {
            EndChanged(key);
            ShowLine(key, NoteBanner::Kind::Refused, ReadOnlySentence(ToQString(disk::kReasonTooLarge)));
            save.checkRefusedShown = true;
            if (NoteBanner* banner = pages_.value(key).banner; banner != nullptr) {
                banner->SetSaveAsShownVisible(false);
            }
        } else {
            qCDebug(lcPane).noquote() << "check" << key << ": refused" << code;
        }
        SendDueCheck(key);
        UpdateTabTitle(key);
        emit Changed();
        return;
    }
    save.draftHeld = false;
    qCDebug(lcPane).noquote() << "reload" << key << ": refused; editable again";
    const auto open = part_->openNotes.constFind(key);
    if (page->editor != nullptr) {
        page->editor->SetReadOnly(open != part_->openNotes.cend() && open->readOnly);
    }
    ShowLine(key, NoteBanner::Kind::Refused, QStringLiteral("This note could not be read again."));
    if (Modified(key)) {
        StartDraftTimer(key);
    } else {
        send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
    }
    SendDueCheck(key);
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::HandleOpened(QJsonObject note) {
    const PendingArrival taken = pendingOpened_.isEmpty() ? PendingArrival() : pendingOpened_.takeFirst();
    const QPointer<NoteEditor> editorAtTake = taken.editor;
    const QString key = KeyOfEditor(editorAtTake.data());
    const auto page = pages_.constFind(key);
    if (editorAtTake.isNull() || key.isEmpty() || page == pages_.cend() || !part_->openNotes.contains(key)) {
        qCDebug(lcPane).noquote() << "opened" << note.value(kKeyArg).toString() << ": no open tab; dropped";
        return;
    }
    if (note.value(kCheckArg).toBool()) {
        HandleCheck(note, key, page->editor);
        return;
    }
    NoteEditor* editor = page->editor;
    const QString text = note.value(QStringLiteral("text")).toString();
    const bool reload = note.value(QStringLiteral("reload")).toBool();
    const bool readOnly = note.value(QStringLiteral("readOnly")).toBool();
    if (reload) {
        qCDebug(lcPane).noquote() << "reloaded" << key;
        editor->ReplaceText(text);
        editor->MarkSaved();
    } else {
        qCDebug(lcPane).noquote() << "opened" << key;
        editor->SetText(text);
        StopDraftTimer(key);
        saves_.remove(key);
        if (key == part_->active) {
            editor->setFocus();
        }
    }
    NoteSave& save = saves_[key];
    save.hash = note.value(QStringLiteral("hash")).toString();
    save.diskText = editor->Text();
    save.diskHash = save.hash;
    if (!reload) {
        save.diskModified = note.value(QStringLiteral("modified")).toString();
        save.seenDiskChanges = taken.diskChanges;
    }
    save.refusedCode.clear();
    save.draftHeld = false;
    if (reload) {
        save.draftCameBack = false;
    }
    editor->SetReadOnly(readOnly);
    const QJsonValue draftValue = note.value(QStringLiteral("draft"));
    bool draftChanged = false;
    if (!reload && !readOnly && draftValue.isObject()) {
        const QJsonObject draftObj = draftValue.toObject();
        save.draftText = draftObj.value(QStringLiteral("text")).toString();
        save.lastChange = QDateTime::fromString(draftObj.value(QStringLiteral("time")).toString(), Qt::ISODate);
        save.draftHash = draftObj.value(QStringLiteral("hash")).toString();
        save.hash = save.draftHash;
        save.draftDiscarded = false;
        {
            const QSignalBlocker block(editor);
            editor->ReplaceText(save.draftText);
        }
        draftChanged = save.draftHash != save.diskHash;
        if (draftChanged) {
            save.draftCameBack = true;
            qCDebug(lcPane).noquote() << "draft" << key << ": brought back; changed on disk since";
            RaiseChanged(key, note, false);
        } else {
            save.broughtBack = true;
            save.draftHidden = false;
            save.draftCameBack = true;
            qCDebug(lcPane).noquote() << "draft" << key << ": brought back";
            save.draftSentence = DraftBroughtBackSentence(draftObj.value(QStringLiteral("time")).toString());
            ShowLine(key, NoteBanner::Kind::Draft, save.draftSentence);
            if (page->banner != nullptr) {
                page->banner->SetDiscardLabel(QStringLiteral("&Discard"));
                page->banner->SetShowChangesVisible(true);
            }
        }
    } else {
        save.broughtBack = false;
        save.liveDraft = false;
        save.draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
        if (readOnly) {
            ShowLine(key, NoteBanner::Kind::ReadOnly, ReadOnlySentence(note.value(QStringLiteral("reason")).toString()));
        } else {
            ClearLine(key, NoteBanner::Kind::Refused);
            save.checkRefusedShown = false;
        }
    }
    if (!reload) {
        const qsizetype due = showChangesDue_.indexOf(QPointer<NoteEditor>(editor));
        if (due >= 0) {
            showChangesDue_.removeAt(due);
            if (draftChanged) {
                SendRead(key, editor, false);
            } else if (save.broughtBack) {
                qCDebug(lcPane).noquote() << "show changes" << key << ": window opened";
                ShowVersionWindow(editor, NoteBanner::Kind::Draft,
                                   VersionText{save.diskText, editor->Text(), save.diskModified});
            } else {
                qCDebug(lcPane).noquote() << "show changes" << key << ": no draft; nothing to show";
            }
        }
    }
    save.wasModified = Modified(key);
    if (reload) {
        EndChanged(key);
        if (Modified(key)) {
            StartDraftTimer(key);
        } else {
            send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
        }
        SendDueCheck(key);
    } else {
        CheckDiskChanges();
    }
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::HandleCheck(const QJsonObject& note, const QString& key, NoteEditor* editor) {
    NoteSave& save = saves_[key];
    save.checkOut = false;
    if (std::exchange(save.reloadDue, false)) {
        qCDebug(lcPane).noquote() << "check" << key << ": a reload is due; outcome dropped";
        SendReloadNote(key);
    } else if (!save.saveId.isEmpty()) {
        qCDebug(lcPane).noquote() << "check" << key << ": a save is out; outcome dropped";
        save.checkDue = true;
    } else if (editor != nullptr) {
        const QString hash = note.value(QStringLiteral("hash")).toString();
        if (hash == save.hash) {
            EndChanged(key);
            if (std::exchange(save.checkRefusedShown, false)) {
                ClearLine(key, NoteBanner::Kind::Refused);
            }
        } else {
            RaiseChanged(key, note, !(save.draftCameBack && save.draftHash != save.diskHash));
        }
    }
    SendDueCheck(key);
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::HandleSaved(QJsonObject saved) {
    const QString id = saved.value(QStringLiteral("id")).toString();
    QString key;
    for (auto it = saves_.cbegin(); it != saves_.cend(); ++it) {
        if (it->saveId == id) {
            key = it.key();
            break;
        }
    }
    if (key.isEmpty()) {
        qCDebug(lcPane) << "save ok id" << id << ": no open note holds it; only the tree changes";
        return;
    }
    NoteSave& save = saves_[key];
    NoteEditor* editor = pages_.value(key).editor;
    save.saveId.clear();
    save.writeBack = false;
    save.writeBackRefused = false;
    save.hash = saved.value(QStringLiteral("hash")).toString();
    save.diskText = save.saveText;
    save.diskHash = save.hash;
    if (const QJsonValue modified = saved.value(QStringLiteral("modified")); modified.isString()) {
        save.diskModified = modified.toString();
    }
    save.draftCameBack = false;
    save.refusedCode.clear();
    if (save.changedUp) {
        EndChanged(key);
    }
    const auto revision = static_cast<std::uint64_t>(saved.value(QStringLiteral("revision")).toInteger());
    if (editor != nullptr) {
        if (editor->Revision() == revision) {
            editor->MarkSaved();
            qCDebug(lcPane).noquote() << "save" << key << "ok: clean";
        } else {
            qCDebug(lcPane).noquote() << "save" << key << "ok: typed past it; still modified";
            StartDraftTimer(key);
        }
        NoteModifiedMayHaveChanged(key);
    }
    ClearLine(key, NoteBanner::Kind::Refused);
    save.checkRefusedShown = false;
    if (std::exchange(save.saveAgain, false) && Modified(key)) {
        SendSave(key);
    }
    SendDueCheck(key);
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::HandleRefused(QJsonObject refused) {
    const QString id = refused.value(QStringLiteral("id")).toString();
    QString key;
    for (auto it = saves_.cbegin(); it != saves_.cend(); ++it) {
        if (it->saveId == id) {
            key = it.key();
            break;
        }
    }
    if (key.isEmpty()) {
        qCDebug(lcPane) << "save refused id" << id << ": no open note holds it";
        return;
    }
    NoteSave& save = saves_[key];
    const QString code = refused.value(QStringLiteral("code")).toString();
    const bool movedNotFound =
        code == ToQString(disk::kCodeNotFound) && key != save.saveKeyAtSend && !save.saveKeyAtSend.isEmpty();
    save.saveId.clear();
    save.saveAgain = false;
    if (std::exchange(save.writeBack, false)) {
        qCDebug(lcPane).noquote() << "write back" << key << ": refused" << code;
        save.refusedCode = code;
        save.writeBackRefused = true;
        ShowLine(key, NoteBanner::Kind::Refused, WriteBackRefusedSentence(code));
        SyncGoneLines();
        UpdateTabTitle(key);
        emit Changed();
        return;
    }
    if (movedNotFound) {
        qCDebug(lcPane).noquote() << "save" << save.saveKeyAtSend << ": moved to" << key << "; sent again";
        SendSave(key, save.saveHash);
        return;
    }
    if (code == ToQString(disk::kCodeChanged)) {
        qCDebug(lcPane).noquote() << "save" << key << ": refused changed; checking";
        OnDiskChange(key);
        UpdateTabTitle(key);
        emit Changed();
        return;
    }
    save.refusedCode = code;
    ShowLine(key, NoteBanner::Kind::Refused, SaveRefusedSentence(code));
    save.checkRefusedShown = false;
    SendDueCheck(key);
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::HandleDraft(QJsonObject draft) {
    const QString id = draft.value(QStringLiteral("id")).toString();
    QString key;
    for (auto it = saves_.cbegin(); it != saves_.cend(); ++it) {
        if (it->draftId == id) {
            key = it.key();
            break;
        }
    }
    if (key.isEmpty()) {
        qCDebug(lcPane) << "draft id" << id << ": no open note holds it";
        return;
    }
    NoteSave& save = saves_[key];
    save.draftId.clear();
    const bool ok = draft.value(QStringLiteral("ok")).toBool();
    if (ok) {
        qCDebug(lcPane).noquote() << "draft" << key << ": ok";
        if (std::exchange(save.draftRefusedShown, false)) {
            ClearLine(key, NoteBanner::Kind::DraftRefused);
            UpdateTabTitle(key);
            emit Changed();
        }
        return;
    }
    const QString code = draft.value(QStringLiteral("code")).toString();
    if (code == ToQString(disk::kCodeNotFound) && !IsGoneNote(key)) {
        qCDebug(lcPane).noquote() << "draft" << key << ": refused not_found; the timer runs again";
        StartDraftTimer(key);
        return;
    }
    if (code == ToQString(disk::kCodeNotFound)) {
        qCDebug(lcPane).noquote() << "draft" << key << ": refused not_found; the note is gone";
        return;
    }
    qCDebug(lcPane).noquote() << "draft" << key << ": refused" << code;
    ShowLine(key, NoteBanner::Kind::DraftRefused, DraftRefusedSentence(code));
    save.draftRefusedShown = true;
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::HandleRestoreReply(QJsonObject restored) {
    const QString key = restored.value(kKeyArg).toString();
    const auto save = saves_.find(key);
    if (save == saves_.end() || !save->restorePending) {
        qCDebug(lcPane).noquote() << "restore" << key << ": not waited for here";
        return;
    }
    save->restorePending = false;
    if (restored.value(QStringLiteral("ok")).toBool()) {
        qCWarning(lcPane).noquote() << "restore" << key << ": ok, but its moved reply was never followed; the save is lost";
        return;
    }
    const QString code = restored.value(QStringLiteral("code")).toString();
    qCDebug(lcPane).noquote() << "restore" << key << ": refused" << code;
    save->refusedCode = code;
    save->restoreRefused = true;
    ShowLine(key, NoteBanner::Kind::Refused, RestoreRefusedSentence(code));
    SyncTrashedLines();
    UpdateTabTitle(key);
    emit Changed();
}

bool NotesPane::SendSave(const QString& key, const std::optional<QString>& hash) {
    NoteEditor* editor = pages_.value(key).editor;
    if (editor == nullptr) {
        return true;
    }
    NoteSave& save = saves_[key];
    if (!save.saveId.isEmpty()) {
        save.saveAgain = true;
        return true;
    }
    if (IsGoneNote(key)) {
        return SendWriteBack(key);
    }
    if (IsTrashedOpenNote(key)) {
        save.restoreSaveHash = hash.value_or(save.hash);
        return SendRestore(key);
    }
    if (std::exchange(save.broughtBack, false)) {
        save.liveDraft = false;
        save.draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
    }
    const QString useHash = hash.value_or(save.hash);
    save.saveHash = useHash;
    const std::uint64_t revision = editor->Revision();
    save.saveText = editor->Text();
    const QJsonObject args{{kKeyArg, key},
                           {QStringLiteral("hash"), useHash},
                           {QStringLiteral("revision"), static_cast<qint64>(revision)},
                           {QStringLiteral("text"), save.saveText}};
    send_(person_actions::kSaveNote, {{kKeyArg, key}});
    const QString id = request_ ? request_(disk::kSaveNote, args) : QString();
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "save" << key << ": not sent; refused at once";
        save.refusedCode = ToQString(disk::kCodeIo);
        ShowLine(key, NoteBanner::Kind::Refused, SaveRefusedSentence(save.refusedCode));
        UpdateTabTitle(key);
        emit Changed();
        return false;
    }
    save.saveId = id;
    save.saveRevision = revision;
    save.saveKeyAtSend = key;
    save.saveAgain = false;
    return true;
}

QString NotesPane::KeyOfEditor(const NoteEditor* editor) const {
    for (auto it = pages_.cbegin(); it != pages_.cend(); ++it) {
        if (it->editor == editor) {
            return it.key();
        }
    }
    return {};
}

void NotesPane::SendCloseNote(const QString& key) {
    const bool fresh = part_->fresh.contains(key);
    qCDebug(lcPane).noquote() << "tab closed:" << key;
    if (fresh && !Modified(key)) {
        send_(person_actions::kCloseNote, {{kKeyArg, key}, {QStringLiteral("unchanged"), true}});
    } else {
        send_(person_actions::kCloseNote, {{kKeyArg, key}});
    }
}

QList<QString> NotesPane::ModifiedUnder(const QString& key) const {
    QList<QString> found;
    for (auto it = part_->openNotes.cbegin(); it != part_->openNotes.cend(); ++it) {
        if (!Modified(it.key())) {
            continue;
        }
        QString cur = it.key();
        bool under = false;
        while (!cur.isEmpty()) {
            if (cur == key) {
                under = true;
                break;
            }
            const auto item = part_->items.constFind(cur);
            cur = item != part_->items.cend() ? item->parent : QString();
        }
        if (under) {
            found.append(it.key());
        }
    }
    return found;
}

void NotesPane::WriteBackGoneNote(const QString& key) {
    const NoteSave& save = saves_[key];
    if (save.saveId.isEmpty()) {
        SendWriteBack(key);
    } else if (save.writeBack) {
        QueueWriteBackDraft(key);
    } else {
        QueueWriteBack(key);
    }
}

void NotesPane::WriteBackGoneUnder(const QString& key) {
    for (const QString& openKey : ModifiedUnder(key)) {
        if (!IsGoneNote(openKey)) {
            continue;
        }
        qCDebug(lcPane).noquote() << "remove from list" << key << ": gone with edits at" << openKey
                                  << "; written back";
        WriteBackGoneNote(openKey);
    }
}

QList<QString> NotesPane::AllModified() const {
    QList<QString> found;
    for (auto it = part_->openNotes.cbegin(); it != part_->openNotes.cend(); ++it) {
        if (Modified(it.key())) {
            found.append(it.key());
        }
    }
    return found;
}

bool NotesPane::IsGoneNote(const QString& key) const {
    const auto item = part_->items.constFind(key);
    return item != part_->items.cend() && item->state == NoteState::Gone;
}

bool NotesPane::IsTrashedOpenNote(const QString& key) const {
    return InTrashItem(*part_, key, roots_.trash);
}

QJsonArray NotesPane::FolderChainOf(const QString& key) const {
    QJsonArray chain;
    const auto note = part_->items.constFind(key);
    QString parent = note != part_->items.cend() ? note->parent : QString();
    while (!parent.isEmpty()) {
        const auto folder = part_->items.constFind(parent);
        if (folder == part_->items.cend() || folder->parent.isEmpty()) {
            break;
        }
        chain.prepend(QJsonObject{{kKeyArg, folder->key},
                                  {QStringLiteral("id"), folder->id},
                                  {QStringLiteral("name"), folder->name},
                                  {QStringLiteral("sortby"), folder->sortBy},
                                  {QStringLiteral("order"), folder->order}});
        parent = folder->parent;
    }
    return chain;
}

bool NotesPane::SendWriteBack(const QString& key) {
    NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || open == part_->openNotes.cend() || open->loading || editor->IsReadOnly() ||
        !IsGoneNote(key)) {
        qCDebug(lcPane).noquote() << "write back" << key << ": not open, loaded, writable and gone; not sent";
        return false;
    }
    NoteSave& save = saves_[key];
    if (!save.saveId.isEmpty()) {
        save.saveAgain = true;
        return true;
    }
    const std::uint64_t revision = editor->Revision();
    save.saveText = editor->Text();
    const QJsonObject args{{kKeyArg, key},
                           {QStringLiteral("revision"), static_cast<qint64>(revision)},
                           {QStringLiteral("text"), save.saveText},
                           {QStringLiteral("folders"), FolderChainOf(key)}};
    send_(person_actions::kWriteBack, {{kKeyArg, key}});
    const QString id = request_ ? request_(disk::kWriteBack, args) : QString();
    save.writeBackRefused = false;
    ClearLine(key, NoteBanner::Kind::Refused);
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "write back" << key << ": not sent; refused at once";
        save.refusedCode = ToQString(disk::kCodeIo);
        save.writeBackRefused = true;
        ShowLine(key, NoteBanner::Kind::Refused, WriteBackRefusedSentence(save.refusedCode));
        SyncGoneLines();
        UpdateTabTitle(key);
        emit Changed();
        return false;
    }
    qCDebug(lcPane).noquote() << "write back" << key << ": sent";
    save.saveId = id;
    save.writeBack = true;
    save.saveRevision = revision;
    save.saveKeyAtSend = key;
    save.saveAgain = false;
    SyncGoneLines();
    return true;
}

bool NotesPane::SendRestore(const QString& key) {
    NoteSave& save = saves_[key];
    if (save.restorePending) {
        return true;
    }
    qCDebug(lcPane).noquote() << "restore" << key << ": sent";
    save.restorePending = true;
    save.restoreRefused = false;
    ClearLine(key, NoteBanner::Kind::Refused);
    send_(person_actions::kRestore, {{kKeyArg, key}});
    SyncTrashedLines();
    return true;
}

void NotesPane::QueueWriteBackDraft(const QString& key) {
    NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || open == part_->openNotes.cend() || open->loading || editor->IsReadOnly()) {
        return;
    }
    const QJsonObject args{{kKeyArg, key},
                           {QStringLiteral("hash"), QString()},
                           {QStringLiteral("revision"), static_cast<qint64>(editor->Revision())},
                           {QStringLiteral("text"), editor->Text()}};
    const QString id = request_ ? request_(disk::kWriteDraft, args) : QString();
    qCDebug(lcPane).noquote() << "write back" << key << ": one is already out; a draft of the newer edits is"
                              << (id.isEmpty() ? "not sent" : "queued behind it");
}

void NotesPane::QueueWriteBack(const QString& key) {
    NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || open == part_->openNotes.cend() || open->loading || editor->IsReadOnly()) {
        return;
    }
    const QJsonObject args{{kKeyArg, key},
                           {QStringLiteral("revision"), static_cast<qint64>(editor->Revision())},
                           {QStringLiteral("text"), editor->Text()},
                           {QStringLiteral("folders"), FolderChainOf(key)}};
    const QString id = request_ ? request_(disk::kWriteBack, args) : QString();
    qCDebug(lcPane).noquote() << "write back" << key << ": a save is already out on a note now gone; one is"
                              << (id.isEmpty() ? "not sent" : "queued behind it");
}

void NotesPane::SyncGoneLines() {
    for (auto it = pages_.cbegin(); it != pages_.cend(); ++it) {
        const QString& key = it.key();
        if (!IsGoneNote(key)) {
            if (const auto save = saves_.find(key); save != saves_.end()) {
                save->writeBackRefused = false;
            }
            ClearLine(key, NoteBanner::Kind::Gone);
        } else if (saves_.value(key).writeBackRefused) {
            ClearLine(key, NoteBanner::Kind::Gone);
        } else {
            ShowLine(key, NoteBanner::Kind::Gone, QStringLiteral("Deleted externally."));
        }
    }
}

void NotesPane::SyncTrashedLines() {
    const QStringList keys = pages_.keys();
    for (const QString& key : keys) {
        if (!pages_.contains(key)) {
            continue;
        }
        if (!IsTrashedOpenNote(key)) {
            if (const auto save = saves_.find(key); save != saves_.end() && std::exchange(save->restoreRefused, false)) {
                ClearLine(key, NoteBanner::Kind::Refused);
            }
            ClearLine(key, NoteBanner::Kind::Trashed);
            continue;
        }
        if (!Modified(key)) {
            qCDebug(lcPane).noquote() << "open note" << key << "is in the trash now; not modified; closed";
            send_(person_actions::kCloseNote, {{kKeyArg, key}});
            continue;
        }
        if (saves_.value(key).restoreRefused) {
            ClearLine(key, NoteBanner::Kind::Trashed);
            continue;
        }
        ShowLine(key, NoteBanner::Kind::Trashed, QStringLiteral("This note was moved to the trash."));
    }
}

QString NotesPane::WriteBackRefusedSentence(const QString& code) {
    if (code == ToQString(disk::kCodeTaken)) {
        return QStringLiteral("This note could not be written back: its place is taken.");
    }
    if (code == ToQString(disk::kCodeTooLarge)) {
        return QStringLiteral("This note is too big to write back.");
    }
    return QStringLiteral("This note could not be written back.");
}

QString NotesPane::RestoreRefusedSentence(const QString& code) {
    if (code == ToQString(disk::kCodeNotFound)) {
        return QStringLiteral("This note could not be found; it was not restored.");
    }
    return QStringLiteral("This note could not be restored.");
}

void NotesPane::SendDraft(const QString& key) {
    NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || open == part_->openNotes.cend() || open->loading || editor->IsReadOnly() ||
        !Modified(key)) {
        return;
    }
    if (IsGoneNote(key)) {
        qCDebug(lcPane).noquote() << "draft" << key << ": gone; no draft";
        return;
    }
    NoteSave& save = saves_[key];
    if (save.draftHeld) {
        qCDebug(lcPane).noquote() << "draft" << key << ": held; not sent";
        return;
    }
    const QJsonObject args{{kKeyArg, key},
                           {QStringLiteral("hash"), save.hash},
                           {QStringLiteral("revision"), static_cast<qint64>(editor->Revision())},
                           {QStringLiteral("text"), editor->Text()}};
    const QString id = request_ ? request_(disk::kWriteDraft, args) : QString();
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "draft" << key << ": not sent";
        return;
    }
    save.draftId = id;
    qCDebug(lcPane).noquote() << "draft" << key << ": sent";
}

void NotesPane::SendRead(const QString& key, NoteEditor* editor, bool resent) {
    const QString id = request_ ? request_(disk::kReadNote, {{kKeyArg, key}}) : QString();
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "read" << key << ": not sent";
        return;
    }
    pendingReads_.insert(id, {QPointer<NoteEditor>(editor), key, resent, saves_.value(key).changedRaise});
    qCDebug(lcPane).noquote() << "read" << key << ": sent";
}

void NotesPane::HandleRead(QJsonObject read) {
    const QString id = read.value(QStringLiteral("id")).toString();
    if (const auto copied = pendingCopyReads_.find(id); copied != pendingCopyReads_.end()) {
        const QString key = copied.value();
        pendingCopyReads_.erase(copied);
        if (!read.value(QStringLiteral("ok")).toBool()) {
            qCDebug(lcPane).noquote() << "copy" << key << ": refused" << read.value(QStringLiteral("code")).toString();
            return;
        }
        QGuiApplication::clipboard()->setText(read.value(QStringLiteral("text")).toString(), QClipboard::Clipboard);
        qCDebug(lcPane).noquote() << "copy" << key << ": copied";
        return;
    }
    const auto found = pendingReads_.find(id);
    if (found == pendingReads_.end()) {
        qCDebug(lcPane) << "read id" << id << ": not asked for, or already answered";
        return;
    }
    const PendingRead pending = found.value();
    pendingReads_.erase(found);
    NoteEditor* editor = pending.editor.data();
    const QString key = KeyOfEditor(editor);
    if (editor == nullptr || key.isEmpty()) {
        qCDebug(lcPane).noquote() << "read" << pending.keyAtSend << ": the tab is gone; dropped";
        return;
    }
    if (const auto state = saves_.constFind(key);
        state == saves_.cend() || !state->changedUp || state->changedRaise != pending.raise) {
        qCDebug(lcPane).noquote() << "read" << key << ": the changed line is gone or newer; dropped";
        return;
    }
    const bool ok = read.value(QStringLiteral("ok")).toBool();
    if (!ok) {
        const QString code = read.value(QStringLiteral("code")).toString();
        if (code == ToQString(disk::kCodeNotFound) && key != pending.keyAtSend && !pending.resent) {
            qCDebug(lcPane).noquote() << "read" << pending.keyAtSend << ": moved to" << key << "; sent again";
            SendRead(key, editor, true);
            return;
        }
        qCDebug(lcPane).noquote() << "read" << key << ": refused" << code;
        return;
    }
    NoteSave& save = saves_[key];
    const QString hash = read.value(QStringLiteral("hash")).toString();
    const QString modified = read.value(QStringLiteral("modified")).toString();
    const QString text = read.value(QStringLiteral("text")).toString();
    if (hash != save.seenHash) {
        save.seenText = text;
        save.seenHash = hash;
        save.seenModified = modified;
        ShowLine(key, NoteBanner::Kind::Changed, ChangedSentence(modified));
        UpdateTabTitle(key);
        emit Changed();
    }
    DisableStaleUse(key);
    ShowChangedWindow(editor, ChangedText{save.originalText, save.originalModified, save.originalKnown, text, modified,
                                          hash, editor->Text(), save.lastChange.toString(Qt::ISODate),
                                          !save.seenReadOnly && !editor->IsReadOnly()});
}

void NotesPane::SendCopyRead(const QString& key) {
    const QString id = request_ ? request_(disk::kReadNote, {{kKeyArg, key}}) : QString();
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "copy" << key << ": not sent";
        return;
    }
    pendingCopyReads_.insert(id, key);
    qCDebug(lcPane).noquote() << "copy" << key << ": sent";
}

void NotesPane::SendSearch(const QString& query) {
    searchQuery_ = query;
    const QString id = request_ ? request_(disk::kSearchNotes, {{QStringLiteral("query"), query}}) : QString();
    pendingSearchId_ = id;
    if (id.isEmpty()) {
        qCDebug(lcPane).noquote() << "search: not sent";
        return;
    }
    qCDebug(lcPane).noquote() << "search: sent";
}

void NotesPane::ClearSearch() {
    searchQuery_.clear();
    pendingSearchId_.clear();
    proxy_->ClearSearch();
    emit Changed();
}

void NotesPane::ShowNoMatches() {
    searchQuery_.clear();
    pendingSearchId_.clear();
    proxy_->SetSearchKeys({});
    emit Changed();
}

void NotesPane::HandleSearchReply(QJsonObject search) {
    const QString id = search.value(QStringLiteral("id")).toString();
    if (id.isEmpty() || id != pendingSearchId_) {
        qCDebug(lcPane).noquote() << "search id" << id << ": superseded or not asked for; dropped";
        return;
    }
    if (!search.value(QStringLiteral("ok")).toBool()) {
        qCDebug(lcPane).noquote() << "search: refused" << search.value(QStringLiteral("code")).toString();
        proxy_->SetSearchKeys({});
        emit Changed();
        return;
    }
    QSet<QString> keys;
    for (const QJsonValue& key : search.value(QStringLiteral("keys")).toArray()) {
        keys.insert(key.toString());
    }
    proxy_->SetSearchKeys(keys);
    emit Changed();
}

void NotesPane::SendDrafts(const QList<QString>& keys) {
    for (const QString& key : keys) {
        SendDraft(key);
    }
}

void NotesPane::SendAllDrafts() {
    const QList<QString> keys = AllModified();
    QList<QString> gone;
    for (const QString& key : keys) {
        if (IsGoneNote(key)) {
            gone.append(key);
        } else if (saves_.value(key).draftHeld) {
            qCDebug(lcPane).noquote() << "edits waiting on a reload are lost at exit:" << key;
        }
    }
    for (const QString& key : std::as_const(gone)) {
        WriteBackGoneNote(key);
    }
    SendDrafts(keys);
}

void NotesPane::MaybeStartDraftTimer(const QString& key) { MaybeStartDraftTimer(key, Modified(key)); }

void NotesPane::MaybeStartDraftTimer(const QString& key, bool modified) {
    if (!modified) {
        return;
    }
    StartDraftTimer(key);
}

void NotesPane::StartDraftTimer(const QString& key) {
    NoteSave& save = saves_[key];
    if (save.draftTimer != nullptr && save.draftTimer->isActive()) {
        return;
    }
    if (save.draftTimer == nullptr) {
        auto* timer = new QTimer(this);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, [this, timer] { OnDraftTimerFired(timer); });
        save.draftTimer = timer;
    }
    save.draftTimer->setInterval(draftInterval_);
    save.draftTimer->start();
    ++draftTimerStarts_;
}

int NotesPane::DraftTimerIdForTest(const QString& key) const {
    const QTimer* timer = saves_.value(key).draftTimer;
    return timer != nullptr && timer->isActive() ? timer->timerId() : -1;
}

bool NotesPane::FireDraftTimerForTest(const QString& key) {
    QTimer* timer = saves_.value(key).draftTimer;
    if (timer == nullptr || !timer->isActive()) {
        return false;
    }
    timer->stop();
    OnDraftTimerFired(timer);
    return true;
}

void NotesPane::StopDraftTimer(const QString& key) {
    const auto save = saves_.find(key);
    if (save == saves_.end() || save->draftTimer == nullptr) {
        return;
    }
    save->draftTimer->stop();
    save->draftTimer->deleteLater();
    save->draftTimer = nullptr;
}

QString NotesPane::KeyOfDraftTimer(const QTimer* timer) const {
    for (auto it = saves_.cbegin(); it != saves_.cend(); ++it) {
        if (it->draftTimer == timer) {
            return it.key();
        }
    }
    return {};
}

void NotesPane::OnDraftTimerFired(QTimer* timer) {
    const QString key = KeyOfDraftTimer(timer);
    if (key.isEmpty()) {
        qCDebug(lcPane) << "draft timer: fired for a note no longer open";
        return;
    }
    qCDebug(lcPane).noquote() << "draft timer" << key << ": fired";
    SendDraft(key);
}

void NotesPane::SendReloadNote(const QString& key) {
    NoteSave& save = saves_[key];
    save.draftHeld = true;
    if (std::exchange(save.broughtBack, false)) {
        save.liveDraft = false;
        save.draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
    }
    if (save.checkOut) {
        save.reloadDue = true;
        return;
    }
    send_(person_actions::kReloadNote, {{kKeyArg, key}});
}

void NotesPane::SendCheck(const QString& key) {
    if (IsTrashedOpenNote(key)) {
        return;
    }
    saves_[key].checkOut = true;
    send_(person_actions::kReloadNote, {{kKeyArg, key}, {kCheckArg, true}});
}

void NotesPane::SendDueCheck(const QString& key) {
    NoteSave& save = saves_[key];
    if (!std::exchange(save.checkDue, false)) {
        return;
    }
    if (!save.saveId.isEmpty() || save.draftHeld || save.checkOut) {
        save.checkDue = true;
        return;
    }
    SendCheck(key);
}

void NotesPane::OnDiskChange(const QString& key) {
    if (IsTrashedOpenNote(key)) {
        return;
    }
    NoteSave& save = saves_[key];
    if (!save.saveId.isEmpty() || save.draftHeld || save.checkOut) {
        save.checkDue = true;
        return;
    }
    save.checkDue = false;
    SendCheck(key);
}

void NotesPane::CheckDiskChanges() {
    const NotesPart& part = *part_;
    QStringList risen;
    for (auto it = saves_.cbegin(); it != saves_.cend(); ++it) {
        const auto open = part.openNotes.constFind(it.key());
        if (open != part.openNotes.cend() && open->diskChanges != it->seenDiskChanges) {
            risen.append(it.key());
        }
    }
    for (const QString& key : std::as_const(risen)) {
        saves_[key].seenDiskChanges = part.openNotes.value(key).diskChanges;
        OnDiskChange(key);
    }
}

void NotesPane::NoteModifiedMayHaveChanged(const QString& key) { NoteModifiedMayHaveChanged(key, Modified(key)); }

void NotesPane::NoteModifiedMayHaveChanged(const QString& key, bool modified) {
    const auto save = saves_.find(key);
    if (save == saves_.end()) {
        return;
    }
    if (modified == save->wasModified) {
        return;
    }
    save->wasModified = modified;
    if (modified) {
        save->hash = save->draftCameBack ? save->draftHash : save->diskHash;
        return;
    }
    if (save->draftHeld) {
        return;
    }
    qCDebug(lcPane).noquote() << "note" << key << ": no longer modified; its draft goes";
    StopDraftTimer(key);
    if (std::exchange(save->draftRefusedShown, false)) {
        ClearLine(key, NoteBanner::Kind::DraftRefused);
    }
    if (save->liveDraft && !save->draftDiscarded) {
        save->broughtBack = false;
        save->liveDraft = false;
        save->draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
    }
    save->hash = save->diskHash;
    send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
    if (IsTrashedOpenNote(key)) {
        SyncTrashedLines();
    }
}

void NotesPane::OnTabActivated(const QString& key) {
    const auto open = part_->openNotes.constFind(key);
    NoteEditor* editor = pages_.value(key).editor;
    if (open == part_->openNotes.cend() || open->loading || editor == nullptr) {
        return;
    }
    const auto save = saves_.find(key);
    if (save == saves_.end()) {
        return;
    }
    if (save->changedUp) {
        if (std::exchange(save->changedHidden, false)) {
            qCDebug(lcPane).noquote() << "tab activated" << key << ": changed banner shown again";
            ShowLine(key, NoteBanner::Kind::Changed, ChangedSentence(save->seenModified));
        }
        return;
    }
    if (editor->IsReadOnly()) {
        return;
    }
    if (!save->saveId.isEmpty() || save->draftHeld) {
        qCDebug(lcPane).noquote() << "tab activated" << key << ": a save or reload is out; no banner";
        return;
    }
    if (save->broughtBack) {
        save->draftHidden = false;
        if (save->liveDraft && !save->draftDiscarded) {
            save->draftSentence = DraftBroughtBackSentence(save->lastChange.toString(Qt::ISODate));
        }
        qCDebug(lcPane).noquote() << "tab activated" << key << ": draft banner shown";
        ShowLine(key, NoteBanner::Kind::Draft, save->draftSentence);
        return;
    }
    if (!Modified(key)) {
        return;
    }
    if (!LineOf(key).isEmpty()) {
        return;
    }
    qCDebug(lcPane).noquote() << "tab activated" << key << ": live draft banner started";
    save->broughtBack = true;
    save->liveDraft = true;
    save->draftText = editor->Text();
    save->draftHash = save->hash;
    save->draftDiscarded = false;
    save->draftHidden = false;
    save->draftSentence = DraftBroughtBackSentence(save->lastChange.toString(Qt::ISODate));
    ShowLine(key, NoteBanner::Kind::Draft, save->draftSentence);
    NoteBanner* banner = pages_.value(key).banner;
    if (banner != nullptr) {
        banner->SetDiscardLabel(QStringLiteral("&Discard"));
        banner->SetShowChangesVisible(true);
    }
}

void NotesPane::CloseFreshUnchangedNotes() {
    const QList<QString> keys = part_->openNotes.keys();
    for (const QString& key : keys) {
        if (part_->fresh.contains(key) && !Modified(key)) {
            SendCloseNote(key);
        }
    }
}

void NotesPane::TrashItem(const Snapshot& item) {
    SendDrafts(ModifiedUnder(item.key));
    Act(item, person_actions::kTrash, {{kKeyArg, item.key}});
}

void NotesPane::CloseTabByKey(const QString& key) {
    if (!Modified(key)) {
        if (!part_->fresh.contains(key) && !IsGoneNote(key)) {
            PushClosedTab(key);
        }
        SendCloseNote(key);
        return;
    }
    PushClosedTab(key);
    if (IsGoneNote(key)) {
        qCDebug(lcPane).noquote() << "tab close" << key << ": gone with edits; written back";
        WriteBackGoneNote(key);
        SendCloseNote(key);
        return;
    }
    SendDraft(key);
    SendCloseNote(key);
}

void NotesPane::ShowLine(const QString& key, NoteBanner::Kind kind, QStringView text) {
    NoteBanner* banner = pages_.value(key).banner;
    if (banner == nullptr) {
        return;
    }
    banner->Show(kind, text.toString());
}

void NotesPane::ClearLine(const QString& key, NoteBanner::Kind kind) {
    NoteBanner* banner = pages_.value(key).banner;
    if (banner == nullptr) {
        return;
    }
    banner->Clear(kind);
}

void NotesPane::UpdateTabTitle(const QString& key) { UpdateTabTitle(key, Modified(key)); }

void NotesPane::UpdateTabTitle(const QString& key, bool modified) {
    const NotePage page = pages_.value(key);
    if (page.container == nullptr) {
        return;
    }
    const int index = tabs_->indexOf(page.container);
    if (index < 0) {
        return;
    }
    tabs_->setTabText(index, LabelOf(key) + (modified ? QStringLiteral(" *") : QString()));
    model_->SetNoteModified(key, modified);
}

QString NotesPane::SaveRefusedSentence(const QString& code) {
    if (code == ToQString(disk::kCodeNotFound)) {
        return QStringLiteral("This note could not be found; it was not saved.");
    }
    if (code == ToQString(disk::kCodeReadOnly)) {
        return QStringLiteral("This note is read-only; it was not saved.");
    }
    if (code == ToQString(disk::kCodeTooLarge)) {
        return QStringLiteral("This note is too big to save here.");
    }
    return QStringLiteral("This note could not be saved.");
}

QString NotesPane::ReadOnlySentence(const QString& reason) {
    if (reason == ToQString(disk::kReasonTooLarge)) {
        return QStringLiteral("This note is too big to edit here.");
    }
    if (reason == ToQString(disk::kReasonNoDirectory)) {
        return QStringLiteral("Edits to this note cannot be kept here, so it opens read-only.");
    }
    return QStringLiteral("This note's text cannot be read safely here.");
}

QString NotesPane::DraftRefusedSentence(const QString& code) {
    if (code == ToQString(disk::kCodeReadOnly)) {
        return QStringLiteral("This note is read-only; its edits were not kept.");
    }
    if (code == ToQString(disk::kCodeTooLarge)) {
        return QStringLiteral("This note is too big to keep edits for here.");
    }
    return QStringLiteral("This note's edits could not be kept.");
}

QString NotesPane::DraftBroughtBackSentence(const QString& time) {
    const QDateTime when = QDateTime::fromString(time, Qt::ISODate);
    if (!when.isValid()) {
        return QStringLiteral("Unsaved edits were brought back.");
    }
    return QStringLiteral("Unsaved edits from %1 were brought back.")
        .arg(when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
}

QString NotesPane::ChangedSentence(const QString& timeWord) {
    const QDateTime when = QDateTime::fromString(timeWord, Qt::ISODate);
    if (!when.isValid()) {
        return QStringLiteral("Modified externally.");
    }
    return QStringLiteral("Modified externally at %1.")
        .arg(when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
}

void NotesPane::RaiseChanged(const QString& key, const QJsonObject& reply, bool originalKnown) {
    NoteSave& save = saves_[key];
    if (!save.changedUp) {
        save.changedUp = true;
        ++save.changedRaise;
        save.originalText = save.diskText;
        save.originalModified = save.diskModified;
        save.originalKnown = originalKnown;
    }
    save.seenText = reply.value(QStringLiteral("text")).toString();
    save.seenHash = reply.value(QStringLiteral("hash")).toString();
    save.seenModified = reply.value(QStringLiteral("modified")).toString();
    save.seenReadOnly = reply.value(QStringLiteral("readOnly")).toBool();
    save.seenReason = reply.value(QStringLiteral("reason")).toString();
    save.changedHidden = false;
    ShowLine(key, NoteBanner::Kind::Changed, ChangedSentence(save.seenModified));
    const NoteEditor* editor = pages_.value(key).editor;
    if (NoteBanner* banner = pages_.value(key).banner; banner != nullptr) {
        banner->SetSaveAsShownVisible(!save.seenReadOnly && (editor == nullptr || !editor->IsReadOnly()));
    }
    DisableStaleUse(key);
}

void NotesPane::DisableStaleUse(const QString& key) {
    const NoteEditor* editor = pages_.value(key).editor;
    const QString seenHash = saves_.value(key).seenHash;
    for (const VersionWindowEntry& entry : versionWindows_) {
        if (entry.editor == editor && entry.kind == NoteBanner::Kind::Changed && !entry.window.isNull() &&
            entry.window->Changed().externalHash != seenHash) {
            entry.window->DisableUse();
        }
    }
}

void NotesPane::EndChanged(const QString& key) {
    NoteSave& save = saves_[key];
    const bool wasUp = std::exchange(save.changedUp, false);
    save.seenHash.clear();
    save.seenModified.clear();
    save.seenText.clear();
    save.seenReadOnly = false;
    save.seenReason.clear();
    save.originalText.clear();
    save.originalModified.clear();
    save.originalKnown = false;
    save.changedHidden = false;
    ClearLine(key, NoteBanner::Kind::Changed);
    if (NoteBanner* banner = pages_.value(key).banner; banner != nullptr && wasUp) {
        banner->SetSaveAsShownVisible(true);
    }
    DisableStaleUse(key);
}

void NotesPane::UseChanged(NoteEditor* editor, const UseChoice& choice) {
    const QString key = KeyOfEditor(editor);
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || key.isEmpty() || open == part_->openNotes.cend() || open->loading) {
        qCDebug(lcPane).noquote() << "use this" << key << ": the tab is gone or loading; dropped";
        return;
    }
    const auto save = saves_.find(key);
    if (save == saves_.end() || !save->changedUp) {
        qCDebug(lcPane).noquote() << "use this" << key << ": no changed state; dropped";
        return;
    }
    if (choice.externalHash != save->seenHash) {
        qCDebug(lcPane).noquote() << "use this" << key << ": the window is older than the last change; dropped";
        return;
    }
    if (!save->saveId.isEmpty()) {
        qCDebug(lcPane).noquote() << "use this" << key << ": a save is out; dropped";
        return;
    }
    if (!choice.external) {
        if (!CanSaveChanged(key) || (choice.original && !save->originalKnown)) {
            qCDebug(lcPane).noquote() << "use this" << key << ": cannot save now, or the Original is not known";
            return;
        }
        qCDebug(lcPane).noquote() << "use this" << key << ": a text of the tab's; saved";
        if (editor->Text() != choice.text) {
            editor->ReplaceText(choice.text);
        }
        SaveChangedAsShown(key);
    } else {
        qCDebug(lcPane).noquote() << "use this" << key << ": the text on disk; nothing written";
        save->hash = save->seenHash;
        save->diskHash = save->seenHash;
        save->diskText = save->seenText;
        save->diskModified = save->seenModified;
        save->wasModified = false;
        save->broughtBack = false;
        save->liveDraft = false;
        save->draftCameBack = false;
        save->draftDiscarded = false;
        save->draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
        editor->SetReadOnly(save->seenReadOnly);
        if (save->seenReadOnly) {
            ShowLine(key, NoteBanner::Kind::ReadOnly, ReadOnlySentence(save->seenReason));
        } else {
            ClearLine(key, NoteBanner::Kind::ReadOnly);
        }
        if (editor->Text() != save->seenText) {
            editor->ReplaceText(save->seenText);
        }
        save->diskText = editor->Text();
        save->wasModified = Modified(key);
        EndChanged(key);
        StopDraftTimer(key);
        send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
    }
    CloseVersionWindows(editor, NoteBanner::Kind::Changed);
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::DiscardDraftBanner(const QString& key) {
    const auto save = saves_.find(key);
    NoteEditor* editor = pages_.value(key).editor;
    if (editor == nullptr || save == saves_.end() || !save->broughtBack) {
        return;
    }
    NoteBanner* banner = pages_.value(key).banner;
    if (save->draftDiscarded) {
        qCDebug(lcPane).noquote() << "draft" << key << ": re-applied";
        editor->ReplaceText(save->draftText);
        save->hash = save->draftHash;
        save->draftDiscarded = false;
        if (banner != nullptr) {
            banner->SetDiscardLabel(QStringLiteral("&Discard"));
            banner->SetShowChangesVisible(true);
        }
    } else {
        qCDebug(lcPane).noquote() << "draft" << key << ": discarded, kept for re-apply";
        if (Modified(key)) {
            save->draftText = editor->Text();
            save->draftHash = save->hash;
        }
        save->draftDiscarded = true;
        editor->ReplaceText(save->diskText);
        save->hash = save->diskHash;
        if (banner != nullptr) {
            banner->SetDiscardLabel(QStringLiteral("&Re-apply"));
            banner->SetShowChangesVisible(false);
        }
        CloseVersionWindows(editor, NoteBanner::Kind::Draft);
    }
}

void NotesPane::HideDraftBanner(const QString& key) {
    const auto save = saves_.find(key);
    if (save == saves_.end() || !save->broughtBack) {
        return;
    }
    qCDebug(lcPane).noquote() << "draft" << key << ": hidden";
    save->draftHidden = true;
    ClearLine(key, NoteBanner::Kind::Draft);
}

void NotesPane::ShowDraftBanner(const QString& key) {
    const auto save = saves_.find(key);
    if (save == saves_.end() || !save->broughtBack || !save->draftHidden) {
        return;
    }
    qCDebug(lcPane).noquote() << "draft" << key << ": banner shown again";
    save->draftHidden = false;
    ShowLine(key, NoteBanner::Kind::Draft, save->draftSentence);
}

void NotesPane::SaveAsShown(const QString& key) {
    const auto save = saves_.find(key);
    if (save == saves_.end() || !save->broughtBack) {
        return;
    }
    const auto open = part_->openNotes.constFind(key);
    const NoteEditor* editor = pages_.value(key).editor;
    if (open == part_->openNotes.cend() || open->loading || editor == nullptr || editor->IsReadOnly()) {
        qCDebug(lcPane).noquote() << "save as shown" << key << ": not loaded or read-only; nothing sent";
        return;
    }
    if (Modified(key)) {
        if (!CanSave(key)) {
            qCDebug(lcPane).noquote() << "save as shown" << key << ": cannot save now; nothing sent";
            return;
        }
        qCDebug(lcPane).noquote() << "save as shown" << key << ": modified; saved";
        SendSave(key);
    } else {
        qCDebug(lcPane).noquote() << "save as shown" << key << ": not modified; only the draft deleted";
        save->draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
        save->broughtBack = false;
        save->liveDraft = false;
        StopDraftTimer(key);
        send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
    }
}

bool NotesPane::CanTrashCurrent() const {
    const QModelIndex source = proxy_->mapToSource(tree_->currentIndex());
    return source.isValid() && RowKindOf(source) == NotesRowKind::Item &&
           source.data(NotesTreeModel::InNotesRole).toBool() &&
           static_cast<NoteState>(source.data(NotesTreeModel::StateRole).toInt()) != NoteState::Gone;
}

bool NotesPane::CanSaveActive() const { return CanSave(part_->active); }

bool NotesPane::CanSave(const QString& key) const {
    const NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || open == part_->openNotes.cend() || open->loading || editor->IsReadOnly()) {
        return false;
    }
    if (Modified(key) || IsGoneNote(key)) {
        return true;
    }
    const auto save = saves_.constFind(key);
    const NoteBanner* banner = pages_.value(key).banner;
    return save != saves_.cend() && save->changedUp && banner != nullptr &&
           banner->IsShown(NoteBanner::Kind::Changed) && banner->SaveAsShownVisible();
}

void NotesPane::SaveActive() {
    if (!CanSaveActive()) {
        qCDebug(lcPane) << "save: the active note cannot be saved now";
        return;
    }
    const NoteBanner* banner = pages_.value(part_->active).banner;
    if (banner != nullptr && banner->IsShown(NoteBanner::Kind::Changed)) {
        SaveChangedAsShown(part_->active);
        return;
    }
    SendSave(part_->active);
}

bool NotesPane::CanDiscardChanges(const QString& key) const {
    const NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    if (editor == nullptr || open == part_->openNotes.cend() || open->loading || editor->IsReadOnly()) {
        return false;
    }
    if (IsTrashedOpenNote(key)) {
        return false;
    }
    return Modified(key);
}

bool NotesPane::CanDiscardChangesActive() const { return CanDiscardChanges(part_->active); }

bool NotesPane::CanShowChanges(const QString& key) const {
    const auto item = part_->items.constFind(key);
    const auto open = part_->openNotes.constFind(key);
    if (open != part_->openNotes.cend()) {
        if (open->loading) {
            return item != part_->items.cend() && item->draft;
        }
        const NoteEditor* editor = pages_.value(key).editor;
        if (editor == nullptr) {
            return false;
        }
        if (const auto save = saves_.constFind(key); save != saves_.cend() && save->changedUp) {
            return true;
        }
        if (editor->IsReadOnly()) {
            return false;
        }
        return Modified(key);
    }
    return item != part_->items.cend() && item->draft;
}

void NotesPane::ShowChanges(const QString& key) {
    const auto open = part_->openNotes.constFind(key);
    if (open != part_->openNotes.cend() && !open->loading) {
        NoteEditor* editor = pages_.value(key).editor;
        const auto save = saves_.constFind(key);
        if (editor == nullptr || save == saves_.cend() || (!Modified(key) && !save->changedUp)) {
            qCDebug(lcPane).noquote() << "show changes" << key << ": nothing to show";
            return;
        }
        if (key != part_->active) {
            send_(person_actions::kEditNote, {{kKeyArg, key}});
        }
        if (save->changedUp) {
            SendRead(key, editor, false);
            return;
        }
        ShowVersionWindow(editor, NoteBanner::Kind::Draft, VersionText{save->diskText, editor->Text(), save->diskModified});
        qCDebug(lcPane).noquote() << "show changes" << key << ": window opened";
        return;
    }
    if (open != part_->openNotes.cend()) {
        NoteEditor* editor = pages_.value(key).editor;
        if (editor != nullptr && !showChangesDue_.contains(QPointer<NoteEditor>(editor))) {
            showChangesDue_.append(editor);
        }
        qCDebug(lcPane).noquote() << "show changes" << key << ": waiting";
        return;
    }
    send_(person_actions::kEditNote, {{kKeyArg, key}});
    NoteEditor* editor = pages_.value(key).editor;
    if (editor == nullptr) {
        qCDebug(lcPane).noquote() << "show changes" << key << ": no editor after open";
        return;
    }
    showChangesDue_.append(editor);
    qCDebug(lcPane).noquote() << "show changes" << key << ": waiting";
}

void NotesPane::DiscardChanges(const QString& key) {
    if (!CanDiscardChanges(key)) {
        qCDebug(lcPane).noquote() << "discard changes" << key << ": not modified, not loaded, or read-only";
        return;
    }
    qCDebug(lcPane).noquote() << "discard changes" << key;
    StopDraftTimer(key);
    if (NoteEditor* editor = pages_.value(key).editor; editor != nullptr) {
        CloseVersionWindows(editor);
    }
    EndChanged(key);
    send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
    SendReloadNote(key);
    UpdateTabTitle(key);
    emit Changed();
}

void NotesPane::DiscardChangesActive() { DiscardChanges(part_->active); }

bool NotesPane::CanSaveChanged(const QString& key) const {
    const NoteBanner* banner = pages_.value(key).banner;
    const NoteEditor* editor = pages_.value(key).editor;
    const auto open = part_->openNotes.constFind(key);
    const auto save = saves_.constFind(key);
    if (banner == nullptr || editor == nullptr || save == saves_.cend() || !save->changedUp) {
        qCDebug(lcPane).noquote() << "save as shown" << key << ": no changed state";
        return false;
    }
    if (!banner->SaveAsShownVisible() || editor->IsReadOnly() || open == part_->openNotes.cend() || open->loading) {
        qCDebug(lcPane).noquote() << "save as shown" << key << ": read-only or not loaded; nothing to write to";
        return false;
    }
    if (!save->saveId.isEmpty()) {
        qCDebug(lcPane).noquote() << "save as shown" << key << ": a save is out; nothing sent";
        return false;
    }
    return true;
}

bool NotesPane::SaveChangedAsShown(const QString& key) {
    if (!CanSaveChanged(key)) {
        return false;
    }
    NoteSave& save = saves_[key];
    const NoteEditor* editor = pages_.value(key).editor;
    if (editor->Text() == save.seenText) {
        qCDebug(lcPane).noquote() << "save as shown" << key << ": the tab shows the text on disk; only the draft deleted";
        save.hash = save.seenHash;
        save.diskHash = save.seenHash;
        save.diskText = editor->Text();
        save.diskModified = save.seenModified;
        save.draftCameBack = false;
        save.wasModified = false;
        save.broughtBack = false;
        save.liveDraft = false;
        save.draftDiscarded = false;
        save.draftHidden = false;
        ClearLine(key, NoteBanner::Kind::Draft);
        EndChanged(key);
        StopDraftTimer(key);
        send_(person_actions::kDiscardEdits, {{kKeyArg, key}});
        UpdateTabTitle(key);
        emit Changed();
        return true;
    }
    qCDebug(lcPane).noquote() << "save as shown" << key;
    const QString seenHash = save.seenHash;
    EndChanged(key);
    SendSave(key, seenHash);
    UpdateTabTitle(key);
    emit Changed();
    return true;
}

}  
