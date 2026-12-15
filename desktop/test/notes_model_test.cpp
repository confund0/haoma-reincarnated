
#include <QtTest/QtTest>

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QItemSelectionModel>
#include <QLoggingCategory>
#include <QMimeData>
#include <QSignalSpy>

#include <algorithm>
#include <memory>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/ui/notes/notes_sort_model.h"
#include "src/ui/notes/notes_tree_model.h"
#include "test/notes_ui_rig.h"

namespace {

using namespace notes_rig;
using em::NotesTreeModel;

constexpr int kTtlDays = 30;
constexpr qsizetype kWidgetFiles = 23;

constexpr QLatin1StringView kF1{"notes/f1"};
constexpr QLatin1StringView kF2{"notes/f2"};
constexpr QLatin1StringView kN1{"notes/f1/n1.md"};
constexpr QLatin1StringView kN2{"notes/f1/n2.md"};
constexpr QLatin1StringView kN3{"notes/n3.md"};

QJsonObject F1() { return Folder({.key = kF1, .parent = kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}); }
QJsonObject F2() { return Folder({.key = kF2, .parent = kNotes, .id = QStringLiteral("f2"), .name = QStringLiteral("Beta")}); }
QJsonObject N1() { return Note({.key = kN1, .parent = kF1, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}); }
QJsonObject N2() { return Note({.key = kN2, .parent = kF1, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")}); }
QJsonObject N3() { return Note({.key = kN3, .parent = kNotes, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}); }

QJsonArray Base() { return WithRoots({F1(), N1(), N2(), F2(), N3()}); }

QJsonArray Without(const QJsonArray& items, const QString& key) {
    QJsonArray out;
    for (const QJsonValue& item : items) {
        if (item.toObject().value(QStringLiteral("key")).toString() != key) {
            out.append(item);
        }
    }
    return out;
}

QJsonArray With(QJsonArray items, const QJsonObject& item) {
    items.append(item);
    return items;
}

QString KeyOf(const QModelIndex& index) { return index.data(NotesTreeModel::KeyRole).toString(); }

em::NotesMark MarkOf(const QModelIndex& index) {
    return static_cast<em::NotesMark>(index.data(NotesTreeModel::MarkRole).toInt());
}

struct Spies {
    explicit Spies(const QAbstractItemModel* model)
        : inserted(model, &QAbstractItemModel::rowsInserted),
          removed(model, &QAbstractItemModel::rowsRemoved),
          moved(model, &QAbstractItemModel::rowsMoved),
          changed(model, &QAbstractItemModel::dataChanged) {}
    void Clear() {
        inserted.clear();
        removed.clear();
        moved.clear();
        changed.clear();
    }
    QSignalSpy inserted;
    QSignalSpy removed;
    QSignalSpy moved;
    QSignalSpy changed;
};

struct ModelRig {
    ModelRig()
        : model(Roots()),
          proxy(&model),
          sourceTester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest),
          proxyTester(&proxy, QAbstractItemModelTester::FailureReportingMode::QtTest),
          spies(&model) {
        core.onChange = [this] { model.Follow(core.Notes()); };
        QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, [this] { ++resets; });
        QObject::connect(&model, &QAbstractItemModel::layoutAboutToBeChanged, [this] { ++resets; });
    }

    [[nodiscard]] QModelIndex Src(const QString& key) const { return model.IndexOf(key); }
    [[nodiscard]] QModelIndex Px(const QString& key) const { return proxy.mapFromSource(model.IndexOf(key)); }
    [[nodiscard]] QStringList Shown(const QModelIndex& proxyParent = {}) const {
        QStringList texts;
        for (int row = 0; row < proxy.rowCount(proxyParent); ++row) {
            texts.append(proxy.index(row, 0, proxyParent).data().toString());
        }
        return texts;
    }

    Core core;
    NotesTreeModel model;
    em::NotesSortModel proxy;
    QAbstractItemModelTester sourceTester;
    QAbstractItemModelTester proxyTester;
    Spies spies;
    int resets = 0;
};

QStringList& LogLines() {
    static QStringList lines;
    return lines;
}

void KeepLine(QtMsgType  , const QMessageLogContext& context, const QString& msg) {
    LogLines().append(QString::fromUtf8(context.category != nullptr ? context.category : "") + QLatin1Char(' ') + msg);
}

em::NoteItem ItemOf(const Spec& spec, em::NoteKind kind) {
    em::NoteItem item;
    item.key = spec.key;
    item.parent = spec.parent;
    item.id = spec.id;
    item.title = spec.title;
    item.kind = kind;
    item.state = em::NoteState::Normal;
    item.container = kind == em::NoteKind::Folder;
    return item;
}

}  

class NotesModelTest : public QObject {
    Q_OBJECT

   private slots:
    void init();
    void cleanup();

    void FirstScanBuildsShape();
    void MoveNoteKeepsPersistentAndSelection();
    void MoveFolderRenamesChildrenInPlace();
    void TrashIntoNewTrashFolder();
    void RestoreIntoRemadeFolder();
    void RemoveSubtreeOneSignal();
    void ResortOnEverySort();
    void ResortOnTitleModifiedAndSortFolder();
    void RootSortChangeResortsTopLevel();
    void KindChangeMovesUnderImported();
    void GoneAndBack();
    void GoneWithLostParentShowsAtTop();
    void ScanMoveByHand();
    void OpenCloseAndTrashAgeNoTreeSignals();
    void RevJumpIgnoresMoved();
    void ParentCycleDoesNotHang();
    void ReversedChainMoves();
    void EightNotesEverySort();
    void StopAtMessengerRemovesAll();
    void DataDuringRemoveIsOldCopy();
    void Marks();
    void OpenDraftNoteShowsNoMarkButOtherDraftsDo();
    void FlagsDragDrop();
    void DropTargets();
    void MimeKeysOnly();
    void RemoveRowsRefused();
    void DropSendsOnlyTheSameItem();
    void LogsKeysNoTitles();
    void SeamNamesNoBackend();

