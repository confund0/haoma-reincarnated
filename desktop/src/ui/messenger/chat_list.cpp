
#include "src/ui/messenger/chat_list.h"

#include <QApplication>
#include <QDateTime>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QIcon>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QRectF>
#include <QStyle>

#include <algorithm>

#include "src/core/chat_list.h"
#include "src/ui/messenger/chat_marks.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

using theme::Role;

constexpr int kPadX = 12;
constexpr int kPadY = 10;
constexpr int kLineGap = 2;
constexpr int kArrowsGap = 10;
constexpr int kMarkGap = 6;
constexpr int kBadgePadX = 8;
constexpr int kBadgePadY = 2;
constexpr int kBadgeGap = 8;
constexpr int kPhoneGap = 16;
constexpr int kPhonePadRight = 4;
constexpr double kSmallScale = 0.8;
constexpr int kItemMarginX = 6;
constexpr int kItemMarginY = 1;
constexpr double kItemRadius = 8.0;

QFont SmallFont(const QFont& base, bool medium) {
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (base.pointSizeF() > 0) {
        font.setPointSizeF(base.pointSizeF() * kSmallScale);
    } else {
        font.setPixelSize(std::max(1, qRound(base.pixelSize() * kSmallScale)));
    }
    font.setWeight(medium ? QFont::Medium : QFont::Normal);
    return font;
}

Role PhoneRole(const calls::PeerCall* call) {
    if (call == nullptr) {
        return Role::FgDim;
    }
    switch (call->mark) {
        case calls::CallMark::RingingIn:
            return Role::FgUnread;
        case calls::CallMark::RingingOut:
            return Role::FgCallPeer;
        case calls::CallMark::Accepted:
            break;
    }
    return Role::CCallRed;
}

}  

Role ChatRowDelegate::NameRole(const ChatEntry& chat, NameMarks marks) {
    if (marks.inCall) {
        return Role::CCallRed;
    }
    return chatmarks::ChattyRole(chat, chat.unreadCount > 0 ? Role::FgUnread : Role::FgPrimary);
}

QRect ChatRowDelegate::PhoneBox(const QRect& rect, const QFont& font, const ChatEntry& chat) {
    if (chat.kind != ChatKind::Direct) {
        return {};
    }
    const QRect room = rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);
    const QFont name = chatmarks::NameFont(font, false);
    const int width = chatmarks::CallGlyphWidth(name);
    const int height = QFontMetrics(name).height();
    return {room.right() + 1 - kPhonePadRight - width, room.center().y() - (height / 2), width, height};
}

ChatListModel::ChatListModel(const ChatsPart* chats, const DraftsPart* drafts, QObject* parent)
    : QAbstractListModel(parent), chats_(chats), drafts_(drafts) {
    rows_ = chatlist::Sorted(chats_->rows);
    FollowDrafts();
}

void ChatListModel::FollowDrafts() {
    QSet<QString> drafted;
    for (auto draft = drafts_->messages.cbegin(); draft != drafts_->messages.cend(); ++draft) {
        drafted.insert(draft.key());
    }
    if (drafted == drafted_) {
        return;
    }
    for (qsizetype row = 0; row < rows_.size(); ++row) {
        const QString& chatId = rows_.at(row).chatId;
        if (drafted.contains(chatId) != drafted_.contains(chatId)) {
            const QModelIndex at = index(static_cast<int>(row));
            emit dataChanged(at, at);
        }
    }
    drafted_ = drafted;
}

bool ChatListModel::HasDraft(int row) const { return drafts_->messages.contains(rows_.at(row).chatId); }

void ChatListModel::FollowCalls(const QHash<QString, calls::PeerCall>& calls) {
    if (calls == calls_) {
        return;
    }
    for (qsizetype row = 0; row < rows_.size(); ++row) {
        const QString& peerId = rows_.at(row).peerId;
        const auto now = calls.constFind(peerId);
        const auto was = calls_.constFind(peerId);
        const bool nowHeld = now != calls.cend();
        const bool wasHeld = was != calls_.cend();
        if (nowHeld != wasHeld || (nowHeld && now->mark != was->mark)) {
            const QModelIndex at = index(static_cast<int>(row));
            emit dataChanged(at, at);
        }
    }
    calls_ = calls;
}

const calls::PeerCall* ChatListModel::Call(int row) const {
    const auto found = calls_.constFind(rows_.at(row).peerId);
    return found == calls_.cend() ? nullptr : &*found;
}

bool ChatListModel::InCall(int row) const {
    const calls::PeerCall* call = Call(row);
    return call != nullptr && call->mark == calls::CallMark::Accepted;
}

void ChatListModel::Follow() {
    const QList<ChatEntry> want = chatlist::Sorted(chats_->rows);
    for (qsizetype row = rows_.size() - 1; row >= 0; --row) {
        if (std::ranges::find(want, rows_.at(row).chatId, &ChatEntry::chatId) == want.cend()) {
            const int at = static_cast<int>(row);
            beginRemoveRows({}, at, at);
            rows_.removeAt(row);
            endRemoveRows();
        }
    }
    for (qsizetype row = 0; row < want.size(); ++row) {
        const ChatEntry& next = want.at(row);
        const auto held = std::ranges::find(rows_.cbegin() + row, rows_.cend(), next.chatId, &ChatEntry::chatId);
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

int ChatListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant ChatListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rows_.size()) {
        return {};
    }
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
        return chatlist::Label(rows_.at(index.row()));
    }
    return {};
}

