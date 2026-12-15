
#include "src/ui/messenger/contacts_tab.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QLoggingCategory>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QRectF>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <utility>

#include "src/core/calls.h"
#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/core/inherited.h"
#include "src/core/invitations.h"
#include "src/ui/messenger/chat_marks.h"
#include "src/ui/messenger/contact_page.h"
#include "src/ui/messenger/invitations_part.h"
#include "src/ui/messenger/linked_device_part.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcContacts, "haoma.messenger.contacts")

using theme::Role;

constexpr int kPadX = 12;
constexpr int kPadY = 10;
constexpr int kLineGap = 2;
constexpr int kArrowsGap = 10;
constexpr int kEditGap = 10;
constexpr int kEditPadX = 6;
constexpr double kSmallScale = 0.8;
constexpr int kItemMarginX = 6;
constexpr int kItemMarginY = 1;
constexpr double kItemRadius = 8.0;
constexpr std::chrono::seconds kClockTick{60};

QFont SmallFont(const QFont& base) {
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (base.pointSizeF() > 0) {
        font.setPointSizeF(base.pointSizeF() * kSmallScale);
    } else {
        font.setPixelSize(std::max(1, qRound(base.pixelSize() * kSmallScale)));
    }
    return font;
}

QFont EditFont(const QFont& base) {
    QFont font = base;
    font.setWeight(QFont::Medium);
    return font;
}

QString EditWord() { return QStringLiteral("Edit"); }

QJsonObject PeerArgs(const QString& peerId) { return {{QStringLiteral("peer_id"), peerId}}; }

}  

ContactListModel::ContactListModel(const ContactsPart* contacts, QObject* parent)
    : QAbstractListModel(parent), contacts_(contacts), rows_(contacts::ToDraw(contacts->rows)) {}

void ContactListModel::Follow() {
    const QList<PeerEntry> want = contacts::ToDraw(contacts_->rows);
    for (qsizetype row = rows_.size() - 1; row >= 0; --row) {
        if (std::ranges::find(want, rows_.at(row).id, &PeerEntry::id) == want.cend()) {
            const int at = static_cast<int>(row);
            beginRemoveRows({}, at, at);
            rows_.removeAt(row);
            endRemoveRows();
        }
    }
    for (qsizetype row = 0; row < want.size(); ++row) {
        const PeerEntry& next = want.at(row);
        const auto held = std::ranges::find(rows_.cbegin() + row, rows_.cend(), next.id, &PeerEntry::id);
        const int at = static_cast<int>(row);
        if (held == rows_.cend()) {
            beginInsertRows({}, at, at);
            rows_.insert(row, next);
            endInsertRows();
            continue;
        }
        const auto from = static_cast<int>(held - rows_.cbegin());
        if (from != at) {
            beginMoveRows({}, from, from, {}, at);
            rows_.move(from, row);
            endMoveRows();
        }
        if (rows_.at(row) != next) {
            rows_[row] = next;
            emit dataChanged(index(at), index(at));
        }
    }
}

void ContactListModel::FollowCalls(const QSet<QString>& inCall) {
    if (inCall == inCall_) {
        return;
    }
    for (qsizetype row = 0; row < rows_.size(); ++row) {
        const QString& peerId = rows_.at(row).id;
        if (inCall.contains(peerId) != inCall_.contains(peerId)) {
            const QModelIndex at = index(static_cast<int>(row));
            emit dataChanged(at, at);
        }
    }
    inCall_ = inCall;
}

int ContactListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant ContactListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rows_.size()) {
        return {};
    }
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
        return contacts::Name(rows_.at(index.row()));
    }
    return {};
}

ContactRowDelegate::ContactRowDelegate(const ContactListModel* model, QObject* parent)
    : QStyledItemDelegate(parent), model_(model), theme_(&theme::DefaultTheme()) {}

Role ContactRowDelegate::NameRole(const PeerEntry& peer, NameMarks marks) {
    if (marks.inCall) {
        return Role::CCallRed;
    }
    switch (contacts::NameTone(peer, marks.fresh)) {
        case contacts::Tone::Fresh:
            return Role::FgFresh;
        case contacts::Tone::Retired:
        case contacts::Tone::Unnamed:
            return Role::FgDim;
        case contacts::Tone::Unreachable:
            return Role::FgAttention;
        case contacts::Tone::Busy:
            return Role::CPresenceBusy;
        case contacts::Tone::Available:
            return Role::CPresenceAvailable;
        case contacts::Tone::Away:
            return Role::CPresenceAway;
        case contacts::Tone::Plain:
            break;
    }
    return Role::FgPrimary;
}

