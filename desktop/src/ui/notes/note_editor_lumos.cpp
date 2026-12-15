
#include "src/ui/notes/note_editor_lumos.h"

#include <lumos/commands.hpp>
#include <lumos/qt/source_editor.hpp>
#include <lumos/tools.hpp>

#include <QAction>
#include <QApplication>
#include <QDropEvent>
#include <QFontDatabase>
#include <QLoggingCategory>
#include <QMenu>
#include <QMimeData>
#include <QPoint>
#include <QPointer>
#include <QTextCharFormat>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcEditor, "haoma.notes.editor")

std::string ToStd(const QString& text) { return text.toUtf8().toStdString(); }

QStringList LocalFiles(const QMimeData* mime) {
    QStringList files;
    if (mime == nullptr || !mime->hasUrls()) {
        return files;
    }
    for (const QUrl& url : mime->urls()) {
        if (url.isLocalFile()) {
            files.append(url.toLocalFile());
        }
    }
    return files;
}

enum class LinkOpen : std::uint8_t { Attachment, Web, None };

bool AsksForAnAttachment(const QUrl& mail) {
    if (mail.hasFragment() || mail.query(QUrl::FullyDecoded).contains(QLatin1Char('?'))) {
        return true;
    }
    const QList<std::pair<QString, QString>> items = QUrlQuery(mail).queryItems(QUrl::FullyDecoded);
    return std::ranges::any_of(items, [](const std::pair<QString, QString>& item) {
        return item.first.compare(QStringLiteral("attach"), Qt::CaseInsensitive) == 0 ||
               item.first.compare(QStringLiteral("attachment"), Qt::CaseInsensitive) == 0 ||
               item.first.compare(QStringLiteral("insert"), Qt::CaseInsensitive) == 0;
    });
}

LinkOpen OpenOf(const lumos::LinkTarget& target) {
    if (target.form == lumos::UrlForm::relative_path) {
        return LinkOpen::Attachment;
    }
    if (target.form != lumos::UrlForm::scheme_url) {
        return LinkOpen::None;
    }
    const QUrl url(QString::fromStdString(target.url));
    if (!url.isValid()) {
        return LinkOpen::None;
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("http") || scheme == QStringLiteral("https")) {
        return LinkOpen::Web;
    }
    if (scheme == QStringLiteral("mailto") && !AsksForAnAttachment(url)) {
        return LinkOpen::Web;
    }
    return LinkOpen::None;
}

}  