   private:
    std::unique_ptr<ModelRig> rig_;
};

void NotesModelTest::init() { rig_ = std::make_unique<ModelRig>(); }

void NotesModelTest::cleanup() {
    QCOMPARE(rig_->resets, 0);
    rig_.reset();
}

void NotesModelTest::FirstScanBuildsShape() {
    ModelRig& r = *rig_;
    QCOMPARE(r.model.rowCount(), 0);
    r.core.Start(Base());
    QCOMPARE(r.Shown(), (QStringList{QStringLiteral("Alpha"), QStringLiteral("Beta"), QStringLiteral("Three"),
                                     QStringLiteral("Trash")}));
    QCOMPARE(r.Shown(r.Px(kF1)), (QStringList{QStringLiteral("One"), QStringLiteral("Two")}));
    const QJsonObject pdf = Imported({.key = QStringLiteral("notes/x.pdf"), .parent = kNotes, .name = QStringLiteral("x.pdf")});
    r.core.Scan(With(Base(), pdf));
    QCOMPARE(r.Shown().first(), QStringLiteral("Imported"));
    QCOMPARE(r.Shown().last(), QStringLiteral("Trash"));
    QCOMPARE(r.Shown(r.proxy.index(0, 0)), QStringList{QStringLiteral("x.pdf")});
    r.core.Act(em::person_actions::kDuplicate, {{QStringLiteral("key"), QString(kN3)}});
    r.core.Reply(r.core.IdOf(em::disk::kDuplicate), {{QStringLiteral("items"), Base()}});
    QVERIFY(!r.Shown().contains(QStringLiteral("Imported")));
    QCOMPARE(r.Shown().size(), 4);
}

void NotesModelTest::MoveNoteKeepsPersistentAndSelection() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    QItemSelectionModel selection(&r.proxy);
    selection.setCurrentIndex(r.Px(kN1), QItemSelectionModel::ClearAndSelect);
    const QPersistentModelIndex shown(r.Px(kN1));
    const QPersistentModelIndex source(r.Src(kN1));
    r.spies.Clear();
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    QCOMPARE(r.core.LastVerb(), Word(em::disk::kMove));
    const QString moved = QStringLiteral("notes/f2/n1.md");
    QJsonArray items = Without(Base(), kN1);
    items.append(Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), moved},
                                   {QStringLiteral("moved"), QJsonArray{Moved(kN1, moved)}},
                                   {QStringLiteral("items"), items}});
    QCOMPARE(r.spies.moved.size(), 1);
    QCOMPARE(r.spies.inserted.size(), 0);
    QCOMPARE(r.spies.removed.size(), 0);
    QVERIFY(shown.isValid());
    QVERIFY(source.isValid());
    QCOMPARE(KeyOf(source), moved);
    QCOMPARE(KeyOf(source.parent()), QString(kF2));
    QCOMPARE(KeyOf(shown), moved);
    QCOMPARE(KeyOf(selection.currentIndex()), moved);
    QVERIFY(selection.isSelected(shown));
}

void NotesModelTest::MoveFolderRenamesChildrenInPlace() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    const QPersistentModelIndex folder(r.Src(kF1));
    const QPersistentModelIndex child(r.Src(kN1));
    r.spies.Clear();
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kF1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString f1 = QStringLiteral("notes/f2/f1");
    const QString n1 = QStringLiteral("notes/f2/f1/n1.md");
    const QString n2 = QStringLiteral("notes/f2/f1/n2.md");
    const QJsonArray items = WithRoots(
        {F2(), N3(), Folder({.key = f1, .parent = kF2, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}),
         Note({.key = n1, .parent = f1, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}),
         Note({.key = n2, .parent = f1, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")})});
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), f1},
                                   {QStringLiteral("moved"), QJsonArray{Moved(kF1, f1), Moved(kN1, n1), Moved(kN2, n2)}},
                                   {QStringLiteral("items"), items}});
    QCOMPARE(r.spies.moved.size(), 1);
    QCOMPARE(r.spies.inserted.size(), 0);
    QCOMPARE(r.spies.removed.size(), 0);
    QCOMPARE(KeyOf(folder), f1);
    QCOMPARE(KeyOf(folder.parent()), QString(kF2));
    QCOMPARE(KeyOf(child), n1);
    QCOMPARE(KeyOf(child.parent()), f1);
    QCOMPARE(r.Shown(r.Px(f1)), (QStringList{QStringLiteral("One"), QStringLiteral("Two")}));
}

void NotesModelTest::TrashIntoNewTrashFolder() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    const QPersistentModelIndex note(r.Src(kN1));
    r.spies.Clear();
    r.core.Act(em::person_actions::kTrash, {{QStringLiteral("key"), QString(kN1)}});
    const QString folder = QStringLiteral("trash/f1");
    const QString trashed = QStringLiteral("trash/f1/n1.md");
    QJsonArray items = Without(Base(), kN1);
    items.append(Folder({.key = folder, .parent = kTrash, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}));
    items.append(Note({.key = trashed, .parent = folder, .id = QStringLiteral("n1"), .title = QStringLiteral("One"),
                       .trashed = QStringLiteral("20261014-120000")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), trashed},
                                   {QStringLiteral("moved"), QJsonArray{Moved(kN1, trashed)}},
                                   {QStringLiteral("items"), items}});
    QVERIFY(note.isValid());
    QCOMPARE(KeyOf(note), trashed);
    QCOMPARE(KeyOf(note.parent()), folder);
    QCOMPARE(KeyOf(note.parent().parent()), QString(kTrash));
    QCOMPARE(r.spies.moved.size(), 1);
    QCOMPARE(r.spies.inserted.size(), 1);
    QCOMPARE(r.spies.removed.size(), 0);
    QVERIFY(note.data(NotesTreeModel::InTrashRole).toBool());
}

void NotesModelTest::RestoreIntoRemadeFolder() {
    ModelRig& r = *rig_;
    const QString inTrash = QStringLiteral("trash/f1");
    const QString trashed = QStringLiteral("trash/f1/n1.md");
    r.core.Start(WithRoots({F2(), N3(), Folder({.key = inTrash, .parent = kTrash, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}),
                            Note({.key = trashed, .parent = inTrash, .id = QStringLiteral("n1"), .title = QStringLiteral("One")})}));
    const QPersistentModelIndex note(r.Src(trashed));
    r.spies.Clear();
    r.core.Act(em::person_actions::kRestore, {{QStringLiteral("key"), trashed}});
    QCOMPARE(r.core.LastVerb(), Word(em::disk::kRestore));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN1)},
                                   {QStringLiteral("moved"), QJsonArray{Moved(trashed, kN1)}},
                                   {QStringLiteral("items"), WithRoots({F2(), N3(), F1(), N1()})}});
    QVERIFY(note.isValid());
    QCOMPARE(KeyOf(note), QString(kN1));
    QCOMPARE(KeyOf(note.parent()), QString(kF1));
    QVERIFY(!r.Src(inTrash).isValid());
    QCOMPARE(r.spies.moved.size(), 1);
    QCOMPARE(r.spies.inserted.size(), 1);
    QCOMPARE(r.spies.removed.size(), 1);
}

