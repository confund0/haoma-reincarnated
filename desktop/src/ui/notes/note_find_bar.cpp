
#include "src/ui/notes/note_find_bar.h"

#include <lumos/commands.hpp>
#include <lumos/qt/source_editor.hpp>

#include <QCheckBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTextCharFormat>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <string>

#include "src/ui/notes/note_editor_lumos.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcFind, "haoma.notes.find")

std::string ToStd(const QString& text) { return text.toUtf8().toStdString(); }

constexpr int kSideMargin = 4;
constexpr int kTopMargin = 2;

QString EscapeRegex(const QString& text) {
    static const QString kSpecial = QStringLiteral("\\^$.|?*+()[]{}/");
    QString out;
    out.reserve(text.size() * 2);
    for (const QChar c : text) {
        if (kSpecial.contains(c)) {
            out.append(QLatin1Char('\\'));
        }
        out.append(c);
    }
    return out;
}

bool IsEnter(const QKeyEvent* key) { return key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter; }

}  

NoteFindBar::NoteFindBar(LumosNoteEditor* editor, QWidget* parent)
    : QWidget(parent),
      editor_(editor),
      pattern_(new QLineEdit(this)),
      replacement_(new QLineEdit(this)),
      case_(new QCheckBox(QStringLiteral("Aa"), this)),
      word_(new QCheckBox(QStringLiteral("Word"), this)),
      regex_(new QCheckBox(QStringLiteral("Regex"), this)),
      previous_(new QToolButton(this)),
      next_(new QToolButton(this)),
      replace_(new QPushButton(QStringLiteral("Replace"), this)),
      replaceAll_(new QPushButton(QStringLiteral("Replace all"), this)),
      count_(new QLabel(this)),
      close_(new QToolButton(this)) {
    setObjectName(QStringLiteral("noteFindBar"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(kSideMargin, kTopMargin, kSideMargin, kTopMargin);

    auto* row1 = new QHBoxLayout;
    pattern_->setPlaceholderText(QStringLiteral("Find"));
    case_->setToolTip(QStringLiteral("Match case"));
    word_->setToolTip(QStringLiteral("Whole word"));
    regex_->setToolTip(QStringLiteral("Regular expression"));
    previous_->setText(QStringLiteral("↑"));
    previous_->setToolTip(QStringLiteral("Previous match (Shift+F3)"));
    next_->setText(QStringLiteral("↓"));
    next_->setToolTip(QStringLiteral("Next match (F3)"));
    close_->setText(QStringLiteral("✕"));
    close_->setToolTip(QStringLiteral("Close (Esc)"));
    row1->addWidget(pattern_, 1);
    row1->addWidget(case_);
    row1->addWidget(word_);
    row1->addWidget(regex_);
    row1->addWidget(previous_);
    row1->addWidget(next_);
    row1->addWidget(count_);
    row1->addWidget(close_);
    outer->addLayout(row1);

    auto* row2 = new QHBoxLayout;
    replacement_->setPlaceholderText(QStringLiteral("Replace"));
    row2->addWidget(replacement_, 1);
    row2->addWidget(replace_);
    row2->addWidget(replaceAll_);
    outer->addLayout(row2);

    hide();

    pattern_->installEventFilter(this);
    replacement_->installEventFilter(this);
    connect(pattern_, &QLineEdit::textChanged, this, &NoteFindBar::Search);
    for (QCheckBox* box : {case_, word_, regex_}) {
        connect(box, &QCheckBox::toggled, this, &NoteFindBar::Search);
    }
    connect(previous_, &QToolButton::clicked, this, [this] { MoveTo(false); });
    connect(next_, &QToolButton::clicked, this, [this] { MoveTo(true); });
    connect(replace_, &QPushButton::clicked, this, &NoteFindBar::ReplaceOne);
    connect(replaceAll_, &QPushButton::clicked, this, &NoteFindBar::ReplaceAll);
    connect(close_, &QToolButton::clicked, this, &NoteFindBar::Close);
    const auto again = [this] {
        if (!isHidden() && !applying_) {
            Search();
        }
    };
    connect(editor_->Editor(), &lumos::qt::SourceEditor::textChanged, this, again);
    connect(editor_, &LumosNoteEditor::Loaded, this, again);
    connect(editor_, &LumosNoteEditor::ReadOnlyChanged, this, &NoteFindBar::FollowReadOnly);

    auto* esc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    esc->setContext(Qt::WidgetWithChildrenShortcut);
    connect(esc, &QShortcut::activated, this, &NoteFindBar::Close);
    textEsc_ = new QShortcut(QKeySequence(Qt::Key_Escape), editor_);
    textEsc_->setContext(Qt::WidgetWithChildrenShortcut);
    textEsc_->setEnabled(false);
    connect(textEsc_, &QShortcut::activated, this, &NoteFindBar::Close);
}

void NoteFindBar::OpenFind() { Open(false); }

void NoteFindBar::OpenReplace() { Open(true); }

void NoteFindBar::Open(bool replace) {
    if (editor_ == nullptr) {
        return;
    }
    replaceAsked_ = replace;
    const std::string selected = editor_->Editor()->selected_text();
    const lumos::Selection sel = editor_->Editor()->selection();
    const bool isCurrent = !isHidden() && current_.has_value() && *current_ < matches_.size() &&
                           matches_[*current_].start == std::min(sel.anchor, sel.cursor) &&
                           matches_[*current_].end == std::max(sel.anchor, sel.cursor);
    if (!isCurrent && !selected.empty() && selected.find_first_of("\r\n") == std::string::npos) {
        const QSignalBlocker block(pattern_);
        const QString text = QString::fromStdString(selected);
        pattern_->setText(regex_->isChecked() ? EscapeRegex(text) : text);
    }
    qCDebug(lcFind) << "open:" << (replace ? "replace" : "find");
    show();
    if (textEsc_ != nullptr) {
        textEsc_->setEnabled(true);
    }
    FollowReadOnly();
    pattern_->setFocus();
    pattern_->selectAll();
    Search();
}

void NoteFindBar::FindNext(bool forward) {
    if (isHidden() || pattern_->text().isEmpty()) {
        OpenFind();
        return;
    }
    MoveTo(forward);
}

QString NoteFindBar::CountText() const { return count_->text(); }

bool NoteFindBar::ReplaceShown() const { return !replacement_->isHidden(); }

bool NoteFindBar::eventFilter(QObject* watched, QEvent* event) {
    if (const auto* key = dynamic_cast<const QKeyEvent*>(event); key != nullptr && event->type() == QEvent::KeyPress) {
        if (watched == pattern_ && IsEnter(key)) {
            MoveTo(!key->modifiers().testFlag(Qt::ShiftModifier));
            return true;
        }
        if (watched == replacement_ && IsEnter(key)) {
            ReplaceOne();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

lumos::FindOptions NoteFindBar::Options() const {
    return {.case_sensitive = case_->isChecked(), .whole_word = word_->isChecked(), .regex = regex_->isChecked()};
}

bool NoteFindBar::Recompute() {
    matches_.clear();
    status_ = lumos::FindStatus::ok;
    emptyMatches_ = false;
    if (editor_ == nullptr || pattern_->text().isEmpty()) {
        return true;
    }
    lumos::FindResult found = lumos::find_all(editor_->Editor()->document(), ToStd(pattern_->text()), Options());
    if (found.status != lumos::FindStatus::ok) {
        qCDebug(lcFind) << "search:"
                        << (found.status == lumos::FindStatus::limit_hit ? "regex hit a limit" : "not a valid regex");
        status_ = found.status;
        return false;
    }
    emptyMatches_ = std::erase_if(found.hits, [](const lumos::ByteRange& r) { return r.start == r.end; }) > 0;
    matches_ = std::move(found.hits);
    return true;
}

std::optional<std::size_t> NoteFindBar::Nearest(std::size_t pos, bool forward, bool wrap) const {
    if (matches_.empty()) {
        return std::nullopt;
    }
    const auto it = std::ranges::lower_bound(matches_, pos, {}, &lumos::ByteRange::start);
    const auto index = static_cast<std::size_t>(it - matches_.begin());
    if (forward) {
        if (it != matches_.end()) {
            return index;
        }
        return wrap ? std::optional<std::size_t>(0) : std::nullopt;
    }
    if (index > 0) {
        return index - 1;
    }
    return wrap ? std::optional<std::size_t>(matches_.size() - 1) : std::nullopt;
}

void NoteFindBar::Search() {
    if (editor_ == nullptr) {
        return;
    }
    Recompute();
    const lumos::Selection sel = editor_->Editor()->selection();
    current_ = Nearest(std::min(sel.anchor, sel.cursor), true, true);
    ShowResult();
}

void NoteFindBar::MoveTo(bool forward) {
    if (editor_ == nullptr) {
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    Recompute();
    const lumos::Selection sel = edit->selection();
    const std::size_t from = forward ? std::max(sel.anchor, sel.cursor) : std::min(sel.anchor, sel.cursor);
    current_ = Nearest(from, forward, true);
    if (current_.has_value()) {
        edit->select(matches_[*current_].start, matches_[*current_].end);
    }
    ShowResult();
}

void NoteFindBar::ReplaceOne() {
    if (editor_ == nullptr || editor_->IsReadOnly() || !current_.has_value() || *current_ >= matches_.size()) {
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    applying_ = true;
    const bool done = edit->apply_command(lumos::replace_one(edit->document(), matches_[*current_],
                                                             ToStd(pattern_->text()), ToStd(replacement_->text()),
                                                             Options()));
    applying_ = false;
    qCDebug(lcFind) << "replace:" << (done ? "one" : "stale, found again");
    Recompute();
    current_ = Nearest(edit->selection().cursor, true, !done);
    if (current_.has_value()) {
        edit->select(matches_[*current_].start, matches_[*current_].end);
    }
    ShowResult();
}

void NoteFindBar::ReplaceAll() {
    if (editor_ == nullptr || editor_->IsReadOnly() || pattern_->text().isEmpty() || emptyMatches_) {
        return;
    }
    lumos::qt::SourceEditor* edit = editor_->Editor();
    const std::size_t before = matches_.size();
    applying_ = true;
    lumos::ReplaceAllResult result =
        lumos::replace_all(edit->document(), ToStd(pattern_->text()), ToStd(replacement_->text()), Options());
    const bool done = edit->apply_command(std::move(result.command));
    applying_ = false;
    qCDebug(lcFind) << "replace all:" << (done ? before : 0) << "matches"
                    << (result.status == lumos::FindStatus::limit_hit ? "(regex hit a limit)" : "");
    Search();
}

void NoteFindBar::Close() {
    hide();
    if (textEsc_ != nullptr) {
        textEsc_->setEnabled(false);
    }
    matches_.clear();
    current_.reset();
    status_ = lumos::FindStatus::ok;
    qCDebug(lcFind) << "close";
    if (editor_ == nullptr) {
        return;
    }
    editor_->Editor()->set_marks(kMatchLayer, {}, QTextCharFormat());
    editor_->Editor()->set_marks(kCurrentLayer, {}, QTextCharFormat());
    editor_->Editor()->setFocus();
}

void NoteFindBar::FollowReadOnly() {
    const bool on = replaceAsked_ && editor_ != nullptr && !editor_->IsReadOnly();
    replacement_->setVisible(on);
    replace_->setVisible(on);
    replaceAll_->setVisible(on);
    if (editor_ != nullptr && !isHidden()) {
        ShowResult();
    }
}

void NoteFindBar::Clear() {
    qCDebug(lcFind) << "clear";
    const QSignalBlocker blockPattern(pattern_);
    pattern_->setText(QString());
    replacement_->setText(QString());
    matches_.clear();
    current_.reset();
    status_ = lumos::FindStatus::ok;
    emptyMatches_ = false;
    hide();
    if (textEsc_ != nullptr) {
        textEsc_->setEnabled(false);
    }
}

void NoteFindBar::ShowResult() {
    lumos::qt::SourceEditor* edit = editor_->Editor();
    edit->set_marks(kMatchLayer, matches_, edit->style_table().find_hit);
    if (current_.has_value() && *current_ < matches_.size()) {
        edit->set_marks(kCurrentLayer, {matches_[*current_]}, edit->style_table().find_hit_current);
    } else {
        edit->set_marks(kCurrentLayer, {}, QTextCharFormat());
    }
    const bool writable = !editor_->IsReadOnly();
    replace_->setEnabled(writable && current_.has_value() && *current_ < matches_.size());
    replaceAll_->setEnabled(writable && !matches_.empty() && !emptyMatches_);
    if (status_ == lumos::FindStatus::invalid_pattern) {
        count_->setText(QStringLiteral("Not a valid pattern"));
    } else if (status_ == lumos::FindStatus::limit_hit) {
        count_->setText(QStringLiteral("Pattern too slow"));
    } else if (pattern_->text().isEmpty()) {
        count_->clear();
    } else if (matches_.empty()) {
        count_->setText(QStringLiteral("No matches"));
    } else if (current_.has_value()) {
        count_->setText(QStringLiteral("%1/%2").arg(*current_ + 1).arg(matches_.size()));
    } else {
        count_->setText(QStringLiteral("-/%1").arg(matches_.size()));
    }
}

}  
