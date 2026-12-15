
#include "src/ui/notes/notes_tree_model.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMimeData>

#include <algorithm>
#include <utility>
#include <vector>

#include "src/core/events_map.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcTree, "haoma.notes.tree")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QLatin1StringView kKeyField{"key"};
constexpr QLatin1StringView kIdField{"id"};

}  

struct NotesTreeModel::Node {
    NotesRowKind rowKind = NotesRowKind::Item;
    NoteItem item;
    Node* up = nullptr;
    std::vector<std::unique_ptr<Node>> rows;
    QString root;
    bool draftBelow = false;
    bool open = false;
    bool modified = false;
    NotesMark mark = NotesMark::None;
};

NotesTreeModel::NotesTreeModel(NotesRoots roots, QObject* parent)
    : QAbstractItemModel(parent), roots_(std::move(roots)), root_(std::make_unique<Node>()) {}

NotesTreeModel::~NotesTreeModel() = default;

void NotesTreeModel::SetDropSink(DropSink sink) { dropSink_ = std::move(sink); }

QString NotesTreeModel::DisplayOf(const NoteItem& item) {
    switch (item.kind) {
        case NoteKind::Folder:
            return item.name.isEmpty() ? QStringLiteral("Untitled folder") : item.name;
        case NoteKind::Imported:
            return item.name;
        case NoteKind::Note:
            return item.title;
    }
    return item.title;
}

void NotesTreeModel::Follow(const NotesPart& part) {
    trashOld_ = part.trashOld;
    for (const NoteMove& move : part.moved) {
        if (const auto at = modified_.constFind(move.from); at != modified_.cend()) {
            const bool modified = at.value();
            modified_.erase(at);
            modified_.insert(move.to, modified);
        }
    }
    modified_.removeIf([&part](const auto& entry) { return !part.openNotes.contains(entry.key()); });
    if (part.treeRev != rev_) {
        const bool step = part.treeRev == rev_ + 1;
        if (!step && !part.moved.isEmpty()) {
            qCDebug(lcTree) << "tree-rev" << rev_ << "->" << part.treeRev << ":" << part.moved.size()
                            << "moves of another change not applied";
        }
        Sync(part, step);
        rev_ = part.treeRev;
        openKeys_ = part.openNotes.keys();
    } else if (const QList<QString> open = part.openNotes.keys(); open != openKeys_) {
        Sync(part, false);
        openKeys_ = open;
    }
    RepaintTrash();
}

void NotesTreeModel::Sync(const NotesPart& part, bool applyMoves) {
    Want want;
    NoteItem notesRoot;
    for (const NoteItem& item : part.items) {
        if (item.key == roots_.notes) {
            notesRoot = item;
        } else {
            want.insert(item.key, &item);
        }
    }
    const bool rootSortChanged = notesRoot.sortBy != notesRoot_.sortBy || notesRoot.order != notesRoot_.order;
    notesRoot_ = notesRoot;

    const QSet<const Node*> renamed = applyMoves ? Rename(part.moved, want) : QSet<const Node*>();
    InsertNew(part, want);
    MoveShown(part, want);
    RemoveLeft(want);
    if (imported_ != nullptr && imported_->rows.empty()) {
        qCDebug(lcTree) << "Imported is empty; its row goes";
        RemoveSubtree(imported_);
    }
    UpdateData(part, want, renamed, rootSortChanged);
    qCDebug(lcTree) << "tree-rev" << part.treeRev << ":" << byKey_.size() << "rows";
}

QSet<const NotesTreeModel::Node*> NotesTreeModel::Rename(const QList<NoteMove>& moved, const Want& want) {
    QList<std::pair<Node*, QString>> renames;
    for (const NoteMove& move : moved) {
        Node* node = byKey_.value(move.from);
        if (node != nullptr && want.contains(move.to)) {
            renames.emplaceBack(node, move.to);
        }
    }
    for (const auto& [node, to] : renames) {
        byKey_.remove(node->item.key);
    }
    QSet<const Node*> done;
    for (const auto& [node, to] : renames) {
        if (byKey_.contains(to)) {
            qCDebug(lcTree).noquote() << "rename" << node->item.key << "->" << to << ": the key is held; not renamed";
            byKey_.insert(node->item.key, node);
            continue;
        }
        qCDebug(lcTree).noquote() << "rename" << node->item.key << "->" << to;
        node->item.key = to;
        byKey_.insert(to, node);
        done.insert(node);
    }
    return done;
}

