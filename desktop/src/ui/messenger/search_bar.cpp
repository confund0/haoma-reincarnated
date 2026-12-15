
#include "src/ui/messenger/search_bar.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QStyle>
#include <QToolButton>

#include "src/core/chat_search.h"
#include "src/core/store.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcSearchBar, "haoma.messenger.search")

using theme::Role;

constexpr int kPadX = 8;
constexpr int kPadY = 6;
constexpr int kButton = 32;
constexpr int kSpacing = 2;

QToolButton* Button(const char* name, const QString& words, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setObjectName(QString::fromUtf8(name));
    button->setToolTip(words);
    button->setAccessibleName(words);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFixedSize(kButton, kButton);
    return button;
}

}  

SearchBar::SearchBar(QWidget* parent)
    : QWidget(parent),
      field_(new QLineEdit(this)),
      older_(Button("messengerSearchOlder", QStringLiteral("Older match"), this)),
      newer_(Button("messengerSearchNewer", QStringLiteral("Newer match"), this)),
      counter_(new QLabel(this)),
      close_(Button("messengerSearchClose", QStringLiteral("Close search"), this)),
      theme_(&theme::DefaultTheme()) {
    setObjectName(QStringLiteral("messengerSearchBar"));
    setAttribute(Qt::WA_StyledBackground);
    field_->setObjectName(QStringLiteral("messengerSearchField"));
    field_->setPlaceholderText(QStringLiteral("Search messages"));
    field_->setAccessibleName(QStringLiteral("Search messages"));
    field_->installEventFilter(this);
    connect(CopyRoute::Install(field_), &CopyRoute::Wanted, this, &SearchBar::CopyWanted);
    counter_->setObjectName(QStringLiteral("messengerSearchCounter"));

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(kPadX, kPadY, kPadX, kPadY);
    layout->setSpacing(kSpacing);
    layout->addWidget(field_, 1);
    layout->addWidget(older_);
    layout->addWidget(newer_);
    layout->addWidget(counter_);
    layout->addWidget(close_);

    connect(older_, &QToolButton::clicked, this, [this] { emit Searched(field_->text(), 1); });
    connect(newer_, &QToolButton::clicked, this, [this] { emit Searched(field_->text(), -1); });
    connect(close_, &QToolButton::clicked, this, &SearchBar::Closed);
    Paint();
}

void SearchBar::Follow(const ChatSearch& search) {
    counter_->setText(chat_search::Counter(search));
    const bool hasMatches = !search.matches.isEmpty();
    if (hasMatches != hasMatches_) {
        hasMatches_ = hasMatches;
        Paint();
    }
}

void SearchBar::Clear() { field_->clear(); }

void SearchBar::FocusField() {
    field_->setFocus(Qt::ShortcutFocusReason);
    field_->selectAll();
}

QString SearchBar::CounterText() const { return counter_->text(); }

void SearchBar::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    Paint();
}

void SearchBar::Paint() {
    const QColor arrows = theme::Color(*theme_, hasMatches_ ? Role::FgAccent : Role::FgSecondary);
    older_->setIcon(ToolbarIcon(ToolIcon::ArrowUp, arrows));
    newer_->setIcon(ToolbarIcon(ToolIcon::ArrowDown, arrows));
    close_->setIcon(ToolbarIcon(ToolIcon::Close, theme::Color(*theme_, Role::FgPrimary)));
    counter_->setProperty("matches", hasMatches_);
    counter_->style()->unpolish(counter_);
    counter_->style()->polish(counter_);
}

bool SearchBar::eventFilter(QObject* watched, QEvent* event) {
    const auto* key = watched == field_ ? dynamic_cast<const QKeyEvent*>(event) : nullptr;
    if (key == nullptr || event->type() != QEvent::KeyPress) {
        return QWidget::eventFilter(watched, event);
    }
    switch (key->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter: {
            const int delta = key->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1;
            qCDebug(lcSearchBar) << "enter, delta" << delta;
            emit Searched(field_->text(), delta);
            return true;
        }
        case Qt::Key_Escape:
            qCDebug(lcSearchBar) << "esc";
            emit Closed();
            return true;
        default:
            return QWidget::eventFilter(watched, event);
    }
}

}  
