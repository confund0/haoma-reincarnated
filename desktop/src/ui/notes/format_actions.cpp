
#include "src/ui/notes/format_actions.h"

#include <lumos/commands.hpp>
#include <lumos/qt/source_editor.hpp>

#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>

#include <algorithm>
#include <string>

#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcFormat, "haoma.notes.format")

constexpr int kMaxHeading = 6;

QString HeadingName(int level) {
    return level == 0 ? QStringLiteral("Paragraph") : QStringLiteral("Heading %1").arg(level);
}

std::string ToStd(const QString& text) { return text.toUtf8().toStdString(); }

QString TableItemName(TableItem item) {
    switch (item) {
        case TableItem::Insert:
            return QStringLiteral("insert");
        case TableItem::NextCell:
            return QStringLiteral("next cell");
        case TableItem::PreviousCell:
            return QStringLiteral("previous cell");
        case TableItem::NextRow:
            return QStringLiteral("next row");
        case TableItem::PreviousRow:
            return QStringLiteral("previous row");
        case TableItem::Format:
            return QStringLiteral("format table");
    }
    return {};
}

class TableGridPicker final : public QWidget {
   public:
    using Pick = std::function<void(int rows, int columns)>;
    explicit TableGridPicker(Pick pick, QWidget* parent = nullptr) : QWidget(parent), pick_(std::move(pick)) {
        setObjectName(QStringLiteral("formatTablePicker"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize((kMax * kCell) + (2 * kMargin), (kMax * kCell) + (2 * kMargin) + kLabelHeight);
    }

   protected:
    void showEvent(QShowEvent*  ) override {
        rows_ = 1;
        columns_ = 1;
        setFocus(Qt::PopupFocusReason);
        update();
    }
    void paintEvent(QPaintEvent*  ) override {
        QPainter p(this);
        for (int r = 0; r < kMax; ++r) {
            for (int c = 0; c < kMax; ++c) {
                const QRect cell(kMargin + (c * kCell), kMargin + (r * kCell), kCell - 2, kCell - 2);
                p.fillRect(cell, r < rows_ && c < columns_ ? palette().highlight() : palette().button());
                p.drawRect(cell);
            }
        }
        const QRect label(0, (kMax * kCell) + kMargin, width(), kLabelHeight);
        p.drawText(label, Qt::AlignCenter, QStringLiteral("%1 x %2").arg(rows_).arg(columns_));
    }
    void mouseMoveEvent(QMouseEvent* event) override { SetFrom(event->position().toPoint()); }
    void mousePressEvent(QMouseEvent* event) override { SetFrom(event->position().toPoint()); }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (SetFrom(event->position().toPoint())) {
            Picked();
        }
    }
    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
            case Qt::Key_Left:
                Set(rows_, columns_ - 1);
                break;
            case Qt::Key_Right:
                Set(rows_, columns_ + 1);
                break;
            case Qt::Key_Up:
                Set(rows_ - 1, columns_);
                break;
            case Qt::Key_Down:
                Set(rows_ + 1, columns_);
                break;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                Picked();
                break;
            default:
                QWidget::keyPressEvent(event);
                return;
        }
        event->accept();
    }

   private:
    static constexpr int kMax = 8;
    static constexpr int kCell = 22;
    static constexpr int kMargin = 6;
    static constexpr int kLabelHeight = 20;

    bool SetFrom(const QPoint& pos) {
        if (!QRect(kMargin, kMargin, kMax * kCell, kMax * kCell).contains(pos)) {
            return false;
        }
        Set(((pos.y() - kMargin) / kCell) + 1, ((pos.x() - kMargin) / kCell) + 1);
        return true;
    }
    void Set(int rows, int columns) {
        rows_ = std::clamp(rows, 1, kMax);
        columns_ = std::clamp(columns, 1, kMax);
        update();
    }
    void Picked() {
        if (pick_) {
            pick_(rows_, columns_);
        }
    }

    Pick pick_;
    int rows_ = 1;
    int columns_ = 1;
};

}  

