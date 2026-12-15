
#include "src/ui/notes/note_editor.h"

#include <QAction>
#include <QMenu>
#include <QPoint>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScrollBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace haoma::desktop {

NoteEditorFactory PlainNoteEditorFactory() {
    return [] { return static_cast<NoteEditor*>(new PlainNoteEditor); };
}

PlainNoteEditor::PlainNoteEditor(QWidget* parent) : NoteEditor(parent), edit_(new QPlainTextEdit(this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(edit_);
    setFocusProxy(edit_);
    connect(edit_, &QPlainTextEdit::textChanged, this, &NoteEditor::TextChanged);
    connect(edit_->document(), &QTextDocument::modificationChanged, this, &NoteEditor::ModificationChanged);
    connect(edit_->document(), &QTextDocument::contentsChange, this, &PlainNoteEditor::OnContentsChange);
    edit_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(edit_, &QPlainTextEdit::customContextMenuRequested, this, &PlainNoteEditor::ShowMenu);
}

void PlainNoteEditor::OnContentsChange(int  , int charsRemoved, int charsAdded) {
    if (loading_ || (charsRemoved == 0 && charsAdded == 0)) {
        return;
    }
    ++revision_;
}

void PlainNoteEditor::SetText(const QString& text) {
    loading_ = true;
    edit_->setPlainText(text);
    edit_->document()->clearUndoRedoStacks();
    edit_->document()->setModified(false);
    loading_ = false;
}

QString PlainNoteEditor::Text() const {
    QString raw = edit_->document()->toRawText();
    raw.replace(QChar(u' '), QLatin1Char('\n'));
    return raw;
}

int PlainNoteEditor::Length() const { return edit_->document()->characterCount() - 1; }

bool PlainNoteEditor::IsModified() const { return edit_->document()->isModified(); }

void PlainNoteEditor::MarkSaved() { edit_->document()->setModified(false); }

void PlainNoteEditor::ReplaceText(const QString& text) {
    QTextCursor cursor(edit_->document());
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.insertText(text);
    cursor.endEditBlock();
}

void PlainNoteEditor::SetReadOnly(bool readOnly) { edit_->setReadOnly(readOnly); }

bool PlainNoteEditor::IsReadOnly() const { return edit_->isReadOnly(); }

void PlainNoteEditor::Undo() { edit_->undo(); }

void PlainNoteEditor::Redo() { edit_->redo(); }

bool PlainNoteEditor::CanUndo() const { return edit_->document()->isUndoAvailable(); }

bool PlainNoteEditor::CanRedo() const { return edit_->document()->isRedoAvailable(); }

void PlainNoteEditor::SetShowDraftBar(std::function<bool()> visible, std::function<void()> onClick) {
    showDraftBarVisible_ = std::move(visible);
    showDraftBarClicked_ = std::move(onClick);
}

QMenu* PlainNoteEditor::MakeMenu(const QPoint& pos) {
    QMenu* menu = edit_->createStandardContextMenu(pos);
    if (showDraftBarVisible_ && showDraftBarVisible_()) {
        QAction* show = new QAction(QStringLiteral("Show the draft bar"), menu);
        connect(show, &QAction::triggered, this, [this] {
            if (showDraftBarClicked_) {
                showDraftBarClicked_();
            }
        });
        QAction* first = menu->actions().isEmpty() ? nullptr : menu->actions().constFirst();
        menu->insertAction(first, show);
        menu->insertSeparator(first);
    }
    return menu;
}

void PlainNoteEditor::ShowMenu(const QPoint& pos) {
    const QPointer<QMenu> menu(MakeMenu(pos));
    menu->exec(edit_->viewport()->mapToGlobal(pos));
    if (menu != nullptr) {
        menu->deleteLater();
    }
}

}  
