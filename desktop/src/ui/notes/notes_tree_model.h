
#pragma once

#include <QAbstractItemModel>
#include <QHash>
#include <QLatin1StringView>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <memory>

#include "src/core/store.h"

class QMimeData;

namespace haoma::desktop {

struct NotesRoots {
    QString notes;
    QString trash;
};

enum class NotesRowKind : std::uint8_t {
    Item,           
    ImportedEntry,  
    TrashEntry,     
};

enum class NotesMark : std::uint8_t {
    None,
    Error,      
    Attention,  
    Draft,
    Dim,  
    HoldsSelection,
};

struct DragItem {
    QString key;
    QString id;

    bool operator==(const DragItem&) const = default;
};

enum class NotesDrop : std::uint8_t { None, Move, Trash };

struct DropTarget {
    NotesDrop action = NotesDrop::None;
    QString to;
    QString why;
};

class NotesTreeModel : public QAbstractItemModel {
    Q_OBJECT

   public:
    enum Role : std::uint16_t {
        KeyRole = Qt::UserRole + 1,
        IdRole,
        RowKindRole,
        KindRole,
        StateRole,
        ContainerRole,
        InTrashRole,
        InNotesRole,
        MarkRole,
        CreatedRole,
        ModifiedRole,
        SizeRole,
        DraftRole,
        OpensRole,  
    };

    static constexpr QLatin1StringView kMimeType{"application/x-haoma-notes-keys"};

    using DropSink = std::function<void(const DropTarget& target, const DragItem& item)>;

    struct Sort {
        QString by;
        QString order;
    };

    explicit NotesTreeModel(NotesRoots roots, QObject* parent = nullptr);
    ~NotesTreeModel() override;
    NotesTreeModel(const NotesTreeModel&) = delete;
    NotesTreeModel& operator=(const NotesTreeModel&) = delete;
    NotesTreeModel(NotesTreeModel&&) = delete;
    NotesTreeModel& operator=(NotesTreeModel&&) = delete;

    void Follow(const NotesPart& part);
    void SetNoteModified(const QString& key, bool modified);
    void SetDropSink(DropSink sink);

    [[nodiscard]] static QString DisplayOf(const NoteItem& item);

    [[nodiscard]] QModelIndex IndexOf(const QString& key) const;
    [[nodiscard]] Sort SortOf(const QModelIndex& parent) const;
    [[nodiscard]] bool TrashEmpty() const { return trashEmpty_; }
    [[nodiscard]] std::uint64_t Rev() const { return rev_; }

    [[nodiscard]] DropTarget TargetFor(const QList<DragItem>& items, const QModelIndex& parent) const;
    void Drop(const QList<DragItem>& items, const QModelIndex& parent) const;
    [[nodiscard]] static QList<DragItem> ReadDrag(const QMimeData* data);

    [[nodiscard]] QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    [[nodiscard]] QModelIndex parent(const QModelIndex& child) const override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override;
    [[nodiscard]] QStringList mimeTypes() const override;
    [[nodiscard]] QMimeData* mimeData(const QModelIndexList& indexes) const override;
    [[nodiscard]] bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                                       const QModelIndex& parent) const override;
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                      const QModelIndex& parent) override;
    [[nodiscard]] Qt::DropActions supportedDragActions() const override;
    [[nodiscard]] Qt::DropActions supportedDropActions() const override;

   private:
    struct Node;
    struct Place {
        enum class At : std::uint8_t { Top, Imported, Under };
        At at = At::Top;
        QString key;
    };
    using Want = QHash<QString, const NoteItem*>;

    void Sync(const NotesPart& part, bool applyMoves);
    QSet<const Node*> Rename(const QList<NoteMove>& moved, const Want& want);
    void InsertNew(const NotesPart& part, const Want& want);
    void MoveShown(const NotesPart& part, const Want& want);
    void RemoveLeft(const Want& want);
    void UpdateData(const NotesPart& part, const Want& want, const QSet<const Node*>& renamed, bool rootSortChanged);
    void RepaintTrash();
    void RefreshDraftBelow();

    [[nodiscard]] QString RootIn(const Want& want, const QString& key) const;
    [[nodiscard]] Place PlaceOf(const NoteItem& item, const Want& want) const;
    Node* NodeFor(const Place& place);
    Node* EnsureImported();
    void InsertRow(Node* up, std::unique_ptr<Node> node);
    bool MoveRow(Node* node, Node& to);
    void RemoveSubtree(Node* node);
    void Forget(const Node* node);
    [[nodiscard]] NotesMark MarkOf(const Node& node) const;
    [[nodiscard]] bool Draggable(const Node& node) const;
    [[nodiscard]] bool Droppable(const Node& node) const;
    [[nodiscard]] bool Below(const QString& key, const Node& folder) const;

    [[nodiscard]] Node* NodeOf(const QModelIndex& index) const;
    [[nodiscard]] QModelIndex IndexOfNode(const Node* node) const;
    [[nodiscard]] int RowOf(const Node* node) const;

    NotesRoots roots_;
    std::unique_ptr<Node> root_;
    QHash<QString, Node*> byKey_;
    Node* imported_ = nullptr;
    NoteItem notesRoot_;
    std::uint64_t rev_ = 0;
    QList<QString> openKeys_;
    QHash<QString, bool> modified_;
    bool trashOld_ = false;
    bool trashEmpty_ = true;
    DropSink dropSink_;
};

}  
