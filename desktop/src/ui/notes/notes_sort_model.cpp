
#include "src/ui/notes/notes_sort_model.h"

#include <QString>

#include <cstdint>
#include <string_view>

#include "src/core/events_map.h"
#include "src/ui/notes/notes_tree_model.h"

namespace haoma::desktop {
namespace {

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

enum class Rank : std::uint8_t { Imported, Container, Other, Trash };

Rank RankOf(const QModelIndex& index) {
    const auto rowKind = static_cast<NotesRowKind>(index.data(NotesTreeModel::RowKindRole).toInt());
    switch (rowKind) {
        case NotesRowKind::ImportedEntry:
            return Rank::Imported;
        case NotesRowKind::TrashEntry:
            return Rank::Trash;
        case NotesRowKind::Item:
            break;
    }
    const auto kind = static_cast<NoteKind>(index.data(NotesTreeModel::KindRole).toInt());
    const bool container = index.data(NotesTreeModel::ContainerRole).toBool();
    return kind == NoteKind::Folder || container ? Rank::Container : Rank::Other;
}

int ByName(const QModelIndex& lhs, const QModelIndex& rhs) {
    return QString::localeAwareCompare(lhs.data(Qt::DisplayRole).toString(), rhs.data(Qt::DisplayRole).toString());
}

int ByField(const QString& sortBy, const QModelIndex& lhs, const QModelIndex& rhs) {
    if (sortBy == ToQString(disk::kSortName)) {
        return ByName(lhs, rhs);
    }
    if (sortBy == ToQString(disk::kSortSize)) {
        const qint64 l = lhs.data(NotesTreeModel::SizeRole).toLongLong();
        const qint64 r = rhs.data(NotesTreeModel::SizeRole).toLongLong();
        if (l == r) {
            return 0;
        }
        return l < r ? -1 : 1;
    }
    const int role =
        sortBy == ToQString(disk::kSortCreated) ? int{NotesTreeModel::CreatedRole} : int{NotesTreeModel::ModifiedRole};
    return QString::compare(lhs.data(role).toString(), rhs.data(role).toString());
}

}  

NotesSortModel::NotesSortModel(NotesTreeModel* source, QObject* parent)
    : QSortFilterProxyModel(parent), source_(source) {
    setSourceModel(source);
    setDynamicSortFilter(true);
    setRecursiveFilteringEnabled(true);
    sort(0, Qt::AscendingOrder);
}

void NotesSortModel::BeginSearchChange() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
}

void NotesSortModel::EndSearchChange() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    invalidateRowsFilter();
    QT_WARNING_POP
#endif
}

void NotesSortModel::SetSearchKeys(const QSet<QString>& keys) {
    BeginSearchChange();
    searching_ = true;
    searchKeys_ = keys;
    EndSearchChange();
}

void NotesSortModel::ClearSearch() {
    if (!searching_) {
        return;
    }
    BeginSearchChange();
    searching_ = false;
    searchKeys_.clear();
    EndSearchChange();
}

bool NotesSortModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const {
    if (!searching_) {
        return true;
    }
    const QModelIndex index = sourceModel()->index(sourceRow, 0, sourceParent);
    return searchKeys_.contains(index.data(NotesTreeModel::KeyRole).toString());
}

bool NotesSortModel::lessThan(const QModelIndex& lhs, const QModelIndex& rhs) const {
    const Rank l = RankOf(lhs);
    const Rank r = RankOf(rhs);
    if (l != r) {
        return l < r;
    }
    int order = 0;
    if (l == Rank::Container) {
        order = ByName(lhs, rhs);
    } else if (l == Rank::Other) {
        const NotesTreeModel::Sort sort = source_->SortOf(lhs.parent());
        order = ByField(sort.by, lhs, rhs);
        if (sort.order == ToQString(disk::kOrderDesc)) {
            order = -order;
        }
    }
    if (order != 0) {
        return order < 0;
    }
    return lhs.data(NotesTreeModel::KeyRole).toString() < rhs.data(NotesTreeModel::KeyRole).toString();
}

}  
