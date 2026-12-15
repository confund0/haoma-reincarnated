
#include "src/ui/notes/version_window.h"

#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPaintEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShortcut>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include "src/core/line_diff.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {

namespace {

QString LocalTime(const QString& modified) {
    const QDateTime when = QDateTime::fromString(modified, Qt::ISODate);
    if (!when.isValid()) {
        return QString();
    }
    return when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

constexpr int kStartWidth = 600;
constexpr int kStartHeight = 400;

enum class ShownLineRole : std::uint8_t { Context, Added, Removed, Gap };

constexpr std::size_t kWholeNoteLimit = 2000;
constexpr int kShownContext = 5;
constexpr int kWholeNote = std::numeric_limits<int>::max() / 4;

constexpr int kGutterPad = 6;

}  

class LineNumberGutter final : public QWidget {
   public:
    explicit LineNumberGutter(LineNumberedText* text);

   protected:
    void paintEvent(QPaintEvent* event) override;

   private:
    LineNumberedText* text_;
};

LineNumberedText::LineNumberedText(QWidget* parent) : QPlainTextEdit(parent), gutter_(new LineNumberGutter(this)) {
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { UpdateGutterWidth(); });
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect& rect, int dy) {
        if (dy != 0) {
            gutter_->scroll(0, dy);
        } else {
            gutter_->update(0, rect.y(), gutter_->width(), rect.height());
        }
    });
}

void LineNumberedText::SetNumbers(std::vector<QString> numbers, const QColor& fg, const QColor& bg) {
    numbers_ = std::move(numbers);
    fg_ = fg;
    bg_ = bg;
    UpdateGutterWidth();
    gutter_->update();
}

int LineNumberedText::GutterWidth() const {
    qsizetype widest = 1;
    for (const QString& number : numbers_) {
        widest = std::max(widest, number.size());
    }
    return (2 * kGutterPad) + (fontMetrics().horizontalAdvance(QLatin1Char('9')) * static_cast<int>(widest));
}

void LineNumberedText::UpdateGutterWidth() {
    setViewportMargins(GutterWidth(), 0, 0, 0);
    const QRect area = contentsRect();
    gutter_->setGeometry(QRect(area.left(), area.top(), GutterWidth(), area.height()));
}

void LineNumberedText::resizeEvent(QResizeEvent* event) {
    QPlainTextEdit::resizeEvent(event);
    UpdateGutterWidth();
}

void LineNumberedText::PaintGutter(QPaintEvent* event) {
    QPainter painter(gutter_);
    painter.fillRect(event->rect(), bg_);
    painter.setPen(fg_);
    QTextBlock block = firstVisibleBlock();
    auto top = static_cast<int>(blockBoundingGeometry(block).translated(contentOffset()).top());
    auto bottom = top + static_cast<int>(blockBoundingRect(block).height());
    while (block.isValid() && top <= event->rect().bottom()) {
        const auto at = static_cast<std::size_t>(block.blockNumber());
        if (block.isVisible() && bottom >= event->rect().top() && at < numbers_.size()) {
            painter.drawText(0, top, gutter_->width() - kGutterPad, fontMetrics().height(), Qt::AlignRight,
                             numbers_.at(at));
        }
        block = block.next();
        top = bottom;
        bottom = top + static_cast<int>(blockBoundingRect(block).height());
    }
}

LineNumberGutter::LineNumberGutter(LineNumberedText* text) : QWidget(text), text_(text) {}

void LineNumberGutter::paintEvent(QPaintEvent* event) { text_->PaintGutter(event); }

