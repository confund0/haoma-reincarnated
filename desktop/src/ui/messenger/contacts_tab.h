
#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QSet>
#include <QString>
#include <QStyledItemDelegate>
#include <QWidget>

#include <functional>
#include <string_view>

#include "src/core/store.h"
#include "src/ui/theme/roles.h"

class QLabel;
class QListView;
class QSplitter;
class QStackedWidget;

namespace haoma::desktop {

class ContactPage;
class InvitationsPart;
class LinkedDevicePart;

namespace theme {
struct Theme;
}

class ContactListModel final : public QAbstractListModel {
    Q_OBJECT

   public:
    explicit ContactListModel(const ContactsPart* contacts, QObject* parent = nullptr);

    void Follow();

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;

    [[nodiscard]] const PeerEntry& At(int row) const { return rows_.at(row); }
    [[nodiscard]] bool Fresh(int row) const { return contacts_->fresh.contains(rows_.at(row).id); }
    void FollowCalls(const QSet<QString>& inCall);
    [[nodiscard]] bool InCall(int row) const { return inCall_.contains(rows_.at(row).id); }

   private:
    const ContactsPart* contacts_;
    QList<PeerEntry> rows_;
    QSet<QString> inCall_;
};

class ContactRowDelegate final : public QStyledItemDelegate {
    Q_OBJECT

   public:
    explicit ContactRowDelegate(const ContactListModel* model, QObject* parent = nullptr);

    void SetTheme(const theme::Theme& theme) { theme_ = &theme; }
    struct NameMarks {
        bool fresh = false;
        bool inCall = false;
    };
    [[nodiscard]] static theme::Role NameRole(const PeerEntry& peer, NameMarks marks);
    [[nodiscard]] static QRect EditRect(const QRect& row, const QFont& font);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

   private:
    const ContactListModel* model_;
    const theme::Theme* theme_;
};

class ContactsTab final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;

    ContactsTab(const Store* store, Send send, QWidget* parent = nullptr);

    void SetTheme(const theme::Theme& theme);
    void Follow();
    void FollowCalls();
    void OpenPage(const QString& peerId);
    void ShowList();
    [[nodiscard]] ContactPage* ShownPage() const;
    [[nodiscard]] QListView* List() const { return list_; }
    [[nodiscard]] LinkedDevicePart* Part() const { return part_; }
    [[nodiscard]] InvitationsPart* Invitations() const { return invitations_; }

   signals:
    void ChatWanted(const QString& peerId);
    void ShownChanged();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void OpenChatAt(int row);
    void ShowMenu(int row, const QPoint& globalPos);

    const Store* store_;
    Send send_;
    QStackedWidget* stack_;
    QWidget* listPage_;
    QWidget* empty_;
    ContactListModel* model_;
    ContactRowDelegate* rows_;
    QListView* list_;
    QLabel* noPaired_;
    QSplitter* split_;
    InvitationsPart* invitations_;
    LinkedDevicePart* part_;
    ContactPage* page_;
};

}  