void NotesModelTest::RemoveSubtreeOneSignal() {
    ModelRig& r = *rig_;
    const QString folder = QStringLiteral("trash/f9");
    const QJsonArray trash{
        Folder({.key = folder, .parent = kTrash, .id = QStringLiteral("f9"), .name = QStringLiteral("Old")}),
        Note({.key = QStringLiteral("trash/f9/a.md"), .parent = folder, .id = QStringLiteral("a"), .title = QStringLiteral("A")}),
        Note({.key = QStringLiteral("trash/f9/b.md"), .parent = folder, .id = QStringLiteral("b"), .title = QStringLiteral("B")}),
        Note({.key = QStringLiteral("trash/c.md"), .parent = kTrash, .id = QStringLiteral("c"), .title = QStringLiteral("C")})};
    QJsonArray items = Base();
    for (const QJsonValue& item : trash) {
        items.append(item);
    }
    r.core.Start(items);
    r.spies.Clear();
    r.core.Act(em::person_actions::kDeleteForever, {{QStringLiteral("key"), folder}});
    QJsonArray after = Base();
    after.append(trash.at(3));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("items"), after}});
    QCOMPARE(r.spies.removed.size(), 1);
    QVERIFY(!r.Src(QStringLiteral("trash/f9/a.md")).isValid());

    r.spies.Clear();
    r.core.Act(em::person_actions::kEmptyTrash);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("items"), Base()}});
    QCOMPARE(r.spies.removed.size(), 1);
    QCOMPARE(r.model.rowCount(r.Src(QString(kTrash))), 0);

    r.core.Scan(WithRoots({F2(), N3()}));
    QCOMPARE(MarkOf(r.Src(kF1)), em::NotesMark::Error);
    QCOMPARE(MarkOf(r.Src(kN1)), em::NotesMark::Error);
    r.spies.Clear();
    r.core.Act(em::person_actions::kRemoveGone, {{QStringLiteral("key"), QString(kF1)}});
    QCOMPARE(r.spies.removed.size(), 1);
    QVERIFY(!r.Src(kN1).isValid());
}

void NotesModelTest::ResortOnEverySort() {
    ModelRig& r = *rig_;
    const auto items = [](const QString& sortBy, const QString& order) {
        return WithRoots(
            {Folder({.key = kF1, .parent = kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha"), .sortBy = sortBy, .order = order}),
             Note({.key = kN1, .parent = kF1, .id = QStringLiteral("n1"), .title = QStringLiteral("b"), .created = QStringLiteral("20261001-000000"),
                   .modified = QStringLiteral("20261003-000000"), .size = 3}),
             Note({.key = kN2, .parent = kF1, .id = QStringLiteral("n2"), .title = QStringLiteral("a"), .created = QStringLiteral("20261002-000000"),
                   .modified = QStringLiteral("20261001-000000"), .size = 1}),
             Note({.key = QStringLiteral("notes/f1/n4.md"), .parent = kF1, .id = QStringLiteral("n4"), .title = QStringLiteral("c"),
                   .created = QStringLiteral("20261003-000000"), .modified = QStringLiteral("20261002-000000"), .size = 2})});
    };
    r.core.Start(items(Word(em::disk::kSortName), Word(em::disk::kOrderAsc)));
    const QList<std::pair<std::string_view, QStringList>> cases{
        {em::disk::kSortName, {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}},
        {em::disk::kSortCreated, {QStringLiteral("b"), QStringLiteral("a"), QStringLiteral("c")}},
        {em::disk::kSortModified, {QStringLiteral("a"), QStringLiteral("c"), QStringLiteral("b")}},
        {em::disk::kSortSize, {QStringLiteral("a"), QStringLiteral("c"), QStringLiteral("b")}},
    };
    for (const auto& [sortBy, ascending] : cases) {
        r.core.Scan(items(Word(sortBy), Word(em::disk::kOrderDesc)));
        QStringList descending = ascending;
        std::reverse(descending.begin(), descending.end());
        QCOMPARE(r.Shown(r.Px(kF1)), descending);
        r.core.Scan(items(Word(sortBy), Word(em::disk::kOrderAsc)));
        QCOMPARE(r.Shown(r.Px(kF1)), ascending);
    }
}

void NotesModelTest::ResortOnTitleModifiedAndSortFolder() {
    ModelRig& r = *rig_;
    const auto items = [](const QString& sortBy, const QString& firstTitle, const QString& firstModified) {
        return WithRoots(
            {Folder({.key = kF1, .parent = kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha"), .sortBy = sortBy,
                     .order = Word(em::disk::kOrderAsc)}),
             Note({.key = kN1, .parent = kF1, .id = QStringLiteral("n1"), .title = firstTitle, .modified = firstModified}),
             Note({.key = kN2, .parent = kF1, .id = QStringLiteral("n2"), .title = QStringLiteral("m"),
                   .modified = QStringLiteral("20261005-000000")})});
    };
    const QString name = Word(em::disk::kSortName);
    const QString modified = Word(em::disk::kSortModified);
    r.core.Start(items(name, QStringLiteral("a"), QStringLiteral("20261009-000000")));
    const QPersistentModelIndex first(r.Px(kN1));
    QCOMPARE(r.Shown(r.Px(kF1)), (QStringList{QStringLiteral("a"), QStringLiteral("m")}));
    r.core.Scan(items(name, QStringLiteral("z"), QStringLiteral("20261009-000000")));
    QCOMPARE(r.Shown(r.Px(kF1)), (QStringList{QStringLiteral("m"), QStringLiteral("z")}));
    QCOMPARE(KeyOf(first), QString(kN1));
    r.core.Scan(items(modified, QStringLiteral("z"), QStringLiteral("20261009-000000")));
    QCOMPARE(r.Shown(r.Px(kF1)), (QStringList{QStringLiteral("m"), QStringLiteral("z")}));
    r.core.Scan(items(modified, QStringLiteral("z"), QStringLiteral("20261001-000000")));
    QCOMPARE(r.Shown(r.Px(kF1)), (QStringList{QStringLiteral("z"), QStringLiteral("m")}));
    r.core.Act(em::person_actions::kSortFolder, {{QStringLiteral("key"), QString(kF1)},
                                                 {QStringLiteral("sortby"), name},
                                                 {QStringLiteral("order"), Word(em::disk::kOrderAsc)}});
    QCOMPARE(r.core.LastVerb(), Word(em::disk::kSortFolder));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("items"), items(name, QStringLiteral("z"), QStringLiteral("20261001-000000"))}});
    QCOMPARE(r.Shown(r.Px(kF1)), (QStringList{QStringLiteral("m"), QStringLiteral("z")}));
    QCOMPARE(KeyOf(first), QString(kN1));
}