void NotesTreeModel::InsertNew(const NotesPart& part, const Want& want) {
    QStringList pending;
    for (const NoteItem& item : part.items) {
        if (want.contains(item.key) && !byKey_.contains(item.key)) {
            pending.append(item.key);
        }
    }
    bool progress = true;
    while (!pending.isEmpty() && progress) {
        progress = false;
        QStringList later;
        for (const QString& key : std::as_const(pending)) {
            const NoteItem& item = *want.value(key);
            Node* up = NodeFor(PlaceOf(item, want));
            if (up == nullptr) {
                later.append(key);
                continue;
            }
            auto node = std::make_unique<Node>();
            node->item = item;
            node->root = RootIn(want, key);
            node->rowKind = key == roots_.trash ? NotesRowKind::TrashEntry : NotesRowKind::Item;
            InsertRow(up, std::move(node));
            progress = true;
        }
        pending = later;
    }
    for (const QString& key : std::as_const(pending)) {
        qCDebug(lcTree).noquote() << "insert" << key << ": its parents never end in a row; shown at the top";
        auto node = std::make_unique<Node>();
        node->item = *want.value(key);
        InsertRow(root_.get(), std::move(node));
    }
}

void NotesTreeModel::MoveShown(const NotesPart& part, const Want& want) {
    constexpr int kPasses = 3;
    for (int pass = 0; pass < kPasses; ++pass) {
        QList<std::pair<Node*, Node*>> moves;
        for (const NoteItem& item : part.items) {
            Node* node = byKey_.value(item.key);
            if (node == nullptr || !want.contains(item.key)) {
                continue;
            }
            Node* to = NodeFor(PlaceOf(*want.value(item.key), want));
            if (to != nullptr && to != node->up) {
                moves.emplaceBack(node, to);
            }
        }
        if (moves.isEmpty()) {
            return;
        }
        bool progress = false;
        QStringList stuck;
        for (const auto& [node, to] : moves) {
            bool below = false;
            for (const Node* at = to; at != nullptr; at = at->up) {
                below = below || at == node;
            }
            if (below || !MoveRow(node, *to)) {
                stuck.append(node->item.key);
                continue;
            }
            progress = true;
        }
        if (!progress || pass + 1 == kPasses) {
            for (const QString& key : std::as_const(stuck)) {
                Node* node = byKey_.value(key);
                if (node == nullptr) {
                    qCDebug(lcTree).noquote() << "move" << key << ": left with the row above it";
                    continue;
                }
                qCDebug(lcTree).noquote() << "move" << key << ": cannot move; removed and inserted";
                RemoveSubtree(node);
            }
            InsertNew(part, want);
        }
    }
}

void NotesTreeModel::RemoveLeft(const Want& want) {
    QList<Node*> tops;
    for (Node* node : std::as_const(byKey_)) {
        if (want.contains(node->item.key)) {
            continue;
        }
        const Node* up = node->up;
        if (up == root_.get() || up->rowKind == NotesRowKind::ImportedEntry || want.contains(up->item.key)) {
            tops.append(node);
        }
    }
    const auto depth = [](const Node* node) {
        int steps = 0;
        for (const Node* at = node->up; at != nullptr; at = at->up) {
            ++steps;
        }
        return steps;
    };
    std::ranges::sort(tops, [this, &depth](const Node* a, const Node* b) {
        const int da = depth(a);
        const int db = depth(b);
        return da != db ? da > db : RowOf(a) > RowOf(b);
    });
    for (Node* node : std::as_const(tops)) {
        qCDebug(lcTree).noquote() << "remove" << node->item.key;
        RemoveSubtree(node);
    }
}