FormatActions::FormatActions(const Places& places)
    : QObject(places.dialogParent),
      dialogParent_(places.dialogParent),
      bar_(places.bar),
      heading_(new QComboBox(places.bar)) {
    QMenu* insert = places.insert;
    QMenu* format = places.format;
    QToolBar* bar = places.bar;
    heading_->setObjectName(QStringLiteral("formatHeading"));
    for (int level = 0; level <= kMaxHeading; ++level) {
        heading_->addItem(HeadingName(level));
    }
    heading_->setFocusPolicy(Qt::NoFocus);
    heading_->setToolTip(QStringLiteral("Heading"));
    connect(heading_, &QComboBox::activated, this, &FormatActions::SetHeading);
    bar->addWidget(heading_);
    bar->addSeparator();

    Add(FormatItem::Bold, format, QStringLiteral("&Bold"))->setShortcut(QKeySequence::Bold);
    Add(FormatItem::Italic, format, QStringLiteral("&Italic"))->setShortcut(QKeySequence::Italic);
    Add(FormatItem::Strike, format, QStringLiteral("&Strikethrough"))
        ->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_X));
    Add(FormatItem::Code, format, QStringLiteral("&Code"))->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    Add(FormatItem::Link, insert, QStringLiteral("&Link..."))->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));

    format->addSeparator();
    bar->addSeparator();
    QMenu* headings = format->addMenu(QStringLiteral("&Heading"));
    for (int level = 0; level <= kMaxHeading; ++level) {
        const QString name = level == 0 ? QStringLiteral("&Paragraph") : QStringLiteral("Heading &%1").arg(level);
        headings_.at(static_cast<std::size_t>(level)) = headings->addAction(name, this, [this, level] {
            if (editor_ == nullptr) {
                return;
            }
            lumos::qt::SourceEditor* edit = editor_->Editor();
            const int now = lumos::format_at(edit->document(), edit->selection()).heading_level;
            SetHeading(level == now ? 0 : level);
        });
        headings_.at(static_cast<std::size_t>(level))
            ->setShortcut(level == 0 ? QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N)
                                     : QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_0 + level)));
    }
    const auto ctrlShift = [](Qt::Key key) { return QKeySequence(Qt::CTRL | Qt::SHIFT | key); };
    Add(FormatItem::BulletList, format, QStringLiteral("B&ullet list"))->setShortcut(ctrlShift(Qt::Key_8));
    Add(FormatItem::OrderedList, format, QStringLiteral("&Ordered list"))->setShortcut(ctrlShift(Qt::Key_7));
    Add(FormatItem::TaskList, format, QStringLiteral("&Task list"))->setShortcut(ctrlShift(Qt::Key_9));
    Add(FormatItem::Quote, format, QStringLiteral("&Quote"));
    Add(FormatItem::Renumber, format, QStringLiteral("&Renumber"))->setCheckable(false);
    bar->addSeparator();
    Add(FormatItem::HorizontalLine, insert, QStringLiteral("&Horizontal line"))->setCheckable(false);
    Add(FormatItem::CodeBlock, insert, QStringLiteral("&Code block"))->setShortcut(ctrlShift(Qt::Key_K));

    const std::array<std::pair<FormatItem, ToolIcon>, kItems> icons{{
        {FormatItem::Bold, ToolIcon::Bold},
        {FormatItem::Italic, ToolIcon::Italic},
        {FormatItem::Strike, ToolIcon::Strike},
        {FormatItem::Code, ToolIcon::Code},
        {FormatItem::Link, ToolIcon::Link},
        {FormatItem::BulletList, ToolIcon::BulletList},
        {FormatItem::OrderedList, ToolIcon::OrderedList},
        {FormatItem::TaskList, ToolIcon::TaskList},
        {FormatItem::Quote, ToolIcon::Quote},
        {FormatItem::Renumber, ToolIcon::Renumber},
        {FormatItem::HorizontalLine, ToolIcon::HorizontalLine},
        {FormatItem::CodeBlock, ToolIcon::CodeBlock},
    }};
    for (QAction* action : actions_) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    }
    for (QAction* action : headings_) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    }
    for (const auto& [item, icon] : icons) {
        QAction* action = Action(item);
        action->setIcon(ToolbarIcon(icon));
        const QString name = QString(action->text()).remove(QLatin1Char('&')).remove(QStringLiteral("..."));
        action->setToolTip(action->shortcut().isEmpty()
                               ? name
                               : QStringLiteral("%1 (%2)").arg(name,
                                                               action->shortcut().toString(QKeySequence::NativeText)));
    }
    BuildTable(places);
    Update();
}