void NotesModelTest::RootSortChangeResortsTopLevel() {
    ModelRig& r = *rig_;
    const auto items = [](const QString& sortBy, const QString& order) {
        return WithRoots({Note({.key = kN3, .parent = kNotes, .id = QStringLiteral("n3"), .title = QStringLiteral("Three"), .size = 2}),
                          Note({.key = QStringLiteral("notes/n5.md"), .parent = kNotes, .id = QStringLiteral("n5"),
                                .title = QStringLiteral("Five"), .size = 1})},
                         {.sortBy = sortBy, .order = order});
    };
    r.core.Start(items(Word(em::disk::kSortName), Word(em::disk::kOrderAsc)));
    QCOMPARE(r.Shown(), (QStringList{QStringLiteral("Five"), QStringLiteral("Three"), QStringLiteral("Trash")}));
    r.core.Scan(items(Word(em::disk::kSortSize), Word(em::disk::kOrderDesc)));
    QCOMPARE(r.Shown(), (QStringList{QStringLiteral("Three"), QStringLiteral("Five"), QStringLiteral("Trash")}));
}

void NotesModelTest::KindChangeMovesUnderImported() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    const QPersistentModelIndex folder(r.Src(kF2));
    r.spies.Clear();
    r.core.Scan(With(Without(Base(), kF2), Imported({.key = kF2, .parent = kNotes, .name = QStringLiteral("f2"), .container = true})));
    QVERIFY(folder.isValid());
    QCOMPARE(static_cast<em::NotesRowKind>(folder.parent().data(NotesTreeModel::RowKindRole).toInt()),
             em::NotesRowKind::ImportedEntry);
    QCOMPARE(folder.data().toString(), QStringLiteral("f2"));
    QCOMPARE(r.Shown().first(), QStringLiteral("Imported"));
    QCOMPARE(r.spies.moved.size(), 1);
    r.core.Scan(Base());
    QVERIFY(folder.isValid());
    QVERIFY(!folder.parent().isValid());
    QVERIFY(!r.Shown().contains(QStringLiteral("Imported")));
    QCOMPARE(r.spies.moved.size(), 2);
}

void NotesModelTest::GoneAndBack() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    const QPersistentModelIndex note(r.Src(kN3));
    r.spies.Clear();
    r.core.Scan(Without(Base(), kN3));
    QCOMPARE(MarkOf(note), em::NotesMark::Error);
    QCOMPARE(r.spies.removed.size(), 0);
    QCOMPARE(r.spies.inserted.size(), 0);
    r.core.Scan(Base());
    QCOMPARE(MarkOf(note), em::NotesMark::None);
    QCOMPARE(r.spies.removed.size(), 0);
    QCOMPARE(r.spies.inserted.size(), 0);
}

void NotesModelTest::GoneWithLostParentShowsAtTop() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    r.core.Scan(Without(Base(), kN1));
    const QPersistentModelIndex gone(r.Src(kN1));
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kF1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString f1 = QStringLiteral("notes/f2/f1");
    const QString n2 = QStringLiteral("notes/f2/f1/n2.md");
    r.core.Reply(r.core.LastId(),
                 {{QStringLiteral("moved"), QJsonArray{Moved(kF1, f1), Moved(kN2, n2)}},
                  {QStringLiteral("items"),
                   WithRoots({F2(), N3(), Folder({.key = f1, .parent = kF2, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}),
                              Note({.key = n2, .parent = f1, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")})})}});
    QVERIFY(gone.isValid());
    QCOMPARE(KeyOf(gone), QString(kN1));
    QVERIFY(!gone.parent().isValid());
    QCOMPARE(MarkOf(gone), em::NotesMark::Error);
}

void NotesModelTest::ScanMoveByHand() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    const QPersistentModelIndex note(r.Src(kN3));
    r.spies.Clear();
    const QString moved = QStringLiteral("notes/f2/n3.md");
    r.core.Scan(With(Without(Base(), kN3), Note({.key = moved, .parent = kF2, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")})));
    QVERIFY(note.isValid());
    QCOMPARE(KeyOf(note), moved);
    QCOMPARE(KeyOf(note.parent()), QString(kF2));
    QCOMPARE(r.spies.moved.size(), 1);
    QCOMPARE(r.spies.removed.size(), 0);
}

void NotesModelTest::OpenCloseAndTrashAgeNoTreeSignals() {
    ModelRig& r = *rig_;
    r.core.Start(With(Base(), Note({.key = QStringLiteral("trash/old.md"), .parent = kTrash, .id = QStringLiteral("old"),
                                    .title = QStringLiteral("Old"), .trashed = QStringLiteral("20200101-000000")})));
    r.spies.Clear();
    r.core.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), QString(kN3)}});
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("t"));
    r.core.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), QString(kN3)}});
    r.core.ScanNothing();
    QCOMPARE(r.spies.changed.size() + r.spies.inserted.size() + r.spies.removed.size() + r.spies.moved.size(), 0);
    r.core.System(em::system_events::kNotesTrashAge,
                  {{QStringLiteral("now"), QStringLiteral("20261014-120000")}, {QStringLiteral("ttl_days"), kTtlDays}});
    QVERIFY(r.core.Notes().trashOld);
    QCOMPARE(r.spies.changed.size(), 1);
    QCOMPARE(KeyOf(r.spies.changed.first().first().value<QModelIndex>()), QString(kTrash));
    QCOMPARE(MarkOf(r.Src(QString(kTrash))), em::NotesMark::Attention);
    QCOMPARE(r.spies.inserted.size() + r.spies.removed.size() + r.spies.moved.size(), 0);
}