QRect ContactRowDelegate::EditRect(const QRect& row, const QFont& font) {
    const int width = QFontMetrics(EditFont(font)).horizontalAdvance(EditWord()) + (2 * kEditPadX);
    const QRect room = row.adjusted(kPadX, kPadY, -kPadX, -kPadY);
    return {room.right() - width + 1, room.top(), width, room.height()};
}

void ContactRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    QStyleOptionViewItem panel = option;
    initStyleOption(&panel, index);
    panel.text.clear();
    const QWidget* widget = panel.widget;
    const QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &panel, painter, widget);

    const PeerEntry& peer = model_->At(index.row());
    const theme::Theme& colours = *theme_;
    const bool retired = contacts::Retired(peer);
    const QFont name = chatmarks::NameFont(option.font, contacts::Unnamed(peer));
    const QFont small = SmallFont(option.font);
    const QFont edit = EditFont(option.font);
    const QFontMetrics nameMetrics(name);
    const QFontMetrics smallMetrics(small);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(theme::Color(colours, Role::Divider), 1));
    painter->drawLine(option.rect.bottomLeft(), option.rect.bottomRight());
    if (option.state.testFlag(QStyle::State_HasFocus)) {
        painter->setPen(QPen(theme::Color(colours, Role::FgLink), 1));
        painter->setBrush(Qt::NoBrush);
        const QRectF mark = QRectF(option.rect.adjusted(kItemMarginX, kItemMarginY, -kItemMarginX, -kItemMarginY))
                                .adjusted(0.5, 0.5, -0.5, -0.5);
        painter->drawRoundedRect(mark, kItemRadius, kItemRadius);
    }
    QRect room = option.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);

    chatmarks::PaintArrows(painter, QPointF(room.left(), room.center().y() + 1), peer.accepting, peer.sending,
                           colours);
    room.setLeft(room.left() + chatmarks::kArrowsWidth + kArrowsGap);

    const QRect editRect = EditRect(option.rect, option.font);
    painter->setFont(edit);
    painter->setPen(theme::Color(colours, retired ? Role::FgDim : Role::FgLink));
    painter->drawText(editRect, Qt::AlignCenter, EditWord());
    room.setRight(editRect.left() - kEditGap);

    const QString seen = contacts::SeenLine(peer, QDateTime::currentSecsSinceEpoch());
    const int height = nameMetrics.height() + (seen.isEmpty() ? 0 : kLineGap + smallMetrics.height());
    const int top = room.center().y() - (height / 2);
    const QRect nameLine(room.left(), top, room.width(), nameMetrics.height());
    const bool inCall = model_->InCall(index.row());
    const QColor nameColour =
        theme::Color(colours, NameRole(peer, {.fresh = model_->Fresh(index.row()), .inCall = inCall}));
    const int callRoom = inCall ? chatmarks::CallGlyphRoom(name) : 0;
    const QString label =
        nameMetrics.elidedText(contacts::Name(peer), Qt::ElideRight, std::max(0, nameLine.width() - callRoom));
    painter->setFont(name);
    painter->setPen(nameColour);
    painter->drawText(nameLine, Qt::AlignLeft | Qt::AlignVCenter, label);
    if (!seen.isEmpty()) {
        const QRect seenLine(room.left(), nameLine.bottom() + 1 + kLineGap, room.width(), smallMetrics.height());
        painter->setFont(small);
        painter->setPen(theme::Color(colours, Role::FgDim));
        painter->drawText(seenLine, Qt::AlignLeft | Qt::AlignVCenter,
                          smallMetrics.elidedText(seen, Qt::ElideRight, std::max(0, room.width() - callRoom)));
    }
    if (inCall) {
        chatmarks::PaintCallGlyph(painter, QPoint(room.right() + 1 - chatmarks::CallGlyphWidth(name), top + (height / 2)),
                                  name, nameColour, chatmarks::CallGlyph::Call);
    }
    painter->restore();
}

QSize ContactRowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex&  ) const {
    const int name = QFontMetrics(chatmarks::NameFont(option.font, false)).height();
    const int small = QFontMetrics(SmallFont(option.font)).height();
    return {option.rect.width(), (2 * kPadY) + name + kLineGap + small};
}

