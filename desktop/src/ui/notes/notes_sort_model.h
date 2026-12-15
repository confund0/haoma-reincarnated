
#pragma once

#include <QSet>
#include <QSortFilterProxyModel>
#include <QString>

namespace haoma::desktop {

class NotesTreeModel;

class NotesSortModel : public QSortFilterProxyModel {
    Q_OBJECT

   public:
    explicit NotesSortModel(NotesTreeModel* source, QObject* parent = nullptr);

    void SetSearchKeys(const QSet<QString>& keys);
    void ClearSearch();
    [[nodiscard]] bool IsSearching() const { return searching_; }

   protected:
    [[nodiscard]] bool lessThan(const QModelIndex& lhs, const QModelIndex& rhs) const override;
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

   private:
    void BeginSearchChange();
    void EndSearchChange();

    NotesTreeModel* source_;
    bool searching_ = false;
    QSet<QString> searchKeys_;
};

}  