void NotesModelTest::RevJumpIgnoresMoved() {
    ModelRig& r = *rig_;
    const auto part = [](std::uint64_t rev, const QString& key, const QList<em::NoteMove>& moved) {
        em::NotesPart notes;
        notes.running = true;
        notes.treeRev = rev;
        notes.moved = moved;
        for (const em::NoteItem& item : {ItemOf({.key = kNotes}, em::NoteKind::Folder), ItemOf({.key = kTrash}, em::NoteKind::Folder),
                                         ItemOf({.key = key, .parent = kNotes, .id = QStringLiteral("a"), .title = QStringLiteral("A")},
                                                em::NoteKind::Note)}) {
            notes.items.insert(item.key, item);
        }
        return notes;
    };
    const QString a = QStringLiteral("notes/a.md");
    const QString b = QStringLiteral("notes/b.md");
    const QString c = QStringLiteral("notes/c.md");
    r.model.Follow(part(1, a, {}));
    QVERIFY(r.Src(a).isValid());
    r.spies.Clear();
    r.model.Follow(part(3, b, {{a, b}}));
    QCOMPARE(r.spies.removed.size(), 1);
    QCOMPARE(r.spies.inserted.size(), 1);
    const QPersistentModelIndex row(r.Src(b));
    r.spies.Clear();
    r.model.Follow(part(4, c, {{b, c}}));
    QCOMPARE(r.spies.removed.size(), 0);
    QCOMPARE(r.spies.inserted.size(), 0);
    QVERIFY(row.isValid());
    QCOMPARE(KeyOf(row), c);
}

void NotesModelTest::ParentCycleDoesNotHang() {
    ModelRig& r = *rig_;
    em::NotesPart notes;
    notes.running = true;
    notes.treeRev = 1;
    for (const em::NoteItem& item :
         {ItemOf({.key = kNotes}, em::NoteKind::Folder), ItemOf({.key = kTrash}, em::NoteKind::Folder),
          ItemOf({.key = QStringLiteral("x"), .parent = QStringLiteral("y"), .id = QStringLiteral("x")}, em::NoteKind::Folder),
          ItemOf({.key = QStringLiteral("y"), .parent = QStringLiteral("x"), .id = QStringLiteral("y")}, em::NoteKind::Folder)}) {
        notes.items.insert(item.key, item);
    }
    r.model.Follow(notes);
    QVERIFY(r.Src(QStringLiteral("x")).isValid());
    QVERIFY(r.Src(QStringLiteral("y")).isValid());
    QVERIFY(!r.Src(QStringLiteral("x")).parent().isValid());
    QVERIFY(!r.Src(QStringLiteral("y")).parent().isValid());
}

void NotesModelTest::ReversedChainMoves() {
    ModelRig& r = *rig_;
    const QStringList keys{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"),
                           QStringLiteral("e")};
    const auto part = [&keys](std::uint64_t rev, bool reversed) {
        em::NotesPart notes;
        notes.running = true;
        notes.treeRev = rev;
        for (const em::NoteItem& root : {ItemOf({.key = kNotes}, em::NoteKind::Folder), ItemOf({.key = kTrash}, em::NoteKind::Folder)}) {
            notes.items.insert(root.key, root);
        }
        for (qsizetype i = 0; i < keys.size(); ++i) {
            QString parent = QString(kNotes);
            if (reversed && i + 1 < keys.size()) {
                parent = keys.at(i + 1);
            } else if (!reversed && i > 0) {
                parent = keys.at(i - 1);
            }
            const em::NoteItem item = ItemOf({.key = keys.at(i), .parent = parent, .id = keys.at(i)}, em::NoteKind::Folder);
            notes.items.insert(item.key, item);
        }
        return notes;
    };
    r.model.Follow(part(1, false));
    QCOMPARE(KeyOf(r.Src(QStringLiteral("e")).parent()), QStringLiteral("d"));
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    LogLines().clear();
    const QtMessageHandler before = qInstallMessageHandler(KeepLine);
    r.model.Follow(part(2, true));
    qInstallMessageHandler(before);
    QLoggingCategory::setFilterRules(QString());
    QVERIFY(!r.Src(QStringLiteral("e")).parent().isValid());
    for (qsizetype i = 0; i + 1 < keys.size(); ++i) {
        QCOMPARE(KeyOf(r.Src(keys.at(i)).parent()), keys.at(i + 1));
    }
    QVERIFY(std::ranges::any_of(LogLines(), [](const QString& line) {
        return line.contains(QStringLiteral("left with the row above it"));
    }));
}

void NotesModelTest::EightNotesEverySort() {
    ModelRig& r = *rig_;
    struct Fields {
        const char* title;
        const char* created;
        const char* modified;
        qint64 size;
    };
    const QList<Fields> fields{
        {"e", "20261005", "20261002", 4}, {"b", "20261008", "20261007", 1}, {"h", "20261001", "20261004", 3},
        {"a", "20261003", "20261008", 2}, {"g", "20261006", "20261001", 4}, {"c", "20261002", "20261006", 1},
        {"f", "20261007", "20261003", 2}, {"d", "20261004", "20261005", 3},
    };
    const auto items = [&fields](const QString& sortBy, const QString& order) {
        QJsonArray all = WithRoots({Folder({.key = kF1, .parent = kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha"),
                                            .sortBy = sortBy, .order = order})});
        for (qsizetype i = 0; i < fields.size(); ++i) {
            const Fields& f = fields.at(i);
            all.append(Note({.key = QStringLiteral("notes/f1/%1.md").arg(i), .parent = kF1, .id = QStringLiteral("n%1").arg(i),
                             .title = QString::fromLatin1(f.title), .created = QString::fromLatin1(f.created) + QStringLiteral("-000000"),
                             .modified = QString::fromLatin1(f.modified) + QStringLiteral("-000000"), .size = f.size}));
        }
        return all;
    };
    const auto expected = [&fields](std::string_view sortBy, bool descending) {
        QList<qsizetype> order;
        for (qsizetype i = 0; i < fields.size(); ++i) {
            order.append(i);
        }
        const auto field = [&fields, sortBy](qsizetype i) {
            const Fields& f = fields.at(i);
            if (sortBy == em::disk::kSortName) {
                return QString::fromLatin1(f.title);
            }
            if (sortBy == em::disk::kSortCreated) {
                return QString::fromLatin1(f.created);
            }
            if (sortBy == em::disk::kSortModified) {
                return QString::fromLatin1(f.modified);
            }
            return QString::number(f.size);
        };
        std::ranges::stable_sort(order, [&](qsizetype lhs, qsizetype rhs) {
            const int cmp = QString::compare(field(lhs), field(rhs));
            return descending ? cmp > 0 : cmp < 0;
        });
        QStringList titles;
        for (const qsizetype i : order) {
            titles.append(QString::fromLatin1(fields.at(i).title));
        }
        return titles;
    };
    r.core.Start(items(Word(em::disk::kSortName), Word(em::disk::kOrderAsc)));
    for (const std::string_view sortBy : em::disk::kSorts) {
        for (const std::string_view order : em::disk::kOrders) {
            r.spies.Clear();
            r.core.Scan(items(Word(sortBy), Word(order)));
            QCOMPARE(r.Shown(r.Px(kF1)), expected(sortBy, order == em::disk::kOrderDesc));
            if (sortBy == em::disk::kSortName && order == em::disk::kOrderAsc) {
                continue;
            }
            QCOMPARE(r.spies.changed.size(), 2);
            const QModelIndex first = r.spies.changed.last().at(0).value<QModelIndex>();
            const QModelIndex last = r.spies.changed.last().at(1).value<QModelIndex>();
            QCOMPARE(first.row(), 0);
            QCOMPARE(last.row(), static_cast<int>(fields.size()) - 1);
            QCOMPARE(KeyOf(first.parent()), QString(kF1));
        }
    }
}