namespace {

void ShowPlain(LineNumberedText* edit, const QString& above, const QString& plain, const theme::Theme& theme) {
    std::vector<QString> numbers;
    if (!above.isEmpty()) {
        numbers.emplace_back();
    }
    const qsizetype lines = plain.count(QLatin1Char('\n')) + 1;
    for (qsizetype i = 1; i <= lines; ++i) {
        numbers.push_back(QString::number(i));
    }
    edit->setPlainText(above.isEmpty() ? plain : above + QLatin1Char('\n') + plain);
    edit->setExtraSelections({});
    edit->SetNumbers(std::move(numbers), theme::Color(theme, theme::Role::FgDim),
                     theme::Color(theme, theme::Role::BgBar));
}

struct DiffTexts {
    QString from;
    QString to;
    bool tooManyShowsTo = false;
};

void ShowDiff(LineNumberedText* edit, const DiffTexts& texts, const theme::Theme& theme) {
    linediff::LineDiff diff = linediff::DiffLines(texts.from, texts.to, kWholeNote);
    if (diff.tooMany) {
        ShowPlain(edit, QStringLiteral("Too many changes to show."), texts.tooManyShowsTo ? texts.to : texts.from,
                  theme);
        return;
    }
    if (diff.hunks.empty()) {
        ShowPlain(edit, QStringLiteral("No line changes."), texts.to, theme);
        return;
    }
    if (diff.hunks.front().lines.size() > kWholeNoteLimit) {
        diff = linediff::DiffLines(texts.from, texts.to, kShownContext);
    }
    QStringList text;
    std::vector<ShownLineRole> roles;
    std::vector<QString> numbers;
    const auto gap = [&] {
        text.push_back(QStringLiteral("⋯"));
        roles.push_back(ShownLineRole::Gap);
        numbers.emplace_back();
    };
    for (const linediff::DiffHunk& hunk : diff.hunks) {
        if (hunk.oldStart > 1 || hunk.newStart > 1 || !text.isEmpty()) {
            gap();
        }
        int newLine = hunk.newStart;
        for (const linediff::DiffLine& line : hunk.lines) {
            ShownLineRole role = ShownLineRole::Context;
            if (line.kind == linediff::DiffLineKind::Added) {
                role = ShownLineRole::Added;
            } else if (line.kind == linediff::DiffLineKind::Removed) {
                role = ShownLineRole::Removed;
            }
            text.push_back(line.text);
            roles.push_back(role);
            if (role == ShownLineRole::Removed) {
                numbers.emplace_back();
            } else {
                numbers.push_back(QString::number(newLine));
                ++newLine;
            }
        }
    }
    edit->setPlainText(text.join(QLatin1Char('\n')));
    edit->SetNumbers(std::move(numbers), theme::Color(theme, theme::Role::FgDim),
                     theme::Color(theme, theme::Role::BgBar));

    QList<QTextEdit::ExtraSelection> selections;
    QTextBlock block = edit->document()->firstBlock();
    for (std::size_t i = 0; i < roles.size() && block.isValid(); ++i, block = block.next()) {
        QTextCharFormat format;
        switch (roles.at(i)) {
            case ShownLineRole::Context:
                continue;
            case ShownLineRole::Gap:
                format.setForeground(theme::Color(theme, theme::Role::FgDim));
                break;
            case ShownLineRole::Added:
                format.setBackground(theme::Color(theme, theme::Role::BgDiffAdd));
                break;
            case ShownLineRole::Removed:
                format.setBackground(theme::Color(theme, theme::Role::BgDiffDel));
                break;
        }
        format.setProperty(QTextFormat::FullWidthSelection, true);
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(block);
        selection.format = format;
        selections.push_back(selection);
    }
    edit->setExtraSelections(selections);
}

void AddTextMenu(LineNumberedText* edit) {
    edit->setReadOnly(true);
    edit->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(edit, &QPlainTextEdit::customContextMenuRequested, edit, [edit](const QPoint& pos) {
        QMenu menu(edit);
        QAction* copy = menu.addAction(QStringLiteral("&Copy"));
        copy->setEnabled(edit->textCursor().hasSelection());
        QObject::connect(copy, &QAction::triggered, edit, &QPlainTextEdit::copy);
        QAction* selectAll = menu.addAction(QStringLiteral("Select &all"));
        QObject::connect(selectAll, &QAction::triggered, edit, &QPlainTextEdit::selectAll);
        menu.exec(edit->mapToGlobal(pos));
    });
}

QString PaneHeader(QLatin1StringView name, const QString& modified) {
    const QString time = LocalTime(modified);
    return time.isEmpty() ? QString(name) : QStringLiteral("%1: %2").arg(QString(name), time);
}

constexpr int kChangedStartWidth = 1200;
constexpr int kChangedStartHeight = 500;

}  