void NotesTreeModel::UpdateData(const NotesPart& part, const Want& want, const QSet<const Node*>& renamed,
                                 bool rootSortChanged) {
    QSet<QString> aboveDraft;
    trashEmpty_ = true;
    for (const NoteItem* item : std::as_const(want)) {
        const QString root = RootIn(want, item->key);
        if (item->state != NoteState::Gone && !item->parent.isEmpty() && root == roots_.trash) {
            trashEmpty_ = false;
        }
        const bool open = part.openNotes.contains(item->key);
        const bool hasUnsaved = open ? modified_.value(item->key, false) : item->draft;
        if (!hasUnsaved || item->kind == NoteKind::Folder || item->state == NoteState::Gone) {
            continue;
        }
        QString at = item->parent;
        for (qsizetype steps = 0; steps <= want.size(); ++steps) {
            const NoteItem* up = want.value(at);
            if (up == nullptr || up->parent.isEmpty()) {
                break;
            }
            if (up->kind == NoteKind::Folder) {
                aboveDraft.insert(at);
            }
            at = up->parent;
        }
    }
    QList<const Node*> changed;
    QList<const Node*> resorted;
    for (Node* node : std::as_const(byKey_)) {
        const NoteItem* next = want.value(node->item.key);
        if (next == nullptr) {
            continue;
        }
        bool differs = renamed.contains(node) || node->item != *next;
        if (node->item.sortBy != next->sortBy || node->item.order != next->order) {
            resorted.append(node);
        }
        node->item = *next;
        const QString root = RootIn(want, node->item.key);
        differs = differs || root != node->root;
        node->root = root;
        const bool draftBelow = aboveDraft.contains(node->item.key);
        differs = differs || draftBelow != node->draftBelow;
        node->draftBelow = draftBelow;
        node->open = part.openNotes.contains(node->item.key);
        node->modified = modified_.value(node->item.key, false);
        const NotesMark mark = MarkOf(*node);
        differs = differs || mark != node->mark;
        node->mark = mark;
        if (differs) {
            changed.append(node);
        }
    }
    for (const Node* node : std::as_const(changed)) {
        const QModelIndex at = IndexOfNode(node);
        emit dataChanged(at, at);
    }
    if (rootSortChanged) {
        resorted.append(root_.get());
    }
    for (const Node* folder : std::as_const(resorted)) {
        if (folder->rows.empty()) {
            continue;
        }
        const QModelIndex first = IndexOfNode(folder->rows.front().get());
        const QModelIndex last = IndexOfNode(folder->rows.back().get());
        emit dataChanged(first, last);
    }
    if (!changed.isEmpty() || !resorted.isEmpty()) {
        qCDebug(lcTree) << changed.size() << "rows changed;" << resorted.size() << "sorts changed";
    }
}

void NotesTreeModel::RepaintTrash() {
    Node* trash = byKey_.value(roots_.trash);
    if (trash == nullptr) {
        return;
    }
    const NotesMark mark = MarkOf(*trash);
    if (mark != trash->mark) {
        trash->mark = mark;
        const QModelIndex at = IndexOfNode(trash);
        emit dataChanged(at, at);
    }
}

void NotesTreeModel::SetNoteModified(const QString& key, bool modified) {
    modified_.insert(key, modified);
    Node* node = byKey_.value(key);
    if (node == nullptr || node->modified == modified) {
        return;
    }
    node->modified = modified;
    const NotesMark mark = MarkOf(*node);
    if (mark != node->mark) {
        node->mark = mark;
        const QModelIndex at = IndexOfNode(node);
        emit dataChanged(at, at);
    }
    RefreshDraftBelow();
}

void NotesTreeModel::RefreshDraftBelow() {
    QSet<QString> aboveDraft;
    for (Node* node : std::as_const(byKey_)) {
        if (node->item.kind == NoteKind::Folder || node->item.state == NoteState::Gone) {
            continue;
        }
        const bool hasUnsaved = node->open ? node->modified : node->item.draft;
        if (!hasUnsaved) {
            continue;
        }
        QString at = node->item.parent;
        for (qsizetype steps = 0; steps <= byKey_.size(); ++steps) {
            Node* up = byKey_.value(at);
            if (up == nullptr || up->item.parent.isEmpty()) {
                break;
            }
            if (up->item.kind == NoteKind::Folder) {
                aboveDraft.insert(at);
            }
            at = up->item.parent;
        }
    }
    for (Node* node : std::as_const(byKey_)) {
        if (node->item.kind != NoteKind::Folder) {
            continue;
        }
        const bool draftBelow = aboveDraft.contains(node->item.key);
        if (draftBelow == node->draftBelow) {
            continue;
        }
        node->draftBelow = draftBelow;
        node->mark = MarkOf(*node);
        const QModelIndex at = IndexOfNode(node);
        emit dataChanged(at, at);
    }
}

QString NotesTreeModel::RootIn(const Want& want, const QString& key) const {
    QString at = key;
    for (qsizetype steps = 0; steps <= want.size() + 1; ++steps) {
        if (at == roots_.notes) {
            return at;
        }
        const NoteItem* item = want.value(at);
        if (item == nullptr) {
            return {};
        }
        if (item->parent.isEmpty()) {
            return at;
        }
        at = item->parent;
    }
    return {};
}