void NotesModelTest::StopAtMessengerRemovesAll() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    r.spies.Clear();
    r.core.Messenger();
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Messenger);
    QCOMPARE(r.model.rowCount(), 0);
    QVERIFY(!r.spies.removed.isEmpty());
    QVERIFY(!r.Src(kN1).isValid());
    r.core.System(em::system_events::kTripleEscape);
    r.core.Start(Base());
    QCOMPARE(r.Shown().size(), 4);
}

void NotesModelTest::DataDuringRemoveIsOldCopy() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    r.core.Scan(Without(Base(), kN3));
    QString seen;
    QObject::connect(&r.model, &QAbstractItemModel::rowsAboutToBeRemoved,
                     [&r, &seen](const QModelIndex& parent, int first, int  ) {
                         seen = r.model.index(first, 0, parent).data().toString();
                     });
    r.core.Act(em::person_actions::kRemoveGone, {{QStringLiteral("key"), QString(kN3)}});
    QVERIFY(!r.core.Notes().items.contains(kN3));
    QCOMPARE(seen, QStringLiteral("Three"));
}

void NotesModelTest::Marks() {
    ModelRig& r = *rig_;
    const QString f3 = QStringLiteral("notes/f1/f3");
    const QString n6 = QStringLiteral("notes/f1/f3/n6.md");
    const auto items = [&](bool draft) {
        return With(With(Base(), Folder({.key = f3, .parent = kF1, .id = QStringLiteral("f3"), .name = QStringLiteral("Gamma")})),
                    Note({.key = n6, .parent = f3, .id = QStringLiteral("n6"), .title = QStringLiteral("Six"), .draft = draft}));
    };
    r.core.Start(items(false));
    QCOMPARE(MarkOf(r.Src(QString(kTrash))), em::NotesMark::Dim);
    QCOMPARE(MarkOf(r.Src(kF1)), em::NotesMark::None);
    r.core.Scan(items(true));
    QCOMPARE(MarkOf(r.Src(n6)), em::NotesMark::Draft);
    QCOMPARE(MarkOf(r.Src(f3)), em::NotesMark::Attention);
    QCOMPARE(MarkOf(r.Src(kF1)), em::NotesMark::Attention);
    QCOMPARE(MarkOf(r.Src(kF2)), em::NotesMark::None);
    r.core.Scan(items(false));
    QCOMPARE(MarkOf(r.Src(n6)), em::NotesMark::None);
    QCOMPARE(MarkOf(r.Src(f3)), em::NotesMark::None);
    QCOMPARE(MarkOf(r.Src(kF1)), em::NotesMark::None);

    r.core.Scan(With(items(false), Note({.key = QStringLiteral("trash/d.md"), .parent = kTrash, .id = QStringLiteral("d"),
                                         .title = QStringLiteral("D"), .draft = true})));
    QCOMPARE(MarkOf(r.Src(QString(kTrash))), em::NotesMark::None);
}

void NotesModelTest::OpenDraftNoteShowsNoMarkButOtherDraftsDo() {
    ModelRig& r = *rig_;
    const QString f3 = QStringLiteral("notes/f1/f3");
    const QString n6 = QStringLiteral("notes/f1/f3/n6.md");
    const auto items = [&](bool draft) {
        return With(With(Without(Base(), kN1),
                         Note({.key = kN1, .parent = kF1, .id = QStringLiteral("n1"), .title = QStringLiteral("One"), .draft = draft})),
                    Folder({.key = f3, .parent = kF1, .id = QStringLiteral("f3"), .name = QStringLiteral("Gamma")}));
    };
    r.core.Start(With(items(false), Note({.key = n6, .parent = f3, .id = QStringLiteral("n6"), .title = QStringLiteral("Six"), .draft = false})));
    r.core.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), n6}});
    r.core.Opened(r.core.LastId(), n6, QStringLiteral("text"));
    r.core.Scan(With(items(true), Note({.key = n6, .parent = f3, .id = QStringLiteral("n6"), .title = QStringLiteral("Six"), .draft = true})));
    QCOMPARE(MarkOf(r.Src(n6)), em::NotesMark::None);
    QCOMPARE(MarkOf(r.Src(f3)), em::NotesMark::None);
    QCOMPARE(MarkOf(r.Src(kN1)), em::NotesMark::Draft);
    QCOMPARE(MarkOf(r.Src(kF1)), em::NotesMark::Attention);
    r.core.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), n6}});
    QCOMPARE(MarkOf(r.Src(n6)), em::NotesMark::Draft);
    QCOMPARE(MarkOf(r.Src(f3)), em::NotesMark::Attention);
    r.core.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), kN1}});
    QCOMPARE(MarkOf(r.Src(kN1)), em::NotesMark::None);
}