VersionWindow::VersionWindow(const VersionText& shown, const theme::Theme& theme, QWidget* parent)
    : QWidget(parent, Qt::Window),
      shown_(shown),
      theme_(&theme),
      edit_(new LineNumberedText(this)),
      original_(new QCheckBox(QStringLiteral("Original"), this)) {
    setObjectName(QStringLiteral("coverVersionWindow"));
    setAttribute(Qt::WA_DeleteOnClose);
    const QString time = LocalTime(shown.modified);
    setWindowTitle(time.isEmpty() ? QStringLiteral("Changes — Notes")
                                  : QStringLiteral("Changes since %1 — Notes").arg(time));
    edit_->setObjectName(QStringLiteral("coverVersionWindowText"));
    AddTextMenu(edit_);
    original_->setObjectName(QStringLiteral("coverVersionWindowOriginal"));
    original_->setChecked(false);
    connect(original_, &QCheckBox::toggled, this, &VersionWindow::UpdateDisplay);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(original_);
    bottom->addStretch(1);
    AddClose(bottom);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(edit_);
    layout->addLayout(bottom);
    resize(kStartWidth, kStartHeight);
    UpdateDisplay();
}

VersionWindow::VersionWindow(const ChangedText& changed, const theme::Theme& theme, QWidget* parent)
    : QWidget(parent, Qt::Window), theme_(&theme), changed_(changed), isChanged_(true) {
    setObjectName(QStringLiteral("coverVersionWindow"));
    setAttribute(Qt::WA_DeleteOnClose);
    const QString time = changed.originalKnown ? LocalTime(changed.originalModified) : QString();
    setWindowTitle(time.isEmpty() ? QStringLiteral("Changes — Notes")
                                  : QStringLiteral("Changes since %1 — Notes").arg(time));
    constexpr std::array<QLatin1StringView, kPaneCount> kNames{
        QLatin1StringView("Original"), QLatin1StringView("External"), QLatin1StringView("Draft")};
    auto* row = new QHBoxLayout;
    for (std::size_t i = 0; i < kPaneCount; ++i) {
        const QString name(kNames.at(i));
        auto* header = new QLabel(this);
        header->setObjectName(QStringLiteral("coverChangedHeader") + name);
        auto* copy = new QPushButton(QStringLiteral("Copy"), this);
        copy->setObjectName(QStringLiteral("coverChangedCopy") + name);
        auto* use = new QPushButton(QStringLiteral("Use this"), this);
        use->setObjectName(QStringLiteral("coverChangedUse") + name);
        const auto id = static_cast<PaneId>(i);
        connect(use, &QPushButton::clicked, this, [this, id] { emit UseClicked(id); });
        auto* pane = new LineNumberedText(this);
        pane->setObjectName(QStringLiteral("coverChangedText") + name);
        AddTextMenu(pane);
        auto* top = new QHBoxLayout;
        top->addWidget(header);
        top->addStretch(1);
        top->addWidget(copy);
        top->addWidget(use);
        uses_.at(i) = use;
        auto* column = new QVBoxLayout;
        column->addLayout(top);
        column->addWidget(pane);
        row->addLayout(column, 1);
        headers_.at(i) = header;
        copies_.at(i) = copy;
        panes_.at(i) = pane;
    }
    const std::array<QString, kPaneCount> copied{changed.original, changed.external, changed.draft};
    for (std::size_t i = 0; i < kPaneCount; ++i) {
        connect(copies_.at(i), &QPushButton::clicked, this,
                [text = copied.at(i)] { QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard); });
    }
    const auto original = static_cast<std::size_t>(PaneId::Original);
    copies_.at(original)->setEnabled(changed.originalKnown);
    uses_.at(original)->setEnabled(changed.originalKnown && changed.canWrite);
    uses_.at(static_cast<std::size_t>(PaneId::Draft))->setEnabled(changed.canWrite);
    headers_.at(original)->setText(changed.originalKnown ? PaneHeader(QLatin1StringView("Original"), changed.originalModified)
                                                         : QStringLiteral("Original: not known"));
    headers_.at(static_cast<std::size_t>(PaneId::External))
        ->setText(PaneHeader(QLatin1StringView("External"), changed.externalModified));
    const bool noEdits = changed.originalKnown && changed.draft == changed.original;
    headers_.at(static_cast<std::size_t>(PaneId::Draft))
        ->setText(noEdits ? QStringLiteral("Draft: no edits") : PaneHeader(QLatin1StringView("Draft"), changed.draftTime));
    auto* bottom = new QHBoxLayout;
    bottom->addStretch(1);
    AddClose(bottom);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(row);
    layout->addLayout(bottom);
    resize(kChangedStartWidth, kChangedStartHeight);
    UpdateDisplay();
}