QFont NoteFont(const QString& family) {
    QFont font = QApplication::font();
    font.setStyleHint(QFont::Monospace);
    if (!family.isEmpty()) {
        font.setFamily(family);
        return font;
    }
    font.setFamily(QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    font.setFixedPitch(true);
    return font;
}

NoteEditorFactory LumosNoteEditorFactory() {
    return [] { return static_cast<NoteEditor*>(new LumosNoteEditor); };
}

LumosNoteEditor::LumosNoteEditor(QWidget* parent) : NoteEditor(parent), edit_(new lumos::qt::SourceEditor(this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(edit_);
    setFocusProxy(edit_);
    edit_->set_page_centred(false);
    edit_->setFont(NoteFont());
    edit_->setObjectName(QStringLiteral("noteText"));
    connect(edit_, &lumos::qt::SourceEditor::textChanged, this, &LumosNoteEditor::OnTextChanged);
    connect(edit_, &lumos::qt::SourceEditor::textChanged, this, &NoteEditor::TextChanged);
    connect(edit_, &lumos::qt::SourceEditor::modificationChanged, this, &NoteEditor::ModificationChanged);
    edit_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(edit_, &lumos::qt::SourceEditor::customContextMenuRequested, this, &LumosNoteEditor::ShowMenu);
    edit_->viewport()->installEventFilter(this);
    connect(edit_, &lumos::qt::SourceEditor::linkActivated, this, [this](const lumos::LinkTarget& target) {
        const QString url = QString::fromStdString(target.url);
        switch (OpenOf(target)) {
            case LinkOpen::Attachment:
                emit OpenAsked(url, target.kind == lumos::md::UrlKind::image);
                return;
            case LinkOpen::Web:
                emit OpenWebAsked(url);
                return;
            case LinkOpen::None:
                qCDebug(lcEditor) << "open: Ctrl+click on a link that does not open from here";
                emit OpenNotAttachment();
                return;
        }
    });
}

bool LumosNoteEditor::InsertAttachment(const QString& link, const QString& name, bool image, bool breakBefore) {
    if (edit_->is_read_only()) {
        qCDebug(lcEditor) << "attach: not inserted, read-only";
        return false;
    }
    const std::size_t offset = edit_->cursor_position();
    const lumos::Selection at{offset, offset};
    std::optional<lumos::CommandResult> result =
        image ? lumos::insert_image(edit_->document(), at, ToStd(name), ToStd(link))
              : lumos::insert_link(edit_->document(), at, ToStd(name), ToStd(link));
    qCDebug(lcEditor) << "attach:" << (image ? "picture" : "file") << "at offset" << offset << "->"
                      << (result.has_value() ? "inserted" : "does not apply");
    if (result.has_value() && breakBefore) {
        const std::string& newline = edit_->newline();
        result->edits.push_back(lumos::Edit{offset, 0, newline});
        result->selection.anchor += newline.size();
        result->selection.cursor += newline.size();
    }
    return edit_->apply_command(result);
}

bool LumosNoteEditor::Attachable() const { return attachable_ ? attachable_() : !edit_->is_read_only(); }

bool LumosNoteEditor::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if (watched != edit_->viewport() ||
        (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)) {
        return NoteEditor::eventFilter(watched, event);
    }
    auto* drop = dynamic_cast<QDropEvent*>(event);
    const QStringList files = drop != nullptr ? LocalFiles(drop->mimeData()) : QStringList();
    if (files.isEmpty()) {
        return NoteEditor::eventFilter(watched, event);
    }
    if (!Attachable() || !drop->possibleActions().testFlag(Qt::CopyAction)) {
        drop->ignore();
        return true;
    }
    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    if (type == QEvent::Drop) {
        const std::size_t offset = edit_->offset_at(drop->position().toPoint());
        edit_->select(offset, offset);
        const qsizetype others = drop->mimeData()->urls().size() - files.size();
        qCDebug(lcEditor) << "attach: drop of" << files.size() << "files at offset" << offset << ";" << others
                          << "other URLs left out";
        emit FilesDropped(files);
    }
    return true;
}

void LumosNoteEditor::OnTextChanged() {
    ++revision_;
    UpdateListMarks();
}

void LumosNoteEditor::SetText(const QString& text) {
    edit_->set_text(text.toUtf8().toStdString());
    ++loads_;
    UpdateListMarks();
    emit Loaded();
}

void LumosNoteEditor::UpdateListMarks() {
    QTextCharFormat format;
    format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
    format.setUnderlineColor(listMarkColour_);
    edit_->set_marks(kListMarkLayer, lumos::out_of_sequence(edit_->document()), format);
}

void LumosNoteEditor::SetListMarkColour(const QColor& colour) {
    listMarkColour_ = colour;
    UpdateListMarks();
}

QString LumosNoteEditor::Text() const { return QString::fromUtf8(edit_->text()); }

int LumosNoteEditor::Length() const { return static_cast<int>(Text().size()); }

bool LumosNoteEditor::IsModified() const { return edit_->is_modified(); }

void LumosNoteEditor::MarkSaved() { edit_->mark_saved(); }

void LumosNoteEditor::ReplaceText(const QString& text) { edit_->replace_text(text.toUtf8().toStdString()); }

void LumosNoteEditor::SetReadOnly(bool readOnly) {
    if (readOnly == edit_->is_read_only()) {
        return;
    }
    edit_->set_read_only(readOnly);
    emit ReadOnlyChanged(readOnly);
}

bool LumosNoteEditor::IsReadOnly() const { return edit_->is_read_only(); }

void LumosNoteEditor::Undo() { edit_->undo(); }

void LumosNoteEditor::Redo() { edit_->redo(); }

bool LumosNoteEditor::CanUndo() const { return edit_->canUndo(); }

bool LumosNoteEditor::CanRedo() const { return edit_->canRedo(); }

void LumosNoteEditor::SetMaxTextWidth(int chars) { edit_->set_max_text_width(chars); }

void LumosNoteEditor::SetNoteFont(const QString& family) {
    if (family.isEmpty()) {
        edit_->setStyleSheet({});
        return;
    }
    edit_->setStyleSheet(QStringLiteral("#%1 { font-family: \"%2\"; }").arg(edit_->objectName(), family));
}

void LumosNoteEditor::SetStyleTable(const lumos::qt::StyleTable& table) { edit_->set_style_table(table); }

void LumosNoteEditor::SetShowDraftBar(std::function<bool()> visible, std::function<void()> onClick) {
    showDraftBarVisible_ = std::move(visible);
    showDraftBarClicked_ = std::move(onClick);
}

QMenu* LumosNoteEditor::MakeMenu(const QPoint& pos) {
    auto* menu = new QMenu(edit_);
    if (showDraftBarVisible_ && showDraftBarVisible_()) {
        QAction* show = new QAction(QStringLiteral("Show the draft bar"), menu);
        connect(show, &QAction::triggered, this, [this] {
            if (showDraftBarClicked_) {
                showDraftBarClicked_();
            }
        });
        menu->addAction(show);
        menu->addSeparator();
    }
    QAction* undo = menu->addAction(QStringLiteral("Undo"), edit_, &lumos::qt::SourceEditor::undo);
    undo->setEnabled(edit_->canUndo());
    QAction* redo = menu->addAction(QStringLiteral("Redo"), edit_, &lumos::qt::SourceEditor::redo);
    redo->setEnabled(edit_->canRedo());
    menu->addSeparator();
    QAction* cut = menu->addAction(QStringLiteral("Cut"), edit_, &lumos::qt::SourceEditor::cut);
    cut->setEnabled(edit_->has_selection() && !edit_->is_read_only());
    QAction* copy = menu->addAction(QStringLiteral("Copy"), edit_, &lumos::qt::SourceEditor::copy);
    copy->setEnabled(edit_->has_selection());
    QAction* paste = menu->addAction(QStringLiteral("Paste"), edit_, &lumos::qt::SourceEditor::paste);
    paste->setEnabled(!edit_->is_read_only());
    menu->addSeparator();
    menu->addAction(QStringLiteral("Select All"), edit_, &lumos::qt::SourceEditor::selectAll);
    const std::size_t offset = edit_->offset_at(pos);
    const lumos::LinkTarget link = lumos::link_at(edit_->document(), offset).value_or(lumos::LinkTarget{});
    const LinkOpen open = link.url.empty() ? LinkOpen::None : OpenOf(link);
    const QString url = QString::fromStdString(link.url);
    if (open == LinkOpen::Attachment) {
        const bool image = link.kind == lumos::md::UrlKind::image;
        menu->addSeparator();
        menu->addAction(QStringLiteral("Open attachment"), this, [this, url, image] { emit OpenAsked(url, image); });
    } else if (open == LinkOpen::Web) {
        menu->addSeparator();
        menu->addAction(QStringLiteral("Open link"), this, [this, url] { emit OpenWebAsked(url); });
    }
    if (edit_->is_read_only()) {
        return menu;
    }
    if (Attachable()) {
        menu->addSeparator();
        menu->addAction(QStringLiteral("Picture..."), this, [this] { emit AttachAsked(AttachMode::Picture); });
        menu->addAction(QStringLiteral("Attach file..."), this, [this] { emit AttachAsked(AttachMode::File); });
    }
    for (const lumos::ByteRange& mark : edit_->marks(kListMarkLayer)) {
        if (offset < mark.start || offset > mark.end) {
            continue;
        }
        const lumos::Selection at{offset, offset};
        const std::uint64_t revision = revision_;
        const std::uint64_t loads = loads_;
        const auto run = [this, at, revision, loads](const char* name, auto command) {
            if (revision != revision_ || loads != loads_) {
                qCDebug(lcEditor) << "list:" << name << "at offset" << at.cursor << "-> dropped, the text changed";
                return;
            }
            if (edit_->is_read_only()) {
                qCDebug(lcEditor) << "list:" << name << "at offset" << at.cursor << "-> dropped, read-only";
                return;
            }
            const std::size_t line = edit_->document().buffer().line_of(at.cursor);
            const std::size_t column = at.cursor - edit_->document().buffer().line_start(line);
            const std::optional<lumos::CommandResult> result = command(edit_->document(), at);
            qCDebug(lcEditor) << "list:" << name << "at line" << line + 1 << "column" << column << "->"
                              << (result.has_value() ? "applied" : "does not apply");
            edit_->apply_command(result);
        };
        menu->addSeparator();
        menu->addAction(QStringLiteral("Renumber list"), this, [run] {
            run("renumber", [](const lumos::Document& doc, lumos::Selection sel) { return lumos::renumber(doc, sel); });
        });
        menu->addAction(QStringLiteral("Make it text"), this, [run] {
            run("make it text",
                [](const lumos::Document& doc, lumos::Selection sel) { return lumos::marker_to_text(doc, sel); });
        });
        break;
    }
    return menu;
}

void LumosNoteEditor::ShowMenu(const QPoint& pos) {
    const QPointer<QMenu> menu(MakeMenu(pos));
    menu->exec(edit_->viewport()->mapToGlobal(pos));
    if (menu != nullptr) {
        menu->deleteLater();
    }
}

}  