NotesTreeModel::Place NotesTreeModel::PlaceOf(const NoteItem& item, const Want& want) const {
    if (item.parent.isEmpty()) {
        return {};
    }
    const QString root = RootIn(want, item.key);
    if (root.isEmpty()) {
        return {};
    }
    if (root == roots_.notes && item.kind == NoteKind::Imported) {
        const NoteItem* up = want.value(item.parent);
        if (up == nullptr || up->kind != NoteKind::Imported) {
            return {Place::At::Imported, {}};
        }
    }
    if (item.parent == roots_.notes) {
        return {};
    }
    return {Place::At::Under, item.parent};
}

NotesTreeModel::Node* NotesTreeModel::NodeFor(const Place& place) {
    switch (place.at) {
        case Place::At::Top:
            return root_.get();
        case Place::At::Imported:
            return EnsureImported();
        case Place::At::Under:
            return byKey_.value(place.key);
    }
    return root_.get();
}

NotesTreeModel::Node* NotesTreeModel::EnsureImported() {
    if (imported_ == nullptr) {
        auto node = std::make_unique<Node>();
        node->rowKind = NotesRowKind::ImportedEntry;
        imported_ = node.get();
        qCDebug(lcTree) << "Imported gets its row";
        InsertRow(root_.get(), std::move(node));
    }
    return imported_;
}

void NotesTreeModel::InsertRow(Node* up, std::unique_ptr<Node> node) {
    const int row = static_cast<int>(up->rows.size());
    beginInsertRows(IndexOfNode(up), row, row);
    node->up = up;
    if (node->rowKind != NotesRowKind::ImportedEntry) {
        qCDebug(lcTree).noquote() << "insert" << node->item.key;
        byKey_.insert(node->item.key, node.get());
    }
    up->rows.push_back(std::move(node));
    endInsertRows();
}

bool NotesTreeModel::MoveRow(Node* node, Node& to) {
    Node* from = node->up;
    const int row = RowOf(node);
    const int last = static_cast<int>(to.rows.size());
    if (!beginMoveRows(IndexOfNode(from), row, row, IndexOfNode(&to), last)) {
        return false;
    }
    const auto at = from->rows.begin() + row;
    std::unique_ptr<Node> taken = std::move(*at);
    from->rows.erase(at);
    taken->up = &to;
    to.rows.push_back(std::move(taken));
    endMoveRows();
    qCDebug(lcTree).noquote() << "move" << node->item.key;
    return true;
}

void NotesTreeModel::RemoveSubtree(Node* node) {
    Node* up = node->up;
    const int row = RowOf(node);
    beginRemoveRows(IndexOfNode(up), row, row);
    Forget(node);
    if (node == imported_) {
        imported_ = nullptr;
    }
    up->rows.erase(up->rows.begin() + row);
    endRemoveRows();
}

void NotesTreeModel::Forget(const Node* node) {
    if (node->rowKind != NotesRowKind::ImportedEntry && byKey_.value(node->item.key) == node) {
        byKey_.remove(node->item.key);
    }
    for (const auto& child : node->rows) {
        Forget(child.get());
    }
}

NotesMark NotesTreeModel::MarkOf(const Node& node) const {
    switch (node.rowKind) {
        case NotesRowKind::ImportedEntry:
            return NotesMark::None;
        case NotesRowKind::TrashEntry:
            if (trashOld_) {
                return NotesMark::Attention;
            }
            return trashEmpty_ ? NotesMark::Dim : NotesMark::None;
        case NotesRowKind::Item:
            break;
    }
    if (node.item.state == NoteState::Gone) {
        return NotesMark::Error;
    }
    const bool draft =
        node.item.kind != NoteKind::Folder && (node.open ? node.modified : node.item.draft);
    if (draft) {
        return NotesMark::Draft;
    }
    if (node.draftBelow) {
        return NotesMark::Attention;
    }
    return NotesMark::None;
}

bool NotesTreeModel::Draggable(const Node& node) const {
    const NoteItem& item = node.item;
    return node.rowKind == NotesRowKind::Item && node.root == roots_.notes && !item.parent.isEmpty() &&
           item.state != NoteState::Gone && (item.kind == NoteKind::Note || item.kind == NoteKind::Folder);
}