void VersionWindow::DisableUse() {
    useDisabled_ = true;
    for (QPushButton* use : uses_) {
        if (use != nullptr) {
            use->setEnabled(false);
        }
    }
}

void VersionWindow::AddClose(QLayout* below) {
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    close->setObjectName(QStringLiteral("coverVersionWindowClose"));
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    for (const QKeySequence& keys : {QKeySequence(Qt::Key_Escape), QKeySequence(QKeySequence::Close)}) {
        auto* shortcut = new QShortcut(keys, this);
        connect(shortcut, &QShortcut::activated, this, &QWidget::close);
    }
    below->addWidget(close);
}

void VersionWindow::Repaint(const theme::Theme& theme) {
    if (theme_ == &theme) {
        return;
    }
    theme_ = &theme;
    std::vector<std::pair<QScrollBar*, int>> places;
    for (LineNumberedText* text : {edit_, panes_.at(0), panes_.at(1), panes_.at(2)}) {
        if (text != nullptr) {
            places.emplace_back(text->verticalScrollBar(), text->verticalScrollBar()->value());
        }
    }
    UpdateDisplay();
    for (const auto& [bar, at] : places) {
        bar->setValue(at);
    }
}

void VersionWindow::UpdateDisplay() {
    if (isChanged_) {
        UpdateChanged();
        return;
    }
    if (original_->isChecked()) {
        ShowPlain(edit_, QString(), shown_.text, *theme_);
        return;
    }
    ShowDiff(edit_, DiffTexts{shown_.text, shown_.editorText, false}, *theme_);
}

void VersionWindow::UpdateChanged() {
    LineNumberedText* original = panes_.at(static_cast<std::size_t>(PaneId::Original));
    if (changed_.originalKnown) {
        ShowPlain(original, QString(), changed_.original, *theme_);
    } else {
        original->setPlainText(QStringLiteral("The draft was made from an older text."));
        original->SetNumbers({QString()}, theme::Color(*theme_, theme::Role::FgDim),
                             theme::Color(*theme_, theme::Role::BgBar));
        QTextCharFormat format;
        format.setForeground(theme::Color(*theme_, theme::Role::FgDim));
        format.setProperty(QTextFormat::FullWidthSelection, true);
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(original->document()->firstBlock());
        selection.format = format;
        original->setExtraSelections({selection});
    }
    ShowPlain(panes_.at(static_cast<std::size_t>(PaneId::External)), QString(), changed_.external, *theme_);
    LineNumberedText* draft = panes_.at(static_cast<std::size_t>(PaneId::Draft));
    if (!changed_.originalKnown || changed_.draft == changed_.original) {
        ShowPlain(draft, QString(), changed_.draft, *theme_);
        return;
    }
    ShowDiff(draft, DiffTexts{changed_.original, changed_.draft, true}, *theme_);
}

}  
