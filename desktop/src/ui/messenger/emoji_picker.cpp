
#include "src/ui/messenger/emoji_picker.h"

#include <QAbstractListModel>
#include <QApplication>
#include <QButtonGroup>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QScreen>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <string_view>

#include "src/core/emoji_table.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcEmoji, "haoma.messenger.emoji")

using theme::Role;

constexpr double kEmojiScale = 1.6;
constexpr double kCellScale = 1.5;
constexpr int kRadius = 12;
constexpr int kMargin = 8;
constexpr int kAbove = 4;
constexpr int kCellInset = 1;
constexpr int kCellRadius = 6;
constexpr int kRecentButton = 0;
constexpr const char* kIconProperty = "emoji";

QString Utf8(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QFont EmojiFont(int pixels) {
    QFont font;
    font.setFamilies({QStringLiteral("Noto Color Emoji")});
    font.setPixelSize(std::max(1, pixels));
    return font;
}

}  

class EmojiGridModel final : public QAbstractListModel {
   public:
    using QAbstractListModel::QAbstractListModel;

    void SetRows(QList<const emoji::Emoji*> rows) {
        beginResetModel();
        rows_ = std::move(rows);
        endResetModel();
    }

    [[nodiscard]] const emoji::Emoji* RowAt(int row) const {
        return row >= 0 && row < rows_.size() ? rows_.at(row) : nullptr;
    }

    [[nodiscard]] int rowCount(const QModelIndex& parent) const override {
        return parent.isValid() ? 0 : static_cast<int>(rows_.size());
    }

    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override {
        const emoji::Emoji* row = RowAt(index.row());
        if (row == nullptr) {
            return {};
        }
        switch (role) {
            case Qt::DisplayRole:
                return Utf8(row->glyph);
            case Qt::ToolTipRole:
            case Qt::AccessibleTextRole:
                return row->faces.empty() ? Utf8(row->words)
                                          : Utf8(row->words) + QLatin1Char(' ') + Utf8(row->faces);
            default:
                return {};
        }
    }

   private:
    QList<const emoji::Emoji*> rows_;
};

class EmojiCellDelegate final : public QStyledItemDelegate {
   public:
    explicit EmojiCellDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

    void SetTheme(const theme::Theme* theme) { theme_ = theme; }

    void SetSizes(const QFont& font, int cell) {
        font_ = font;
        cell_ = cell;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect rect = option.rect.adjusted(kCellInset, kCellInset, -kCellInset, -kCellInset);
        const bool current = option.state.testFlag(QStyle::State_Selected);
        if (current || option.state.testFlag(QStyle::State_MouseOver)) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(theme::Color(*theme_, current ? Role::SelBg : Role::BgHover));
            painter->drawRoundedRect(rect, kCellRadius, kCellRadius);
        }
        painter->setPen(theme::Color(*theme_, Role::FgPrimary));
        painter->setFont(font_);
        painter->drawText(rect, Qt::AlignCenter, index.data(Qt::DisplayRole).toString());
        painter->restore();
    }

    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem&  , const QModelIndex&  ) const override {
        return {cell_, cell_};
    }

   private:
    const theme::Theme* theme_ = &theme::DefaultTheme();
    QFont font_;
    int cell_ = 1;
};