ChatRowDelegate::ChatRowDelegate(const ChatListModel* model, QObject* parent)
    : QStyledItemDelegate(parent), model_(model), theme_(&theme::DefaultTheme()) {}

void ChatRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    QStyleOptionViewItem panel = option;
    initStyleOption(&panel, index);
    panel.text.clear();
    const QWidget* widget = panel.widget;
    const QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &panel, painter, widget);

    const ChatEntry& chat = model_->At(index.row());
    const theme::Theme& colours = *theme_;
    const bool unread = chat.unreadCount > 0;
    const QFont name = chatmarks::NameFont(option.font, chatlist::LabelIsAnId(chat));
    const QFont time = SmallFont(option.font, false);
    const QFont badge = SmallFont(option.font, true);
    const QFontMetrics nameMetrics(name);
    const QFontMetrics timeMetrics(time);
    const QFontMetrics badgeMetrics(badge);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (option.state.testFlag(QStyle::State_HasFocus)) {
        painter->setPen(QPen(theme::Color(colours, Role::FgLink), 1));
        painter->setBrush(Qt::NoBrush);
        const QRectF mark = QRectF(option.rect.adjusted(kItemMarginX, kItemMarginY, -kItemMarginX, -kItemMarginY))
                                .adjusted(0.5, 0.5, -0.5, -0.5);
        painter->drawRoundedRect(mark, kItemRadius, kItemRadius);
    }
    QRect room = option.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);

    chatmarks::PaintArrows(painter, QPointF(room.left(), room.center().y() + 1), chat, colours);
    room.setLeft(room.left() + chatmarks::kArrowsWidth + kArrowsGap);

    const calls::PeerCall* call = model_->Call(index.row());
    const QRect phone = PhoneBox(option.rect, option.font, chat);
    if (phone.isValid()) {
        chatmarks::CallGlyph glyph = chatmarks::CallGlyph::Idle;
        if (call != nullptr) {
            glyph = call->video ? chatmarks::CallGlyph::Video : chatmarks::CallGlyph::Call;
        }
        chatmarks::PaintCallGlyph(painter, QPoint(phone.left(), phone.center().y()), name,
                                  theme::Color(colours, PhoneRole(call)), glyph);
        room.setRight(phone.left() - kPhoneGap);
    }

    if (unread) {
        const QString count = QString::number(chat.unreadCount);
        const int width =
            std::max(badgeMetrics.horizontalAdvance(count), badgeMetrics.horizontalAdvance(QStringLiteral("88"))) +
            (2 * kBadgePadX);
        const int height = badgeMetrics.height() + (2 * kBadgePadY);
        const QRect pill(room.right() - width + 1, room.center().y() - (height / 2), width, height);
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme::Color(colours, Role::BgUnreadCount));
        const qreal round = qreal(height) / 2;
        painter->drawRoundedRect(pill, round, round);
        painter->setFont(badge);
        painter->setPen(theme::Color(colours, Role::FgUnread));
        painter->drawText(pill, Qt::AlignCenter, count);
        room.setRight(pill.left() - kBadgeGap);
    }

    const QRect nameRoom = room;
    const bool inCall = model_->InCall(index.row());
    const QColor nameColour = theme::Color(colours, NameRole(chat, {.inCall = inCall}));
    const bool drafted = model_->HasDraft(index.row());
    const int markSize = nameMetrics.ascent();
    const int markRoom = (drafted ? kMarkGap + markSize : 0) + (chat.notificationsMuted ? kMarkGap + markSize : 0);
    const QString label =
        nameMetrics.elidedText(chatlist::Label(chat), Qt::ElideRight, std::max(0, nameRoom.width() - markRoom));
    const QRect nameLine(nameRoom.left(), nameRoom.top(), nameRoom.width(), nameMetrics.height());
    painter->setFont(name);
    painter->setPen(nameColour);
    painter->drawText(nameLine, Qt::AlignLeft | Qt::AlignVCenter, label);
    int left = nameRoom.left() + nameMetrics.horizontalAdvance(label);
    if (drafted) {
        left += kMarkGap;
        const QRect mark(left, nameLine.center().y() - (markSize / 2), markSize, markSize);
        ToolbarIcon(ToolIcon::Pencil, theme::Color(colours, Role::FgSecondary)).paint(painter, mark);
        left += markSize;
    }
    if (chat.notificationsMuted) {
        left += kMarkGap;
        const QRect mark(left, nameLine.center().y() - (markSize / 2), markSize, markSize);
        ToolbarIcon(ToolIcon::BellOff, theme::Color(colours, Role::FgDim)).paint(painter, mark);
    }

    const QString when = chatlist::RelativeTime(QDateTime::currentSecsSinceEpoch(), chat.lastActivityAt);
    const QRect timeLine(room.left(), nameLine.bottom() + 1 + kLineGap, room.width(), timeMetrics.height());
    painter->setFont(time);
    painter->setPen(theme::Color(colours, Role::FgSecondary));
    painter->drawText(timeLine, Qt::AlignLeft | Qt::AlignVCenter, when);
    painter->restore();
}

QSize ChatRowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex&  ) const {
    const int name = QFontMetrics(chatmarks::NameFont(option.font, false)).height();
    const int time = QFontMetrics(SmallFont(option.font, false)).height();
    return {option.rect.width(), (2 * kPadY) + name + kLineGap + time};
}

}  
