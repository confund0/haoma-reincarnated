
#pragma once

#include <QAbstractListModel>
#include <QFont>
#include <QHash>
#include <QList>
#include <QRect>
#include <QSet>
#include <QString>
#include <QStyledItemDelegate>

#include "src/core/calls.h"
#include "src/core/store.h"
#include "src/ui/theme/roles.h"

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class ChatListModel final : public QAbstractListModel {
    Q_OBJECT

   public:
    ChatListModel(const ChatsPart* chats, const DraftsPart* drafts, QObject* parent = nullptr);

    void Follow();
    void FollowDrafts();
    [[nodiscard]] bool HasDraft(int row) const;
    void FollowCalls(const QHash<QString, calls::PeerCall>& calls);
    [[nodiscard]] const calls::PeerCall* Call(int row) const;
    [[nodiscard]] bool InCall(int row) const;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;

    [[nodiscard]] const ChatEntry& At(int row) const { return rows_.at(row); }

   private:
    const ChatsPart* chats_;
    const DraftsPart* drafts_;
    QList<ChatEntry> rows_;
    QSet<QString> drafted_;
    QHash<QString, calls::PeerCall> calls_;
};

class ChatRowDelegate final : public QStyledItemDelegate {
    Q_OBJECT

   public:
    explicit ChatRowDelegate(const ChatListModel* model, QObject* parent = nullptr);

    void SetTheme(const theme::Theme& theme) { theme_ = &theme; }
    struct NameMarks {
        bool inCall = false;
    };
    [[nodiscard]] static theme::Role NameRole(const ChatEntry& chat, NameMarks marks);
    [[nodiscard]] static QRect PhoneBox(const QRect& rect, const QFont& font, const ChatEntry& chat);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

   private:
    const ChatListModel* model_;
    const theme::Theme* theme_;
};

}  