EmojiPicker::EmojiPicker(QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint),
      search_(new QLineEdit),
      categories_(new QButtonGroup(this)),
      grid_(new QListView),
      none_(new QLabel),
      stack_(new QStackedWidget),
      model_(new EmojiGridModel(this)),
      delegate_(new EmojiCellDelegate(this)),
      theme_(&theme::DefaultTheme()) {
    setObjectName(QStringLiteral("messengerEmojiPicker"));
    setAttribute(Qt::WA_TranslucentBackground);

    search_->setObjectName(QStringLiteral("messengerEmojiSearch"));
    search_->setPlaceholderText(QStringLiteral("Search emoji"));
    search_->setAccessibleName(QStringLiteral("Search emoji"));
    search_->setClearButtonEnabled(true);
    search_->installEventFilter(this);
    connect(CopyRoute::Install(search_), &CopyRoute::Wanted, this, &EmojiPicker::CopyWanted);

    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(0);
    const auto addButton = [this, buttons](const QString& icon, const QString& name) {
        auto* button = new QToolButton;
        button->setObjectName(QStringLiteral("messengerEmojiCategory"));
        button->setProperty(kIconProperty, icon);
        button->setToolTip(name);
        button->setAccessibleName(name);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        categories_->addButton(button, static_cast<int>(categories_->buttons().size()));
        buttons->addWidget(button);
    };
    addButton(Utf8(emoji::kRecentIcon), QStringLiteral("Recent"));
    for (const emoji::Category& category : emoji::Categories()) {
        addButton(Utf8(category.icon), Utf8(category.name));
    }
    categories_->setExclusive(true);

    grid_->setObjectName(QStringLiteral("messengerEmojiGrid"));
    grid_->setAccessibleName(QStringLiteral("Emoji"));
    grid_->setViewMode(QListView::IconMode);
    grid_->setFlow(QListView::LeftToRight);
    grid_->setWrapping(true);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setMovement(QListView::Static);
    grid_->setUniformItemSizes(true);
    grid_->setSelectionMode(QAbstractItemView::SingleSelection);
    grid_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid_->setFrameShape(QFrame::NoFrame);
    grid_->setSpacing(0);
    grid_->setMouseTracking(true);
    grid_->setModel(model_);
    grid_->setItemDelegate(delegate_);
    grid_->installEventFilter(this);

    none_->setObjectName(QStringLiteral("messengerEmojiNone"));
    none_->setAlignment(Qt::AlignCenter);
    stack_->addWidget(grid_);
    stack_->addWidget(none_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(kMargin / 2);
    layout->addWidget(search_);
    layout->addLayout(buttons);
    layout->addWidget(stack_);

    connect(categories_, &QButtonGroup::idClicked, this, [this](int button) {
        search_->clear();
        ShowCategory(button);
    });
    connect(search_, &QLineEdit::textChanged, this, &EmojiPicker::FollowSearch);
    connect(grid_, &QListView::clicked, this, &EmojiPicker::Pick);
}

void EmojiPicker::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    delegate_->SetTheme(theme_);
    update();
}

void EmojiPicker::Open(const QWidget* opener, QRect anchor, int maxHeight) {
    opener_ = opener;
    search_->clear();
    ShowCategory(recent_.isEmpty() ? kRecentButton + 1 : kRecentButton);
    Fit(maxHeight);
    QPoint place(anchor.left(), anchor.top() - kAbove - height());
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        const QScreen* at = QGuiApplication::screenAt(anchor.topLeft());
        const QRect screen = (at != nullptr ? at : this->screen())->availableGeometry();
        place.setX(std::max(screen.left(), std::min(place.x(), screen.right() + 1 - width())));
        if (place.y() < screen.top()) {
            place.setY(std::min(anchor.bottom() + 1 + kAbove, screen.bottom() + 1 - height()));
        }
        place.setY(std::max(screen.top(), place.y()));
    }
    move(place);
    show();
    grid_->setFocus();
    qCDebug(lcEmoji) << "picker opened, recent" << recent_.size();
}

bool EmojiPicker::eventFilter(QObject* watched, QEvent* event) {
    if (watched != grid_ && watched != search_) {
        return QWidget::eventFilter(watched, event);
    }
    if (watched == grid_ && event->type() == QEvent::InputMethod) {
        QApplication::sendEvent(search_, event);
        return true;
    }
    auto* key = event->type() == QEvent::KeyPress ? dynamic_cast<QKeyEvent*>(event) : nullptr;
    if (key == nullptr) {
        return QWidget::eventFilter(watched, event);
    }
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
        if (watched == search_ && search_->text().trimmed().isEmpty()) {
            return true;
        }
        Pick(grid_->currentIndex());
        return true;
    }
    if (watched == search_) {
        if (key->key() == Qt::Key_Down && grid_->isVisible()) {
            grid_->setFocus();
            return true;
        }
        return QWidget::eventFilter(watched, event);
    }
    const QString text = key->text();
    const bool blankStart = search_->text().isEmpty() && text.trimmed().isEmpty();
    const bool typed = !text.isEmpty() && QChar::isPrint(text.toUcs4().value(0)) && !blankStart;
    if (typed || key->key() == Qt::Key_Backspace) {
        QApplication::sendEvent(search_, key);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void EmojiPicker::mousePressEvent(QMouseEvent* event) {
    if (opener_ != nullptr && !rect().contains(event->position().toPoint())) {
        const QRect opener(opener_->mapToGlobal(QPoint(0, 0)), opener_->size());
        if (opener.contains(event->globalPosition().toPoint())) {
            setAttribute(Qt::WA_NoMouseReplay);
        }
    }
    QWidget::mousePressEvent(event);
}

void EmojiPicker::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgBar));
    constexpr double kHalfPen = 0.5;
    painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kRadius, kRadius);
}