void FormatActions::BuildTable(const Places& places) {
    QMenu* insert = places.insert;
    QMenu* table = places.table;
    QToolBar* bar = places.bar;
    bar->addSeparator();
    tableButton_ = new QToolButton(bar);
    tableButton_->setObjectName(QStringLiteral("formatTableButton"));
    tableButton_->setIcon(ToolbarIcon(ToolIcon::Table));
    tableButton_->setToolTip(QStringLiteral("Insert table"));
    tableButton_->setPopupMode(QToolButton::InstantPopup);
    tableButton_->setFocusPolicy(Qt::NoFocus);
    auto* popup = new QMenu(tableButton_);
    connect(popup, &QMenu::aboutToShow, this, [this] { tableTarget_ = editor_; });
    auto* picker = new TableGridPicker([this, popup](int rows, int columns) {
        popup->close();
        InsertTable(tableTarget_, rows, columns);
    });
    tablePicker_ = picker;
    auto* gridAction = new QWidgetAction(popup);
    gridAction->setDefaultWidget(picker);
    popup->addAction(gridAction);
    tableButton_->setMenu(popup);
    bar->addWidget(tableButton_);

    QAction* add = insert->addAction(QStringLiteral("Insert &table..."), tableButton_, &QToolButton::showMenu);
    tableActions_.at(static_cast<std::size_t>(TableItem::Insert)) = add;
    table->addAction(add);
    table->addSeparator();
    const auto addTableItem = [this, table](TableItem item, const QString& name) {
        tableActions_.at(static_cast<std::size_t>(item)) =
            table->addAction(name, this, [this, item] { RunTable(item); });
    };
    addTableItem(TableItem::NextCell, QStringLiteral("&Next cell\tTab"));
    addTableItem(TableItem::PreviousCell, QStringLiteral("&Previous cell\tShift+Tab"));
    addTableItem(TableItem::NextRow, QStringLiteral("Next &row\tEnter"));
    addTableItem(TableItem::PreviousRow, QStringLiteral("Previous r&ow\tShift+Enter"));
    table->addSeparator();
    addTableItem(TableItem::Format, QStringLiteral("&Format table"));
    QAction* format = Action(TableItem::Format);
    format->setIcon(ToolbarIcon(ToolIcon::FormatTable));
    format->setToolTip(QStringLiteral("Format table"));
    bar->addAction(format);
}

