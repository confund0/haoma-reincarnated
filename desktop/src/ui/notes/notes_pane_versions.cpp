
#include "src/ui/notes/notes_pane.h"

#include <QPointer>

#include <algorithm>
#include <optional>
#include <vector>

#include "src/ui/notes/version_window.h"

namespace haoma::desktop {

void NotesPane::ShowVersionWindow(NoteEditor* editor, NoteBanner::Kind kind, const VersionText& shown) {
    std::erase_if(versionWindows_, [](const VersionWindowEntry& entry) { return entry.window.isNull(); });
    for (const VersionWindowEntry& entry : versionWindows_) {
        if (entry.editor == editor && entry.kind == kind && entry.text == shown.text &&
            entry.editorText == shown.editorText) {
            entry.window->raise();
            entry.window->activateWindow();
            return;
        }
    }
    QWidget* parent = tree_->window();
    auto* window = new VersionWindow(shown, delegate_->Shown(), parent);
    versionWindows_.push_back(
        VersionWindowEntry{editor, kind, shown.text, shown.editorText, QString(), QPointer<VersionWindow>(window)});
    window->show();
}

void NotesPane::ShowChangedWindow(NoteEditor* editor, const ChangedText& changed) {
    std::erase_if(versionWindows_, [](const VersionWindowEntry& entry) { return entry.window.isNull(); });
    for (const VersionWindowEntry& entry : versionWindows_) {
        if (entry.editor == editor && entry.kind == NoteBanner::Kind::Changed && entry.text == changed.external &&
            entry.editorText == changed.draft && entry.originalText == changed.original &&
            !entry.window->UseDisabled()) {
            entry.window->raise();
            entry.window->activateWindow();
            return;
        }
    }
    auto* window = new VersionWindow(changed, delegate_->Shown(), tree_->window());
    versionWindows_.push_back(VersionWindowEntry{editor, NoteBanner::Kind::Changed, changed.external, changed.draft,
                                                 changed.original, QPointer<VersionWindow>(window)});
    connect(window, &VersionWindow::UseClicked, this,
            [this, owner = QPointer<NoteEditor>(editor), window](VersionWindow::PaneId pane) {
                const ChangedText& shown = window->Changed();
                QString text = shown.draft;
                if (pane == VersionWindow::PaneId::Original) {
                    text = shown.original;
                } else if (pane == VersionWindow::PaneId::External) {
                    text = shown.external;
                }
                UseChanged(owner.data(), UseChoice{text, shown.externalHash, pane == VersionWindow::PaneId::External,
                                                   pane == VersionWindow::PaneId::Original});
            });
    window->show();
}

void NotesPane::CloseVersionWindows(const NoteEditor* editor, std::optional<NoteBanner::Kind> only) {
    const auto closes = [editor, only](const VersionWindowEntry& entry) {
        return entry.editor == editor && (!only.has_value() || entry.kind == *only);
    };
    std::vector<QPointer<VersionWindow>> toClose;
    for (const VersionWindowEntry& entry : versionWindows_) {
        if (closes(entry) && !entry.window.isNull()) {
            toClose.push_back(entry.window);
        }
    }
    std::erase_if(versionWindows_, closes);
    for (const QPointer<VersionWindow>& window : toClose) {
        if (!window.isNull()) {
            window->close();
        }
    }
}

void NotesPane::CloseAllVersionWindows() {
    std::vector<QPointer<VersionWindow>> toClose;
    for (const VersionWindowEntry& entry : versionWindows_) {
        if (!entry.window.isNull()) {
            toClose.push_back(entry.window);
        }
    }
    versionWindows_.clear();
    for (const QPointer<VersionWindow>& window : toClose) {
        if (!window.isNull()) {
            window->close();
        }
    }
}

}  