ContactsTab::ContactsTab(const Store* store, Send send, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      stack_(new QStackedWidget),
      listPage_(new QWidget),
      empty_(new QWidget),
      model_(new ContactListModel(&store->contacts, this)),
      rows_(new ContactRowDelegate(model_, this)),
      list_(new QListView),
      noPaired_(new QLabel),
      split_(new QSplitter),
      invitations_(new InvitationsPart(store, send_)),
      part_(new LinkedDevicePart(store, send_)),
      page_(new ContactPage(store, send_)) {
    setObjectName(QStringLiteral("messengerContacts"));
    stack_->setObjectName(QStringLiteral("contactsStack"));
    listPage_->setObjectName(QStringLiteral("contactsListPage"));

    auto* title = new QLabel(QStringLiteral("Contacts"));
    title->setObjectName(QStringLiteral("contactsTitle"));

    list_->setObjectName(QStringLiteral("contactsList"));
    list_->setModel(model_);
    list_->setItemDelegate(rows_);
    list_->setSelectionMode(QAbstractItemView::NoSelection);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setUniformItemSizes(true);
    list_->setMouseTracking(true);
    list_->setContextMenuPolicy(Qt::DefaultContextMenu);
    list_->installEventFilter(this);
    list_->viewport()->installEventFilter(this);

    empty_->setObjectName(QStringLiteral("contactsEmpty"));
    auto* emptyTitle = new QLabel(QStringLiteral("No contacts yet"));
    emptyTitle->setObjectName(QStringLiteral("contactsEmptyTitle"));
    emptyTitle->setAlignment(Qt::AlignCenter);
    auto* emptyHint = new QLabel(QStringLiteral("Pair a peer in the Add contact tab — paired contacts appear here."));
    emptyHint->setObjectName(QStringLiteral("contactsEmptyHint"));
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);
    auto* emptyLayout = new QVBoxLayout(empty_);
    emptyLayout->addStretch(1);
    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addWidget(emptyHint);
    emptyLayout->addStretch(1);

    noPaired_->setObjectName(QStringLiteral("contactsNoPaired"));
    noPaired_->setText(QString::fromUtf8(inherited::kNoPairedContacts));
    noPaired_->setAlignment(Qt::AlignLeft | Qt::AlignTop);

    auto* listPane = new QWidget;
    listPane->setObjectName(QStringLiteral("contactsListPane"));
    auto* paneLayout = new QVBoxLayout(listPane);
    paneLayout->setContentsMargins(0, 0, 0, 0);
    paneLayout->setSpacing(0);
    paneLayout->addWidget(noPaired_, 1);
    paneLayout->addWidget(list_, 1);
    paneLayout->addWidget(empty_, 1);
    paneLayout->addWidget(invitations_);
    split_->setObjectName(QStringLiteral("contactsSplit"));
    split_->setOrientation(Qt::Vertical);
    split_->setChildrenCollapsible(false);
    split_->addWidget(listPane);
    split_->addWidget(part_);
    split_->setStretchFactor(0, 1);
    split_->setStretchFactor(1, 1);

    auto* listLayout = new QVBoxLayout(listPage_);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(0);
    listLayout->addWidget(title);
    listLayout->addWidget(split_, 1);

    stack_->addWidget(listPage_);
    stack_->addWidget(page_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(stack_);

    connect(page_, &ContactPage::BackWanted, this, &ContactsTab::ShowList);
    connect(stack_, &QStackedWidget::currentChanged, this, &ContactsTab::ShownChanged);

    auto* clock = new QTimer(this);
    clock->setObjectName(QStringLiteral("contactsClock"));
    clock->setInterval(kClockTick);
    connect(clock, &QTimer::timeout, list_->viewport(), qOverload<>(&QWidget::update));
    connect(clock, &QTimer::timeout, this, &ContactsTab::Follow);
    clock->start();

    Follow();
    FollowCalls();
}

void ContactsTab::SetTheme(const theme::Theme& theme) {
    rows_->SetTheme(theme);
    part_->SetTheme(theme);
}

void ContactsTab::Follow() {
    model_->Follow();
    const int rows = model_->rowCount();
    const bool part = inherited::ShowPart(store_->contacts.inherited);
    const bool section = invitations::ShowSection(store_->invites.offered, QDateTime::currentSecsSinceEpoch());
    list_->setVisible(rows != 0);
    empty_->setVisible(rows == 0 && !part && !section);
    noPaired_->setVisible(rows == 0 && (part || section));
    invitations_->setVisible(section);
    invitations_->Follow();
    part_->setVisible(part);
    part_->Follow();
    list_->viewport()->update();
    if (stack_->currentWidget() == page_) {
        page_->Follow();
    }
    qCDebug(lcContacts) << "contact rows" << rows;
}

void ContactsTab::FollowCalls() { model_->FollowCalls(calls::InCallPeers(store_->calls)); }

void ContactsTab::OpenPage(const QString& peerId) {
    const auto found = std::ranges::find(store_->contacts.rows, peerId, &PeerEntry::id);
    if (found == store_->contacts.rows.end() || found->sibling) {
        qCDebug(lcContacts) << "page of peer" << peerId << ": not held; not shown";
        return;
    }
    const bool pageShown = stack_->currentWidget() == page_;
    stack_->setCurrentWidget(page_);
    page_->Show(peerId);
    if (pageShown) {
        emit ShownChanged();
    }
}

void ContactsTab::ShowList() {
    if (stack_->currentWidget() == listPage_) {
        return;
    }
    qCDebug(lcContacts) << "the list again";
    stack_->setCurrentWidget(listPage_);
    list_->setFocus();
}

ContactPage* ContactsTab::ShownPage() const { return stack_->currentWidget() == page_ ? page_ : nullptr; }

void ContactsTab::OpenChatAt(int row) {
    if (row < 0 || row >= model_->rowCount()) {
        return;
    }
    const PeerEntry& peer = model_->At(row);
    if (contacts::Retired(peer)) {
        qCDebug(lcContacts) << "chat of peer" << peer.id << ": retired; not opened";
        return;
    }
    const QString peerId = peer.id;
    send_(person_actions::kOpenContactChat, PeerArgs(peerId));
    emit ChatWanted(peerId);
}

void ContactsTab::ShowMenu(int row, const QPoint& globalPos) {
    if (row < 0 || row >= model_->rowCount()) {
        return;
    }
    const PeerEntry& peer = model_->At(row);
    const QString peerId = peer.id;
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("contactsMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction* chat = menu->addAction(QStringLiteral("Open chat"));
    chat->setEnabled(!contacts::Retired(peer));
    connect(chat, &QAction::triggered, this, [this, peerId] {
        const auto found = std::ranges::find(store_->contacts.rows, peerId, &PeerEntry::id);
        if (found == store_->contacts.rows.end() || contacts::Retired(*found)) {
            return;
        }
        send_(person_actions::kOpenContactChat, PeerArgs(peerId));
        emit ChatWanted(peerId);
    });
    QAction* edit = menu->addAction(QStringLiteral("Edit…"));
    connect(edit, &QAction::triggered, this, [this, peerId] { OpenPage(peerId); });
    qCDebug(lcContacts) << "menu of peer" << peerId << "shown";
    menu->popup(globalPos);
}

bool ContactsTab::eventFilter(QObject* watched, QEvent* event) {
    const auto* mouse = watched == list_->viewport() && event->type() == QEvent::MouseButtonRelease
                            ? dynamic_cast<const QMouseEvent*>(event)
                            : nullptr;
    if (mouse != nullptr) {
        const QPoint at = mouse->position().toPoint();
        const QModelIndex index = list_->indexAt(at);
        if (mouse->button() == Qt::LeftButton && index.isValid()) {
            if (ContactRowDelegate::EditRect(list_->visualRect(index), list_->font()).contains(at)) {
                OpenPage(model_->At(index.row()).id);
            } else {
                OpenChatAt(index.row());
            }
            return true;
        }
    }
    const auto* key =
        watched == list_ && event->type() == QEvent::KeyPress ? dynamic_cast<const QKeyEvent*>(event) : nullptr;
    if (key != nullptr && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
        key->modifiers() == Qt::NoModifier) {
        OpenChatAt(list_->currentIndex().row());
        return true;
    }
    const auto* menu =
        watched == list_ && event->type() == QEvent::ContextMenu ? dynamic_cast<const QContextMenuEvent*>(event) : nullptr;
    if (menu != nullptr) {
        const QModelIndex index = menu->reason() == QContextMenuEvent::Mouse
                                      ? list_->indexAt(list_->viewport()->mapFromGlobal(menu->globalPos()))
                                      : list_->currentIndex();
        if (index.isValid()) {
            ShowMenu(index.row(), menu->reason() == QContextMenuEvent::Mouse
                                      ? menu->globalPos()
                                      : list_->viewport()->mapToGlobal(list_->visualRect(index).center()));
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

}  