void FormatActions::InsertTable(LumosNoteEditor* target, int rows, int columns) {
    if (target == nullptr || target != editor_) {
        qCDebug(lcFormat) << "table: insert dropped, its note is no longer shown";
        Update();
        return;
    }
    if (editor_->IsReadOnly()) {
        qCDebug(lcFormat) << "table: insert, read-only";
        Update();
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    const lumos::Document& doc = edit->document();
    const lumos::Selection sel = edit->selection();
    const std::optional<lumos::CommandResult> result = lumos::insert_table(doc, sel, rows, columns, edit->newline());
    const std::size_t line = doc.buffer().line_of(sel.cursor);
    qCDebug(lcFormat).noquote() << "table: insert" << rows << "x" << columns << "at line" << line + 1 << "column"
                                << sel.cursor - doc.buffer().line_start(line) << "->"
                                << (result.has_value() ? "applied" : "does not apply");
    edit->apply_command(result);
    editor_->setFocus();
    Update();
}

void FormatActions::RunTable(TableItem item) {
    if (editor_ == nullptr || editor_->IsReadOnly()) {
        qCDebug(lcFormat).noquote() << "table:" << TableItemName(item) << ": no editor or read-only";
        Update();
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    const lumos::Document& doc = edit->document();
    const lumos::Selection sel = edit->selection();
    std::optional<lumos::CommandResult> result;
    switch (item) {
        case TableItem::NextCell:
            result = lumos::next_cell(doc, sel, edit->newline());
            break;
        case TableItem::PreviousCell:
            result = lumos::previous_cell(doc, sel);
            break;
        case TableItem::NextRow:
            result = lumos::next_row(doc, sel, edit->newline());
            break;
        case TableItem::PreviousRow:
            result = lumos::previous_row(doc, sel);
            break;
        case TableItem::Format:
            result = lumos::format_table(doc, sel);
            break;
        case TableItem::Insert:
            break;
    }
    const std::size_t line = doc.buffer().line_of(sel.cursor);
    qCDebug(lcFormat).noquote() << "table:" << TableItemName(item) << "at line" << line + 1 << "column"
                                << sel.cursor - doc.buffer().line_start(line) << "anchor" << sel.anchor << "cursor"
                                << sel.cursor << "in table" << lumos::format_at(doc, sel).table << "->"
                                << (!result.has_value()        ? "does not apply"
                                    : result->edits.empty() ? "no change"
                                                            : "applied");
    edit->apply_command(result);
    Update();
}

QAction* FormatActions::Add(FormatItem item, QMenu* menu, const QString& name) {
    QAction* action = menu->addAction(name, this, [this, item] { Run(item); });
    action->setCheckable(true);
    bar_->addAction(action);
    actions_.at(static_cast<std::size_t>(item)) = action;
    return action;
}

void FormatActions::SetEditor(LumosNoteEditor* editor) {
    if (editor == editor_) {
        return;
    }
    if (dialog_ != nullptr) {
        qCDebug(lcFormat) << "link: dialog closed, its editor is no longer shown";
        dialog_->reject();
    }
    if (tableButton_ != nullptr && tableButton_->menu()->isVisible()) {
        qCDebug(lcFormat) << "table: popup closed, its editor is no longer shown";
        tableButton_->menu()->close();
    }
    for (QMetaObject::Connection& connection : editorConnections_) {
        disconnect(connection);
    }
    if (editor_ != nullptr) {
        for (QAction* action : actions_) {
            editor_->removeAction(action);
        }
        for (QAction* action : headings_) {
            editor_->removeAction(action);
        }
    }
    editor_ = editor;
    if (editor != nullptr) {
        editor->addActions({actions_.begin(), actions_.end()});
        editor->addActions({headings_.begin(), headings_.end()});
        editorConnections_ = {
            connect(editor->Editor(), &lumos::qt::SourceEditor::cursorPositionChanged, this, &FormatActions::Update),
            connect(editor->Editor(), &lumos::qt::SourceEditor::textChanged, this, &FormatActions::Update),
            connect(editor, &LumosNoteEditor::ReadOnlyChanged, this, &FormatActions::Update),
        };
    }
    qCDebug(lcFormat) << "editor:" << (editor != nullptr ? "lumos" : "none");
    Update();
}

void FormatActions::Run(FormatItem item) {
    if (editor_ == nullptr || editor_->IsReadOnly()) {
        qCDebug(lcFormat) << "run: no editor or read-only, item" << static_cast<int>(item);
        Update();
        return;
    }
    if (item == FormatItem::Link) {
        ToggleLink();
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    const lumos::Document& doc = edit->document();
    const lumos::Selection sel = edit->selection();
    std::optional<lumos::CommandResult> result;
    switch (item) {
        case FormatItem::Bold:
            result = lumos::toggle_inline(doc, sel, lumos::InlineKind::strong);
            break;
        case FormatItem::Italic:
            result = lumos::toggle_inline(doc, sel, lumos::InlineKind::emphasis);
            break;
        case FormatItem::Strike:
            result = lumos::toggle_inline(doc, sel, lumos::InlineKind::strikethrough);
            break;
        case FormatItem::Code:
            result = lumos::toggle_inline(doc, sel, lumos::InlineKind::code);
            break;
        case FormatItem::BulletList:
            result = lumos::toggle_block(doc, sel, lumos::BlockKind::bullet_list);
            break;
        case FormatItem::OrderedList:
            result = lumos::toggle_block(doc, sel, lumos::BlockKind::ordered_list);
            break;
        case FormatItem::TaskList:
            result = lumos::toggle_block(doc, sel, lumos::BlockKind::task_list);
            break;
        case FormatItem::Quote:
            result = lumos::toggle_block(doc, sel, lumos::BlockKind::block_quote);
            break;
        case FormatItem::Renumber:
            result = lumos::renumber(doc, sel);
            break;
        case FormatItem::HorizontalLine:
            result = lumos::insert_thematic_break(doc, sel);
            break;
        case FormatItem::CodeBlock:
            result = lumos::toggle_block(doc, sel, lumos::BlockKind::code_block);
            break;
        case FormatItem::Link:
            break;
    }
    if (!result.has_value()) {
        qCDebug(lcFormat) << "run: does not apply here, item" << static_cast<int>(item);
    }
    edit->apply_command(result);
    Update();
}

void FormatActions::SetHeading(int level) {
    if (editor_ == nullptr || editor_->IsReadOnly()) {
        qCDebug(lcFormat) << "heading: no editor or read-only";
        Update();
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    edit->apply_command(lumos::set_heading(edit->document(), edit->selection(), level));
    Update();
}

void FormatActions::ToggleLink() {
    QPointer<LumosNoteEditor> asked = editor_;
    lumos::qt::SourceEditor* edit = asked->Editor();
    const lumos::Selection sel = edit->selection();
    if (lumos::format_at(edit->document(), sel).link) {
        edit->apply_command(lumos::remove_link(edit->document(), sel));
        Update();
        return;
    }
    const std::uint64_t revision = asked->Revision();
    const QPointer<FormatActions> self(this);
    const AskLink ask = askLink_;
    const std::optional<Link> answer = ask(dialogParent_, QString::fromStdString(edit->selected_text()).simplified());
    if (self == nullptr) {
        return;
    }
    if (!answer.has_value()) {
        qCDebug(lcFormat) << "link: cancelled";
    } else if (asked == nullptr || asked != editor_ || asked->Revision() != revision || asked->IsReadOnly()) {
        qCDebug(lcFormat) << "link: dropped, the note changed while asked";
    } else {
        edit = asked->Editor();
        const std::optional<lumos::CommandResult> result =
            lumos::insert_link(edit->document(), sel, ToStd(answer->text), ToStd(answer->url.trimmed()));
        if (!result.has_value()) {
            qCDebug(lcFormat) << "link: does not apply here";
        }
        edit->apply_command(result);
    }
    Update();
}

void FormatActions::Update() {
    const bool on = editor_ != nullptr && !editor_->IsReadOnly();
    lumos::Format f;
    if (editor_ != nullptr) {
        lumos::qt::SourceEditor* edit = editor_->Editor();
        f = lumos::format_at(edit->document(), edit->selection());
    }
    using State = std::pair<FormatItem, bool>;
    const std::array states{
        State{FormatItem::Bold, f.strong},
        State{FormatItem::Italic, f.emphasis},
        State{FormatItem::Strike, f.strikethrough},
        State{FormatItem::Code, f.code},
        State{FormatItem::Link, f.link},
        State{FormatItem::BulletList, f.list == lumos::ListKind::bullet},
        State{FormatItem::OrderedList, f.list == lumos::ListKind::ordered},
        State{FormatItem::TaskList, f.task},
        State{FormatItem::Quote, f.block_quote},
        State{FormatItem::CodeBlock, f.code_block},
    };
    for (const auto& [item, checked] : states) {
        Action(item)->setChecked(checked);
    }
    for (QAction* action : actions_) {
        action->setEnabled(on);
    }
    for (QAction* action : headings_) {
        action->setEnabled(on);
    }
    heading_->setCurrentIndex(f.heading_level);
    heading_->setEnabled(on);
    const bool insertOn = on && !f.table && !f.code_block;
    Action(TableItem::Insert)->setEnabled(insertOn);
    tableButton_->setEnabled(insertOn);
    for (const TableItem item :
         {TableItem::NextCell, TableItem::PreviousCell, TableItem::NextRow, TableItem::PreviousRow, TableItem::Format}) {
        Action(item)->setEnabled(on && f.table);
    }
}

std::optional<FormatActions::Link> FormatActions::DialogLink(QWidget* parent, const QString& text) {
    const QPointer<QDialog> dialog(new QDialog(parent));
    dialog_ = dialog;
    dialog->setWindowTitle(QStringLiteral("Insert link"));
    auto* form = new QFormLayout(dialog);
    auto* textField = new QLineEdit(text, dialog);
    auto* urlField = new QLineEdit(dialog);
    urlField->setPlaceholderText(QStringLiteral("https://"));
    form->addRow(QStringLiteral("&Text:"), textField);
    form->addRow(QStringLiteral("&URL:"), urlField);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    form->addRow(buttons);
    (text.isEmpty() ? textField : urlField)->setFocus();
    const int code = dialog->exec();
    dialog_.clear();
    if (dialog == nullptr) {
        return std::nullopt;
    }
    std::optional<Link> answer;
    if (code == QDialog::Accepted) {
        answer = Link{textField->text(), urlField->text()};
    }
    dialog->deleteLater();
    return answer;
}

}  