void NotesModelTest::FlagsDragDrop() {
    ModelRig& r = *rig_;
    const QString pdf = QStringLiteral("notes/x.pdf");
    const QString trashed = QStringLiteral("trash/t.md");
    r.core.Start(With(With(Base(), Imported({.key = pdf, .parent = kNotes, .name = QStringLiteral("x.pdf")})),
                      Note({.key = trashed, .parent = kTrash, .id = QStringLiteral("t"), .title = QStringLiteral("T")})));
    const QString trashFolder = QStringLiteral("trash/tf");
    const QString inTrashFolder = QStringLiteral("trash/tf/u.md");
    QJsonArray items = With(With(Without(Base(), kN2), Imported({.key = pdf, .parent = kNotes, .name = QStringLiteral("x.pdf")})),
                            Note({.key = trashed, .parent = kTrash, .id = QStringLiteral("t"), .title = QStringLiteral("T")}));
    items = With(items, Folder({.key = trashFolder, .parent = kTrash, .id = QStringLiteral("tf"), .name = QStringLiteral("Old")}));
    r.core.Scan(With(items, Note({.key = inTrashFolder, .parent = trashFolder, .id = QStringLiteral("u"), .title = QStringLiteral("U")})));
    const auto flags = [&r](const QString& key) { return r.model.flags(r.Src(key)); };
    QVERIFY(!flags(trashFolder).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!flags(trashFolder).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(!flags(inTrashFolder).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(flags(kN1).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(flags(kN1).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(flags(kF1).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(flags(kF1).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!flags(pdf).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(!flags(pdf).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!flags(kN2).testFlag(Qt::ItemIsDragEnabled));  
    QVERIFY(!flags(kN2).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!flags(trashed).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(!flags(trashed).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!flags(QString(kTrash)).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(flags(QString(kTrash)).testFlag(Qt::ItemIsDropEnabled));
    const QModelIndex imported = r.proxy.mapToSource(r.proxy.index(0, 0));
    QCOMPARE(imported.data().toString(), QStringLiteral("Imported"));
    QVERIFY(!r.model.flags(imported).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!r.model.flags(imported).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(r.model.flags({}).testFlag(Qt::ItemIsDropEnabled));

    r.core.Scan(Base());
    QCOMPARE(MarkOf(r.Src(QString(kTrash))), em::NotesMark::Dim);
    QVERIFY(flags(QString(kTrash)).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(flags(QString(kTrash)).testFlag(Qt::ItemIsEnabled));
    QCOMPARE(r.model.TargetFor({{kN1, QStringLiteral("n1")}}, r.Src(QString(kTrash))).action, em::NotesDrop::Trash);
}

void NotesModelTest::DropTargets() {
    ModelRig& r = *rig_;
    const QString pdf = QStringLiteral("notes/x.pdf");
    const QString trashed = QStringLiteral("trash/t.md");
    const QString f3 = QStringLiteral("notes/f1/f3");
    QJsonArray items = With(With(Base(), Imported({.key = pdf, .parent = kNotes, .name = QStringLiteral("x.pdf")})),
                            Note({.key = trashed, .parent = kTrash, .id = QStringLiteral("t"), .title = QStringLiteral("T")}));
    items = With(items, Folder({.key = f3, .parent = kF1, .id = QStringLiteral("f3"), .name = QStringLiteral("Gamma")}));
    r.core.Start(With(items, Note({.key = QStringLiteral("notes/g.md"), .parent = kNotes, .id = QStringLiteral("g"), .title = QStringLiteral("G")})));
    r.core.Scan(items);  
    const em::DragItem n1{kN1, QStringLiteral("n1")};
    const em::DragItem n3{kN3, QStringLiteral("n3")};
    const em::DragItem f1{kF1, QStringLiteral("f1")};
    const auto target = [&r](const em::DragItem& item, const QModelIndex& at) { return r.model.TargetFor({item}, at); };
    const auto at = [&r](const QString& key) { return r.Src(key); };

    em::DropTarget t = target(n1, at(kF2));
    QCOMPARE(t.action, em::NotesDrop::Move);
    QCOMPARE(t.to, QString(kF2));
    t = target(n1, at(kN3));
    QCOMPARE(t.action, em::NotesDrop::Move);
    QCOMPARE(t.to, QString(kNotes));
    t = target(n1, {});
    QCOMPARE(t.action, em::NotesDrop::Move);
    QCOMPARE(t.to, QString(kNotes));
    QCOMPARE(target(n1, at(QString(kTrash))).action, em::NotesDrop::Trash);
    QCOMPARE(target(f1, at(QString(kTrash))).action, em::NotesDrop::Trash);
    t = target(f1, at(kF2));
    QCOMPARE(t.action, em::NotesDrop::Move);
    QCOMPARE(t.to, QString(kF2));

    QCOMPARE(target(n3, {}).action, em::NotesDrop::None);         
    QCOMPARE(target(n1, at(kN2)).action, em::NotesDrop::None);    
    QCOMPARE(target(n1, at(kF1)).action, em::NotesDrop::None);    
    QCOMPARE(target(f1, at(kF1)).action, em::NotesDrop::None);    
    QCOMPARE(target(f1, at(kN1)).action, em::NotesDrop::None);    
    QCOMPARE(target(f1, at(f3)).action, em::NotesDrop::None);     
    QCOMPARE(target(f1, {}).action, em::NotesDrop::None);         
    const QModelIndex imported = r.proxy.mapToSource(r.proxy.index(0, 0));
    QCOMPARE(imported.data().toString(), QStringLiteral("Imported"));
    QCOMPARE(target(n1, imported).action, em::NotesDrop::None);
    QCOMPARE(target(n1, at(pdf)).action, em::NotesDrop::None);
    QCOMPARE(target(n1, at(QStringLiteral("notes/g.md"))).action, em::NotesDrop::None);  
    QCOMPARE(target(n1, at(trashed)).action, em::NotesDrop::None);
    QCOMPARE(target({pdf, {}}, at(kF2)).action, em::NotesDrop::None);
    QCOMPARE(target({QStringLiteral("notes/g.md"), QStringLiteral("g")}, at(kF2)).action, em::NotesDrop::None);
    QCOMPARE(target({trashed, QStringLiteral("t")}, at(kF2)).action, em::NotesDrop::None);
    QCOMPARE(target({kN1, QStringLiteral("other")}, at(kF2)).action, em::NotesDrop::None);  
    QCOMPARE(r.model.TargetFor({}, at(kF2)).action, em::NotesDrop::None);
}

void NotesModelTest::MimeKeysOnly() {
    ModelRig& r = *rig_;
    const QString pdf = QStringLiteral("notes/x.pdf");
    r.core.Start(With(Base(), Imported({.key = pdf, .parent = kNotes, .name = QStringLiteral("x.pdf")})));
    const std::unique_ptr<QMimeData> data(r.proxy.mimeData({r.Px(kN1)}));
    QVERIFY(data != nullptr);
    QCOMPARE(data->formats(), QStringList{QString(NotesTreeModel::kMimeType)});
    const QByteArray bytes = data->data(NotesTreeModel::kMimeType);
    const QString title = QStringLiteral("One");
    QVERIFY(!bytes.contains(title.toUtf8()));
    QByteArray bigEndian;
    QByteArray littleEndian;
    for (const QChar c : title) {
        const auto high = static_cast<char>(c.row());
        const auto low = static_cast<char>(c.cell());
        bigEndian.append(high).append(low);
        littleEndian.append(low).append(high);
    }
    QVERIFY(!bytes.contains(bigEndian));
    QVERIFY(!bytes.contains(littleEndian));
    QVERIFY(bytes.contains("notes/f1/n1.md"));
    QVERIFY(!data->hasText());
    QCOMPARE(NotesTreeModel::ReadDrag(data.get()), (QList<em::DragItem>{{kN1, QStringLiteral("n1")}}));
    QVERIFY(r.proxy.mimeData({r.Px(pdf)}) == nullptr);
    QVERIFY(r.proxy.mimeData({r.Px(QString(kTrash))}) == nullptr);
    QMimeData other;
    other.setText(QStringLiteral("notes/f1/n1.md"));
    QVERIFY(NotesTreeModel::ReadDrag(&other).isEmpty());
    QVERIFY(!r.proxy.canDropMimeData(&other, Qt::MoveAction, -1, -1, r.Px(kF2)));
    QVERIFY(r.proxy.canDropMimeData(data.get(), Qt::MoveAction, -1, -1, r.Px(kF2)));
}

void NotesModelTest::RemoveRowsRefused() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    QVERIFY(!r.proxy.removeRows(0, 1));
    QVERIFY(!r.model.removeRows(0, 1));
    QCOMPARE(r.Shown().size(), 4);
}

void NotesModelTest::DropSendsOnlyTheSameItem() {
    ModelRig& r = *rig_;
    r.core.Start(Base());
    QList<std::pair<em::DropTarget, em::DragItem>> sent;
    r.model.SetDropSink([&sent](const em::DropTarget& target, const em::DragItem& item) { sent.append({target, item}); });
    r.model.Drop({{kN1, QStringLiteral("other")}}, r.Src(kF2));
    QVERIFY(sent.isEmpty());
    r.spies.Clear();
    QMimeData data;
    data.setData(NotesTreeModel::kMimeType, R"([{"key":"notes/f1/n1.md","id":"n1"}])");
    QVERIFY(!r.proxy.dropMimeData(&data, Qt::MoveAction, -1, -1, r.Px(kF2)));
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.first().first.to, QString(kF2));
    QCOMPARE(sent.first().second.key, QString(kN1));
    QCOMPARE(r.spies.moved.size() + r.spies.removed.size() + r.spies.inserted.size(), 0);
}

void NotesModelTest::LogsKeysNoTitles() {
    ModelRig& r = *rig_;
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    LogLines().clear();
    const QtMessageHandler before = qInstallMessageHandler(KeepLine);
    const QJsonArray items = WithRoots(
        {Folder({.key = kF1, .parent = kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("SECRET-NAME")}),
         Note({.key = kN1, .parent = kF1, .id = QStringLiteral("n1"), .title = QStringLiteral("SECRET-TITLE"), .draft = true}),
         Imported({.key = QStringLiteral("notes/x.pdf"), .parent = kNotes, .name = QStringLiteral("SECRET-FILE")})});
    r.core.Start(items);
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kNotes)}});
    const QString moved = QStringLiteral("notes/n1.md");
    QJsonArray after = Without(items, kN1);
    after.append(Note({.key = moved, .parent = kNotes, .id = QStringLiteral("n1"), .title = QStringLiteral("SECRET-TITLE")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{Moved(kN1, moved)}}, {QStringLiteral("items"), after}});
    r.model.Drop({{moved, QStringLiteral("n1")}}, r.Src(kF1));
    r.model.Drop({{moved, QStringLiteral("x")}}, r.Src(kF1));
    r.core.Scan(WithRoots({}));
    qInstallMessageHandler(before);
    QLoggingCategory::setFilterRules(QString());
    const QStringList lines = LogLines();
    QVERIFY(std::ranges::any_of(lines, [](const QString& line) {
        return line.startsWith(QStringLiteral("haoma.notes.tree")) && line.contains(QStringLiteral("notes/n1.md"));
    }));
    for (const QString& line : lines) {
        QVERIFY2(!line.contains(QStringLiteral("SECRET")), qPrintable(line));
    }
}

void NotesModelTest::SeamNamesNoBackend() {
    const QDir dir(QStringLiteral(HAOMA_DESKTOP_SRC_DIR "/ui/notes"));
    const QStringList files = dir.entryList({QStringLiteral("*.h"), QStringLiteral("*.cpp")}, QDir::Files);
    QCOMPARE(files.size(), kWidgetFiles);
    const QStringList banned{QStringLiteral("kNotesArea"),       QStringLiteral("kTrashArea"),
                             QStringLiteral("\".md"),            QStringLiteral("QLatin1Char('/')"),
                             QStringLiteral("startsWith("),      QStringLiteral("endsWith("),
                             QStringLiteral("split("),           QStringLiteral("src/notes/"),
                             QStringLiteral("section("),         QStringLiteral("indexOf('/')"),
                             QStringLiteral("lastIndexOf"),      QStringLiteral("QFileInfo"),
                             QStringLiteral(".mid(")};
    for (const QString& name : files) {
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(file.readAll());
        for (const QString& word : banned) {
            QVERIFY2(!text.contains(word), qPrintable(name + QStringLiteral(": ") + word));
        }
    }
}

QTEST_MAIN(NotesModelTest)
#include "notes_model_test.moc"
