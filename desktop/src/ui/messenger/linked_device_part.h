
#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QWidget>

#include <functional>
#include <string_view>

#include "src/core/store.h"

class QLabel;
class QListView;
class QPushButton;
class QToolButton;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class InheritedListModel final : public QAbstractListModel {
    Q_OBJECT

   public:
    struct Shown {
        InheritedContact contact;
        PairState state = PairState::None;
        QStringList details;
        bool open = false;

        bool operator==(const Shown&) const = default;
    };

    explicit InheritedListModel(const InheritedPairing* pairing, QObject* parent = nullptr);

    void Follow(qint64 now);
    void Toggle(int row);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;

    [[nodiscard]] const Shown& At(int row) const { return rows_.at(row); }

   private:
    [[nodiscard]] QList<Shown> Want(qint64 now) const;

    const InheritedPairing* pairing_;
    QList<Shown> rows_;
};

class InheritedRowDelegate final : public QStyledItemDelegate {
    Q_OBJECT

   public:
    explicit InheritedRowDelegate(const InheritedListModel* model, QObject* parent = nullptr);

    void SetTheme(const theme::Theme& theme) { theme_ = &theme; }
    [[nodiscard]] static QString PairWord(const InheritedListModel::Shown& row);
    [[nodiscard]] static bool PairOn(const InheritedListModel::Shown& row);
    [[nodiscard]] static QRect PairRect(const QRect& row, const QFont& font, const QString& word);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    void Resized(const QModelIndex& index) { emit sizeHintChanged(index); }

   private:
    const InheritedListModel* model_;
    const theme::Theme* theme_;
};

class LinkedArrows final : public QWidget {
    Q_OBJECT

   public:
    explicit LinkedArrows(const Store* store, QWidget* parent = nullptr);
    void SetTheme(const theme::Theme& theme) { theme_ = &theme; }

   protected:
    void paintEvent(QPaintEvent* event) override;

   private:
    const Store* store_;
    const theme::Theme* theme_;
};

class LinkedDevicePart final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;
    static constexpr const char* kQuestionName = "linkedQuestion";

    LinkedDevicePart(const Store* store, Send send, QWidget* parent = nullptr);

    void SetTheme(const theme::Theme& theme);
    void Follow();
    [[nodiscard]] QListView* List() const { return list_; }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void PairAt(int row);
    void AskPairAll();
    void ShowMenu(int row, const QPoint& globalPos);

    const Store* store_;
    Send send_;
    InheritedListModel* model_;
    InheritedRowDelegate* rows_;
    LinkedArrows* arrows_;
    QToolButton* sync_;
    QLabel* failure_;
    QLabel* failureHint_;
    QPushButton* readAgain_;
    QListView* list_;
    QLabel* synchronized_;
    QPushButton* pairAll_;
    QPushButton* stop_;
    QLabel* note_;
};

}  