bool NotesTreeModel::Droppable(const Node& node) const {
    if (node.rowKind == NotesRowKind::TrashEntry) {
        return true;
    }
    return Draggable(node);
}

bool NotesTreeModel::Below(const QString& key, const Node& folder) const {
    QString at = key;
    for (qsizetype steps = 0; steps <= byKey_.size(); ++steps) {
        if (at == folder.item.key) {
            return true;
        }
        const Node* node = byKey_.value(at);
        if (node == nullptr || node->item.parent.isEmpty()) {
            return false;
        }
        at = node->item.parent;
    }
    return false;
}

QModelIndex NotesTreeModel::IndexOf(const QString& key) const {
    const Node* node = byKey_.value(key);
    return node == nullptr ? QModelIndex() : IndexOfNode(node);
}

NotesTreeModel::Sort NotesTreeModel::SortOf(const QModelIndex& parent) const {
    const Node* node = NodeOf(parent);
    const Sort byName{ToQString(disk::kSortName), ToQString(disk::kOrderAsc)};
    if (node == root_.get()) {
        return notesRoot_.sortBy.isEmpty() ? byName : Sort{notesRoot_.sortBy, notesRoot_.order};
    }
    if (node->rowKind == NotesRowKind::ImportedEntry || node->item.sortBy.isEmpty()) {
        return byName;
    }
    return {node->item.sortBy, node->item.order};
}

DropTarget NotesTreeModel::TargetFor(const QList<DragItem>& items, const QModelIndex& parent) const {
    if (items.isEmpty()) {
        return {NotesDrop::None, {}, QStringLiteral("no item of the app's own")};
    }
    const Node* at = NodeOf(parent);
    DropTarget target;
    if (at == root_.get()) {
        target = {NotesDrop::Move, roots_.notes, {}};
    } else if (at->rowKind == NotesRowKind::TrashEntry) {
        target = {NotesDrop::Trash, {}, {}};
    } else if (!Droppable(*at)) {
        return {NotesDrop::None, {}, QStringLiteral("no drop target")};
    } else if (at->item.kind == NoteKind::Folder) {
        target = {NotesDrop::Move, at->item.key, {}};
    } else {
        target = {NotesDrop::Move, at->item.parent, {}};
    }
    for (const DragItem& item : items) {
        const Node* node = byKey_.value(item.key);
        if (node == nullptr || node->item.id != item.id) {
            return {NotesDrop::None, {}, QStringLiteral("the dragged item changed")};
        }
        if (!Draggable(*node)) {
            return {NotesDrop::None, {}, QStringLiteral("the item is not dragged")};
        }
        if (target.action != NotesDrop::Move) {
            continue;
        }
        if (target.to == node->item.parent) {
            return {NotesDrop::None, {}, QStringLiteral("in that folder already")};
        }
        if (node->item.kind == NoteKind::Folder && Below(target.to, *node)) {
            return {NotesDrop::None, {}, QStringLiteral("into itself")};
        }
    }
    return target;
}

void NotesTreeModel::Drop(const QList<DragItem>& items, const QModelIndex& parent) const {
    const DropTarget target = TargetFor(items, parent);
    if (target.action == NotesDrop::None) {
        for (const DragItem& item : items) {
            qCDebug(lcTree).noquote() << "drop" << item.key << ": refused," << target.why;
        }
        return;
    }
    for (const DragItem& item : items) {
        qCDebug(lcTree).noquote() << "drop" << item.key << "->"
                                  << (target.action == NotesDrop::Trash ? QStringLiteral("trash") : target.to);
        if (dropSink_) {
            dropSink_(target, item);
        }
    }
}

QList<DragItem> NotesTreeModel::ReadDrag(const QMimeData* data) {
    if (data == nullptr || !data->hasFormat(kMimeType)) {
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(data->data(kMimeType));
    QList<DragItem> items;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject o = value.toObject();
        const QString key = o.value(kKeyField).toString();
        if (key.isEmpty()) {
            return {};
        }
        items.append(DragItem{key, o.value(kIdField).toString()});
    }
    return items;
}

QStringList NotesTreeModel::mimeTypes() const { return {QString(kMimeType)}; }