void EmojiPicker::ShowCategory(int button) {
    category_ = button;
    if (button == kRecentButton) {
        model_->SetRows(recent_);
        none_->setText(QStringLiteral("No recent emoji"));
    } else {
        const emoji::Category& category = emoji::Categories()[static_cast<std::size_t>(button - 1)];
        QList<const emoji::Emoji*> rows;
        rows.reserve(static_cast<qsizetype>(category.rows.size()));
        for (const emoji::Emoji& row : category.rows) {
            rows.append(&row);
        }
        model_->SetRows(std::move(rows));
    }
    categories_->button(button)->setChecked(true);
    SetCurrent(0);
    grid_->scrollToTop();
    qCDebug(lcEmoji) << "category" << button;
}

void EmojiPicker::FollowSearch(const QString& text) {
    if (text.trimmed().isEmpty()) {
        ShowCategory(category_);
        return;
    }
    if (QAbstractButton* checked = categories_->checkedButton(); checked != nullptr) {
        categories_->setExclusive(false);
        checked->setChecked(false);
        categories_->setExclusive(true);
    }
    model_->SetRows(emoji::Search(text));
    none_->setText(QStringLiteral("No emoji found"));
    SetCurrent(0);
    grid_->scrollToTop();
    qCDebug(lcEmoji) << "search found" << model_->rowCount({});
}

void EmojiPicker::SetCurrent(int row) {
    const bool any = model_->rowCount({}) > 0;
    if (!any && grid_->hasFocus()) {
        search_->setFocus();
    }
    stack_->setCurrentWidget(any ? static_cast<QWidget*>(grid_) : none_);
    if (any) {
        grid_->setCurrentIndex(model_->index(row));
    }
}

void EmojiPicker::Pick(const QModelIndex& index) {
    const emoji::Emoji* row = model_->RowAt(index.row());
    if (!index.isValid() || row == nullptr) {
        qCDebug(lcEmoji) << "pick with no cell";
        return;
    }
    recent_.removeAll(row);
    recent_.prepend(row);
    while (recent_.size() > kRecentMax) {
        recent_.removeLast();
    }
    qCDebug(lcEmoji) << "emoji picked";
    emit Picked(Utf8(row->glyph));
    close();
}

void EmojiPicker::Fit(int maxHeight) {
    ensurePolished();
    const int line = qCeil(QFontMetricsF(font()).height());
    const QRect screen = parentWidget()->screen()->availableGeometry();
    const int largest = std::min(screen.width() / (kColumns + 2), screen.height() / (kMinRows + 3));
    const int cell = std::min(qRound(qRound(line * kEmojiScale) * kCellScale), largest);
    const int glyph = qRound(cell / kCellScale);
    delegate_->SetSizes(EmojiFont(glyph), cell);
    grid_->setGridSize(QSize(cell, cell));
    QScrollBar* bar = grid_->verticalScrollBar();
    const int scrollBar = bar->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, bar);
    const int width = (EmojiPicker::kColumns * cell) + scrollBar + 1;
    const auto buttons = categories_->buttons();
    const int button = width / static_cast<int>(buttons.size());
    const double ratio = parentWidget()->devicePixelRatioF();
    for (QAbstractButton* each : buttons) {
        QPixmap icon(QSize(glyph, glyph) * ratio);
        icon.setDevicePixelRatio(ratio);
        icon.fill(Qt::transparent);
        {
            QPainter painter(&icon);
            painter.setFont(EmojiFont(glyph));
            painter.drawText(QRect(0, 0, glyph, glyph), Qt::AlignCenter, each->property(kIconProperty).toString());
        }
        each->setIcon(QIcon(icon));
        each->setIconSize(QSize(glyph, glyph));
        each->setFixedSize(button, cell);
    }
    stack_->setFixedSize(width, cell);
    const int above = sizeHint().height() - cell;
    const int rows = std::max(kMinRows, (maxHeight - above) / cell);
    stack_->setFixedSize(width, rows * cell);
    adjustSize();
    setFixedSize(sizeHint());
    qCDebug(lcEmoji) << "grid rows" << rows << "for height" << maxHeight;
}

}  