QMimeData* NotesTreeModel::mimeData(const QModelIndexList& indexes) const {
    QJsonArray list;
    for (const QModelIndex& index : indexes) {
        const Node* node = NodeOf(index);
        if (!index.isValid() || !Draggable(*node)) {
            qCDebug(lcTree) << "drag: a row that is not dragged; no drag";
            return nullptr;
        }
        list.append(QJsonObject{{kKeyField, node->item.key}, {kIdField, node->item.id}});
    }
    if (list.isEmpty()) {
        return nullptr;
    }
    auto* data = new QMimeData;
    data->setData(kMimeType, QJsonDocument(list).toJson(QJsonDocument::Compact));
    return data;
}

bool NotesTreeModel::canDropMimeData(const QMimeData* data, Qt::DropAction action, int  , int  ,
                                     const QModelIndex& parent) const {
    return action == Qt::MoveAction && TargetFor(ReadDrag(data), parent).action != NotesDrop::None;
}

bool NotesTreeModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int  , int  ,
                                  const QModelIndex& parent) {
    if (action == Qt::MoveAction) {
        Drop(ReadDrag(data), parent);
    }
    return false;
}

Qt::DropActions NotesTreeModel::supportedDragActions() const { return Qt::MoveAction; }

Qt::DropActions NotesTreeModel::supportedDropActions() const { return Qt::MoveAction; }

NotesTreeModel::Node* NotesTreeModel::NodeOf(const QModelIndex& index) const {
    return index.isValid() ? static_cast<Node*>(index.internalPointer()) : root_.get();
}

QModelIndex NotesTreeModel::IndexOfNode(const Node* node) const {
    if (node == root_.get()) {
        return {};
    }
    return createIndex(RowOf(node), 0, node);
}

int NotesTreeModel::RowOf(const Node* node) const {
    const auto& rows = node->up->rows;
    const auto found = std::ranges::find_if(rows, [node](const auto& row) { return row.get() == node; });
    return static_cast<int>(found - rows.begin());
}

QModelIndex NotesTreeModel::index(int row, int column, const QModelIndex& parent) const {
    const Node* up = NodeOf(parent);
    if (column != 0 || row < 0 || std::cmp_greater_equal(row, up->rows.size())) {
        return {};
    }
    return createIndex(row, 0, up->rows.at(static_cast<std::size_t>(row)).get());
}

QModelIndex NotesTreeModel::parent(const QModelIndex& child) const {
    if (!child.isValid()) {
        return {};
    }
    return IndexOfNode(NodeOf(child)->up);
}

int NotesTreeModel::rowCount(const QModelIndex& parent) const {
    if (parent.column() > 0) {
        return 0;
    }
    return static_cast<int>(NodeOf(parent)->rows.size());
}

int NotesTreeModel::columnCount(const QModelIndex&  ) const { return 1; }

QVariant NotesTreeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid()) {
        return {};
    }
    const Node& node = *NodeOf(index);
    const NoteItem& item = node.item;
    switch (role) {
        case Qt::DisplayRole:
            switch (node.rowKind) {
                case NotesRowKind::ImportedEntry:
                    return QStringLiteral("Imported");
                case NotesRowKind::TrashEntry:
                    return QStringLiteral("Trash");
                case NotesRowKind::Item:
                    return DisplayOf(item);
            }
            return {};
        case KeyRole:
            return item.key;
        case IdRole:
            return item.id;
        case RowKindRole:
            return static_cast<int>(node.rowKind);
        case KindRole:
            return static_cast<int>(item.kind);
        case StateRole:
            return static_cast<int>(item.state);
        case ContainerRole:
            return item.container || node.rowKind != NotesRowKind::Item;
        case InTrashRole:
            return node.root == roots_.trash && !item.parent.isEmpty();
        case InNotesRole:
            return node.root == roots_.notes && !item.parent.isEmpty();
        case MarkRole:
            return static_cast<int>(node.mark);
        case Qt::ToolTipRole:
            if (node.mark == NotesMark::Draft) {
                return QStringLiteral("Unsaved changes");
            }
            return {};
        case CreatedRole:
            return item.created;
        case ModifiedRole:
            return item.modified;
        case SizeRole:
            return item.size;
        case DraftRole:
            return item.draft;
        case OpensRole:
            return item.opens && node.rowKind == NotesRowKind::Item;
        default:
            return {};
    }
}

Qt::ItemFlags NotesTreeModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return Qt::ItemIsDropEnabled;
    }
    const Node& node = *NodeOf(index);
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (Draggable(node)) {
        flags |= Qt::ItemIsDragEnabled;
    }
    if (Droppable(node)) {
        flags |= Qt::ItemIsDropEnabled;
    }
    return flags;
}

}  
