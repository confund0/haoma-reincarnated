
#include "test/window_rig.h"

namespace window_rig {

class WindowTreeTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void TreeShapeNoHeaderNoEdit();
    void ExpandSelectScrollSurvive();
    void ClickOpensNote();
    void TextShowsEditable();
    void StaleCloseBeforeReply();
    void CloseReopenBeforeFirstReply();
    void CtrlNThenClickOther();
    void ReplyAfterMessenger();
    void MovedOpenNoteKeepsText();
    void TakenRetriesOnce();
    void MoveOntoAnOpenKey();
    void TrashClosesTheTab();
    void DragMarksOnlyWhereADropIsTaken();
    void CollapseKeepsTheSelection();
    void HintPaintPerTheme();
    void HintOnAMarkedRowKeepsTheChipsText();
    void FolderSelectionSurvivesUnrelatedReplies();
    void RevealOnActiveChange();
    void MoveOfTheActiveNoteRevealsNothing();
    void RevealOffChangesNothing();
    void SelectOnActiveChangeSettingOff();
    void RevealSettingIsSaved();
    void RestoreTabsSettingIsSavedAndOnlyFalseIsOff();
    void TabsFollowOpenOrder();
    void DuplicateFromATab();
    void TabMenuShowInTree();
    void TabMenuItemChangedSendsNothing();
    void MarkedRowShowsNoHover();
    void MenusPerKind();
    void CopyFromATabPutsTheOpenNotesTextOnTheClipboard();
    void CopyFromTheTreeOnAClosedNoteRoundTripsThroughReadNote();
    void TypingInSearchSendsSearchNotesAndFiltersTheTree();
    void SearchDropsAReplyAfterClearOrASupersedingQuery();
    void SearchResendsAfterATreeChange();
    void SearchClearsAtAStop();
    void CopyOnALoadingTabRoundTripsThroughReadNote();
};

constexpr QLatin1StringView kZ{"notes/z.md"};

constexpr QLatin1StringView kD1{"notes/d1"};
constexpr QLatin1StringView kD2{"notes/d1/d2"};
constexpr QLatin1StringView kD3{"notes/d1/d2/d3"};
constexpr QLatin1StringView kDeepNote{"notes/d1/d2/d3/deep.md"};
constexpr QLatin1StringView kF9{"notes/f9"};
constexpr QLatin1StringView kN9{"notes/f9/n9.md"};

namespace {

QJsonArray Deep() {
    return nr::WithRoots({nr::Folder({.key = kD1, .parent = nr::kNotes, .id = QStringLiteral("d1"), .name = QStringLiteral("One")}),
                          nr::Folder({.key = kD2, .parent = kD1, .id = QStringLiteral("d2"), .name = QStringLiteral("Two")}),
                          nr::Folder({.key = kD3, .parent = kD2, .id = QStringLiteral("d3"), .name = QStringLiteral("Three")}),
                          nr::Note({.key = kDeepNote, .parent = kD3, .id = QStringLiteral("deep"), .title = QStringLiteral("Deep")}),
                          nr::Folder({.key = kF9, .parent = nr::kNotes, .id = QStringLiteral("f9"), .name = QStringLiteral("Nine")}),
                          nr::Note({.key = kN9, .parent = kF9, .id = QStringLiteral("n9"), .title = QStringLiteral("Nine note")}),
                          N3()});
}

QStringList Texts(const QMenu& menu) {
    QStringList texts;
    for (const QAction* action : menu.actions()) {
        texts.append(action->text());
    }
    return texts;
}

double Channel(int value) {
    constexpr double kMax = 255.0;
    constexpr double kLinearBelow = 0.04045;
    constexpr double kLinearDivisor = 12.92;
    constexpr double kOffset = 0.055;
    constexpr double kScale = 1.055;
    constexpr double kGamma = 2.4;
    const double c = value / kMax;
    return c <= kLinearBelow ? c / kLinearDivisor : std::pow((c + kOffset) / kScale, kGamma);
}

double Contrast(const QColor& lhs, const QColor& rhs) {
    constexpr double kR = 0.2126;
    constexpr double kG = 0.7152;
    constexpr double kB = 0.0722;
    constexpr double kFlare = 0.05;
    const auto luminance = [](const QColor& c) {
        return kR * Channel(c.red()) + kG * Channel(c.green()) + kB * Channel(c.blue());
    };
    const double l = luminance(lhs);
    const double r = luminance(rhs);
    return (std::max(l, r) + kFlare) / (std::min(l, r) + kFlare);
}

}  

void WindowTreeTest::TreeShapeNoHeaderNoEdit() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    const auto* empty = r.window.findChild<QLabel*>(QStringLiteral("coverEmpty"));
    QVERIFY(empty != nullptr);
    QVERIFY(empty->isVisible());
    QVERIFY(!r.window.NewNoteAction()->isEnabled());
    r.core.Start(Full());
    QVERIFY(!empty->isVisible());
    QVERIFY(r.Tree().isVisible());
    QVERIFY(r.window.NewNoteAction()->isEnabled());
    QVERIFY(r.Tree().isHeaderHidden());
    QCOMPARE(r.Tree().editTriggers(), QAbstractItemView::NoEditTriggers);
    QCOMPARE(r.Tree().objectName(), QStringLiteral("coverTree"));
    QStringList top;
    for (int row = 0; row < r.Pane().Proxy()->rowCount(); ++row) {
        top.append(r.Pane().Proxy()->index(row, 0).data().toString());
    }
    QCOMPARE(top, (QStringList{QStringLiteral("Imported"), QStringLiteral("Alpha"), QStringLiteral("Beta"),
                               QStringLiteral("Three"), QStringLiteral("Trash")}));
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowTreeTest::ExpandSelectScrollSurvive() {
    constexpr int kManyNotes = 60;
    constexpr int kScrolled = 10;
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QJsonArray items = Base();
    for (int i = 0; i < kManyNotes; ++i) {
        const QString number = QString::number(i).rightJustified(2, QLatin1Char('0'));
        items.append(nr::Note({.key = QStringLiteral("notes/r%1.md").arg(number), .parent = nr::kNotes,
                               .id = QStringLiteral("r%1").arg(i), .title = QStringLiteral("r") + number}));
    }
    r.core.Start(items);
    r.Tree().expand(r.Px(kF1));
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kN1), QItemSelectionModel::ClearAndSelect);
    QVERIFY(r.Tree().verticalScrollBar()->maximum() > kScrolled);
    r.Tree().verticalScrollBar()->setValue(kScrolled);
    const QString top = KeyOf(r.Tree().indexAt(QPoint(0, 0)));
    QVERIFY(top.startsWith(QStringLiteral("notes/r")));
    const auto check = [&r, &top](const QString& folder, const QString& note) {
        QVERIFY(r.Tree().isExpanded(r.Px(folder)));
        QCOMPARE(KeyOf(r.Tree().currentIndex()), note);
        QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(note)));
        QVERIFY(r.Tree().verticalScrollBar()->value() > 0);
        QCOMPARE(KeyOf(r.Tree().indexAt(QPoint(0, 0))), top);
    };

    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN2)}, {QStringLiteral("to"), QString(kF2)}});
    const QString n2 = QStringLiteral("notes/f2/n2.md");
    items = With(Without(items, kN2), nr::Note({.key = n2, .parent = kF2, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kN2, n2)}}, {QStringLiteral("items"), items}});
    check(kF1, kN1);

    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kF1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString f1 = QStringLiteral("notes/f2/f1");
    const QString n1 = QStringLiteral("notes/f2/f1/n1.md");
    items = Without(Without(items, kF1), kN1);
    items = With(items, nr::Folder({.key = f1, .parent = kF2, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}));
    items = With(items, nr::Note({.key = n1, .parent = f1, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kF1, f1), nr::Moved(kN1, n1)}},
                                   {QStringLiteral("items"), items}});
    check(f1, n1);

    r.core.Act(em::person_actions::kTrash, {{QStringLiteral("key"), QString(kN3)}});
    const QString trashed = QStringLiteral("trash/n3.md");
    items = With(Without(items, kN3), nr::Note({.key = trashed, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kN3, trashed)}}, {QStringLiteral("items"), items}});
    check(f1, n1);

    items = With(Without(items, QStringLiteral("notes/r02.md")),
                 nr::Note({.key = QStringLiteral("notes/r02.md"), .parent = nr::kNotes, .id = QStringLiteral("r2"), .title = QStringLiteral("zz")}));
    r.core.Scan(items);
    check(f1, n1);

    QSignalSpy changed(r.Pane().Model(), &QAbstractItemModel::dataChanged);
    QSignalSpy inserted(r.Pane().Model(), &QAbstractItemModel::rowsInserted);
    QSignalSpy removed(r.Pane().Model(), &QAbstractItemModel::rowsRemoved);
    r.core.ScanNothing();
    QCOMPARE(changed.size() + inserted.size() + removed.size(), 0);
    check(f1, n1);

    items = With(items, Pdf());
    r.core.Scan(items);
    QCOMPARE(r.Pane().Proxy()->index(0, 0).data().toString(), QStringLiteral("Imported"));
    check(f1, n1);

    QVERIFY(!r.Tree().isExpanded(r.Px(kF2)));
    const int value = r.Tree().verticalScrollBar()->value();
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), top}, {QStringLiteral("to"), QString(kF2)}});
    const QString moved = QStringLiteral("notes/f2/top.md");
    const QString id = r.core.Notes().items.value(top).id;
    items = With(Without(items, top), nr::Note({.key = moved, .parent = kF2, .id = id, .title = QStringLiteral("Top")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(top, moved)}}, {QStringLiteral("items"), items}});
    QVERIFY(r.Px(moved).isValid());
    QVERIFY(!r.Tree().isExpanded(r.Px(kF2)));
    QCOMPARE(r.Tree().verticalScrollBar()->value(), value);
}

void WindowTreeTest::ClickOpensNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Full());
    r.core.Scan(Without(Full(), kN2));
    r.Tree().expandAll();
    r.Click(kN3);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kEditNote)});
    QCOMPARE(r.sent.first().args.value(QStringLiteral("key")).toString(), QString(kN3));
    r.sent.clear();
    for (const QString& key : {QString(kF1), QString(nr::kTrash), QString(kTrashed), QString(kN2), QString(kPdf)}) {
        r.Click(key);
        QCOMPARE(KeyOf(r.Tree().currentIndex()), key);
    }
    QVERIFY(r.sent.isEmpty());
}

void WindowTreeTest::TextShowsEditable() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(With(Base(), nr::Note({.key = kZ, .parent = nr::kNotes, .id = QStringLiteral("z"), .title = QStringLiteral("Zed")})));
    r.Tree().expandAll();
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    NoteEditor* three = r.Pane().PageOf(kN3);
    QVERIFY(three != nullptr);
    QCOMPARE(three->Text(), QStringLiteral("hello"));
    QVERIFY(!three->IsReadOnly());
    QCOMPARE(r.Tabs().count(), 1);
    QCOMPARE(r.Tabs().tabText(0), QStringLiteral("Three"));
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCOMPARE(r.Tabs().count(), 2);
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN1));
    r.Click(kZ);
    r.core.Opened(r.core.LastId(), kZ, QStringLiteral("zed"));
    QCOMPARE(r.Tabs().count(), 3);

    r.sent.clear();
    r.Tabs().setCurrentWidget(r.TabOf(kN3));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kEditNote)});
    QCOMPARE(r.core.Notes().active, QString(kN3));
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QCOMPARE(r.core.Notes().active, QString(kN1));

    r.sent.clear();
    r.CloseTab(kN1);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
    QCOMPARE(r.Tabs().count(), 2);
    QCOMPARE(r.core.Notes().active, QString(kZ));
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kZ));
    QCOMPARE(r.Tabs().indexOf(r.TabOf(kN3)), 0);
}

void WindowTreeTest::StaleCloseBeforeReply() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    const QString open = r.core.LastId();
    r.CloseTab(kN3);
    QCOMPARE(r.Tabs().count(), 0);
    r.core.Opened(open, kN3, QStringLiteral("late"));
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(r.Pane().PageOf(kN3) == nullptr);
    QVERIFY(!r.Shows(QStringLiteral("late")));
}

void WindowTreeTest::CloseReopenBeforeFirstReply() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    const QString first = r.core.LastId();
    r.CloseTab(kN3);
    r.Click(kN3);
    const QString second = r.core.LastId();
    QVERIFY(first != second);
    r.core.Opened(first, kN3, QStringLiteral("first"));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().PageOf(kN3)->Text(), QString());
    r.core.Opened(second, kN3, QStringLiteral("second"));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().PageOf(kN3)->Text(), QStringLiteral("second"));
    QVERIFY(!r.Shows(QStringLiteral("first")));
}

void WindowTreeTest::CtrlNThenClickOther() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.window.NewNoteAction()->trigger();
    const QString create = r.core.IdOf(em::disk::kCreateNote);
    const QString openNew = r.core.IdOf(em::disk::kOpenNote);
    const QString made = QStringLiteral("notes/new-1.md");
    QCOMPARE(r.core.Notes().active, made);
    r.Click(kN3);
    const QString openThree = r.core.LastId();
    QCOMPARE(r.core.Notes().active, QString(kN3));
    QCOMPARE(r.Tabs().count(), 2);
    r.core.Reply(create, {{QStringLiteral("items"), With(Base(), nr::Note({.key = made, .parent = nr::kNotes, .id = QStringLiteral("new-1"), .title = QStringLiteral("Untitled")}))}});
    r.core.Opened(openNew, made, QStringLiteral("new text"));
    r.core.Opened(openThree, kN3, QStringLiteral("three text"));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN3));
    QCOMPARE(r.Pane().PageOf(made)->Text(), QStringLiteral("new text"));
    QCOMPARE(r.Pane().PageOf(kN3)->Text(), QStringLiteral("three text"));
    QCOMPARE(r.core.Notes().active, QString(kN3));
}

void WindowTreeTest::ReplyAfterMessenger() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("shown"));
    r.Click(kN3);
    const QString open = r.core.LastId();
    r.core.Messenger();
    QCOMPARE(r.Pane().Proxy()->rowCount(), 0);
    QCOMPARE(r.Tabs().count(), 0);
    r.core.Opened(open, kN3, QStringLiteral("late"));
    QCOMPARE(r.Pane().Proxy()->rowCount(), 0);
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(!r.Shows(QStringLiteral("late")));
    QVERIFY(!r.Shows(QStringLiteral("shown")));
}

void WindowTreeTest::MovedOpenNoteKeepsText() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("keep"));
    QCoreApplication::sendPostedEvents();
    NoteEditor* page = r.Pane().PageOf(kN1);
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), moved},
                                   {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                                   {QStringLiteral("items"), With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCOMPARE(r.Tabs().count(), 1);
    QCOMPARE(r.Pane().PageOf(moved), page);
    QVERIFY(r.Pane().PageOf(kN1) == nullptr);
    QCOMPARE(page->Text(), QStringLiteral("keep"));
}

void WindowTreeTest::TakenRetriesOnce() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.window.NewNoteAction()->trigger();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 1);
    r.core.Refuse(r.core.IdOf(em::disk::kCreateNote), em::disk::kCodeTaken);
    QCOMPARE(r.core.Notes().refusedRequest, nr::Word(em::disk::kCreateNote));
    QCOMPARE(r.Count(em::person_actions::kNewNote), 1);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 2);
    QCOMPARE(r.core.Notes().active, QStringLiteral("notes/new-2.md"));
    r.core.Refuse(r.core.IdOf(em::disk::kCreateNote), em::disk::kCodeTaken);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 2);

    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("to"), QString(kF2)}});
    r.core.Refuse(r.core.LastId(), em::disk::kCodeTaken);
    QCOMPARE(r.core.Notes().diskError, nr::Word(em::disk::kCodeTaken));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 2);

    r.window.NewNoteAction()->trigger();
    r.core.Refuse(r.core.IdOf(em::disk::kCreateNote), em::disk::kCodeIo);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 3);

    r.window.NewNoteAction()->trigger();
    const QString made = r.core.Notes().active;
    r.core.Reply(r.core.IdOf(em::disk::kCreateNote),
                 {{QStringLiteral("items"), With(Base(), nr::Note({.key = made, .parent = nr::kNotes, .id = QStringLiteral("made")}))}});
    r.core.Refuse(r.core.IdOf(em::disk::kOpenNote), em::disk::kCodeTaken);
    QVERIFY(!r.core.Notes().openNotes.contains(made));
    QCOMPARE(r.core.Notes().diskError, nr::Word(em::disk::kCodeTaken));
    QCOMPARE(r.core.Notes().refusedRequest, nr::Word(em::disk::kOpenNote));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 4);

    r.window.NewNoteAction()->trigger();
    const QString create = r.core.IdOf(em::disk::kCreateNote);
    r.Click(kN3);
    QCOMPARE(r.core.Notes().active, QString(kN3));
    r.core.Refuse(create, em::disk::kCodeTaken);
    QCOMPARE(r.core.Notes().refusedRequest, nr::Word(em::disk::kCreateNote));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 5);
    QCOMPARE(r.core.Notes().active, QString(kN3));

    r.window.NewNoteAction()->trigger();
    const QString first = r.core.Notes().active;
    const QString firstCreate = r.core.IdOf(em::disk::kCreateNote);
    r.window.NewNoteAction()->trigger();
    const QString second = r.core.Notes().active;
    QVERIFY(second != first);
    r.core.Refuse(firstCreate, em::disk::kCodeTaken);
    QCOMPARE(r.core.Notes().active, second);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kNewNote), 8);
    const QString again = r.core.Notes().active;
    QVERIFY(again != first && again != second);
    QVERIFY(r.core.Notes().openNotes.contains(second));
    QVERIFY(r.core.Notes().openNotes.value(again).loading);
}

void WindowTreeTest::MoveOntoAnOpenKey() {
    const QString a = QStringLiteral("notes/a.md");
    const QString b = QStringLiteral("notes/b.md");
    const auto note = [](const QString& key, const QString& id) {
        return nr::Note({.key = key, .parent = nr::kNotes, .id = id, .title = id});
    };
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}}) {
        NotesWindow r;
        QVERIFY(QTest::qWaitForWindowExposed(&r.window));
        r.core.Start(nr::WithRoots({note(from, QStringLiteral("moving")), note(to, QStringLiteral("staying")), N3()}));
        r.Click(from);
        r.core.Opened(r.core.LastId(), from, QStringLiteral("moving text"));
        QCoreApplication::sendPostedEvents();
        r.Click(to);
        const QString stayingOpen = r.core.LastId();
        QCOMPARE(r.Tabs().count(), 2);
        NoteEditor* moving = r.Pane().PageOf(from);
        r.core.Act(em::person_actions::kTrash, {{QStringLiteral("key"), QString(kN3)}});
        r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(from, to)}},
                                       {QStringLiteral("items"), nr::WithRoots({note(to, QStringLiteral("moving"))})}});
        QCOMPARE(r.core.Notes().openNotes.keys(), QStringList{to});
        QVERIFY(!r.core.Notes().openNotes.value(to).loading);
        QCOMPARE(r.core.Notes().active, to);
        r.core.Opened(stayingOpen, to, QStringLiteral("staying text"));
        QCOMPARE(r.Tabs().count(), 1);
        QCOMPARE(r.Pane().PageOf(to), moving);
        QCOMPARE(moving->Text(), QStringLiteral("moving text"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!r.Shows(QStringLiteral("staying text")));
    }

    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(nr::WithRoots({note(a, QStringLiteral("moving")), note(b, QStringLiteral("staying")), N3()}));
    r.Click(b);
    r.core.Opened(r.core.LastId(), b, QStringLiteral("staying text"));
    r.core.Act(em::person_actions::kTrash, {{QStringLiteral("key"), QString(kN3)}});
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(a, b)}},
                                   {QStringLiteral("items"), nr::WithRoots({note(b, QStringLiteral("moving"))})}});
    QVERIFY(r.core.Notes().openNotes.isEmpty());
    QVERIFY(r.core.Notes().active.isEmpty());
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(!r.Shows(QStringLiteral("staying text")));
}

void WindowTreeTest::TrashClosesTheTab() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three text"));
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one text"));
    QCOMPARE(r.Tabs().count(), 2);

    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("Move to trash"))->trigger();
    const QString f1 = QStringLiteral("trash/f1");
    const QString n1 = QStringLiteral("trash/f1/n1.md");
    const QString n2 = QStringLiteral("trash/f1/n2.md");
    QJsonArray items = nr::WithRoots({F2(), N3(), nr::Folder({.key = f1, .parent = nr::kTrash, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}),
                                      nr::Note({.key = n1, .parent = f1, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}),
                                      nr::Note({.key = n2, .parent = f1, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")})});
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kF1, f1), nr::Moved(kN1, n1), nr::Moved(kN2, n2)}},
                                   {QStringLiteral("items"), items}});
    QCOMPARE(r.core.Notes().openNotes.keys(), QStringList{QString(kN3)});
    QCOMPARE(r.core.Notes().active, QString(kN3));
    QCOMPARE(r.Tabs().count(), 1);
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN3));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!r.Shows(QStringLiteral("one text")));

    const std::unique_ptr<QMimeData> mime(r.Pane().Model()->mimeData({r.Src(kN3)}));
    r.Tree().DropAt(r.PointOf(nr::kTrash), mime.get());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.SentNames().last(), nr::Word(em::person_actions::kTrash));
    const QString n3 = QStringLiteral("trash/n3.md");
    items = With(Without(items, kN3), nr::Note({.key = n3, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kN3, n3)}}, {QStringLiteral("items"), items}});
    QVERIFY(r.core.Notes().openNotes.isEmpty());
    QVERIFY(r.core.Notes().active.isEmpty());
    QCOMPARE(r.Tabs().count(), 0);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!r.Shows(QStringLiteral("three text")));
}

void WindowTreeTest::DragMarksOnlyWhereADropIsTaken() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    const QString trashFolder = QStringLiteral("trash/tf");
    const QString inTrashFolder = QStringLiteral("trash/tf/u.md");
    QJsonArray items = With(Full(), nr::Folder({.key = trashFolder, .parent = nr::kTrash, .id = QStringLiteral("tf"), .name = QStringLiteral("Old")}));
    items = With(items, nr::Note({.key = inTrashFolder, .parent = trashFolder, .id = QStringLiteral("u"), .title = QStringLiteral("U")}));
    r.core.Start(items);
    r.core.Scan(Without(items, kN2));
    r.Tree().expandAll();
    const std::unique_ptr<QMimeData> mime(r.Pane().Model()->mimeData({r.Src(kN3)}));
    const auto drag = [&r, &mime](const QModelIndex& at) {
        r.Tree().scrollTo(at);
        QDragMoveEvent event(r.Tree().visualRect(at).center(), Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        r.Tree().MoveDrag(&event);
        return std::pair{event.isAccepted(), r.Tree().MarksADrop()};
    };
    const QModelIndex imported = r.Pane().Proxy()->index(0, 0);
    QCOMPARE(imported.data().toString(), QStringLiteral("Imported"));
    for (const QModelIndex& at : {imported, r.Px(kPdf), r.Px(kN2), r.Px(kTrashed), r.Px(trashFolder), r.Px(inTrashFolder)}) {
        QVERIFY(drag(r.Px(kF2)).first);
        const auto [accepted, marked] = drag(at);
        QVERIFY2(!accepted, qPrintable(at.data().toString()));
        QVERIFY2(!marked, qPrintable(at.data().toString()));
    }
    for (const QModelIndex& at : {r.Px(kF2), r.Px(kN1), r.Px(nr::kTrash)}) {
        const auto [accepted, marked] = drag(at);
        QVERIFY2(accepted, qPrintable(at.data().toString()));
        QVERIFY2(marked && r.Tree().MarksADropOnTheRow(), qPrintable(at.data().toString()));
    }
    QDragMoveEvent outside(r.PointOf(kF2), Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(r.Tree().viewport(), &outside);
    QVERIFY(!outside.isAccepted());
}

void WindowTreeTest::CollapseKeepsTheSelection() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Deep());
    r.Tree().expandAll();
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kDeepNote), QItemSelectionModel::ClearAndSelect);
    QVERIFY(!r.Pane().HintRow().isValid());

    r.Tree().collapse(r.Px(kD2));
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kDeepNote));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kDeepNote)));
    QCOMPARE(r.Pane().HintRow(), r.Px(kD2));
    r.Tree().expand(r.Px(kD2));
    QVERIFY(!r.Pane().HintRow().isValid());
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kDeepNote)));

    const QPoint at = r.PointOf(kD2);
    const auto send = [&r, at](QEvent::Type type, Qt::MouseButtons buttons, quint64 when) {
        QMouseEvent event(type, at, r.Tree().viewport()->mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier);
        event.setTimestamp(when);
        QApplication::sendEvent(r.Tree().viewport(), &event);
    };
    constexpr quint64 kStart = 1000000;
    constexpr quint64 kStep = 20;
    send(QEvent::MouseButtonPress, Qt::LeftButton, kStart);
    send(QEvent::MouseButtonRelease, Qt::NoButton, kStart + kStep);
    send(QEvent::MouseButtonPress, Qt::LeftButton, kStart + 2 * kStep);
    send(QEvent::MouseButtonDblClick, Qt::LeftButton, kStart + 2 * kStep);
    send(QEvent::MouseButtonRelease, Qt::NoButton, kStart + 3 * kStep);
    QVERIFY(!r.Tree().isExpanded(r.Px(kD2)));
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kDeepNote));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kDeepNote)));
    QVERIFY(!r.Tree().selectionModel()->isSelected(r.Px(kD2)));
    QCOMPARE(r.Pane().HintRow(), r.Px(kD2));
    QVERIFY(r.Pane().HintRow() != r.Px(kD1));
    r.Tree().collapse(r.Px(kD1));
    QCOMPARE(r.Pane().HintRow(), r.Px(kD1));
    QVERIFY(r.sent.isEmpty());

    QVERIFY(r.window.TrashAction()->isEnabled());
    r.window.TrashAction()->trigger();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kTrash)});
    QCOMPARE(r.sent.last().args.value(QStringLiteral("key")).toString(), QString(kDeepNote));
    QVERIFY(!r.Tree().isExpanded(r.Px(kD1)));
}

void WindowTreeTest::HintPaintPerTheme() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Deep());
    r.Tree().expandAll();
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kDeepNote), QItemSelectionModel::ClearAndSelect);
    r.Tree().collapse(r.Px(kD2));
    const em::NotesMarkDelegate& delegate = *r.Pane().Delegate();
    constexpr double kMinContrast = 3.0;
    constexpr int kWidth = 200;
    constexpr int kHeight = 24;
    for (const theme::Theme& item : theme::Themes()) {
        theme::Apply(Qapp(), item, 1.0);
        r.Pane().SetTheme(item);
        const theme::TreeHintLook look = theme::TreeHint(item);
        QCOMPARE(look.arrow, theme::Color(item, Role::FgTreeHint));
        QCOMPARE(look.text, theme::Color(item, Role::FgTreeHint));
        QVERIFY(!look.bold);
        QVERIFY(Contrast(look.text, theme::Color(item, Role::BgBar)) >= kMinContrast);
        QVERIFY(Contrast(look.text, theme::Color(item, Role::BgHover)) >= kMinContrast);

        QCOMPARE(delegate.OptionFor(r.Px(kD2)).palette.color(QPalette::Text), look.text);
        QVERIFY(delegate.OptionFor(r.Px(kD1)).palette.color(QPalette::Text) != look.text);

        QImage image(kWidth, kHeight, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionViewItem option;
        option.rect = image.rect();
        option.state = QStyle::State_Enabled | QStyle::State_Active;
        option.widget = &r.Tree();
        delegate.paint(&painter, option, r.Px(kD2));
        painter.end();
        for (const QPoint& corner : {QPoint(0, 0), QPoint(kWidth - 1, 0), QPoint(0, kHeight - 1),
                                      QPoint(kWidth - 1, kHeight - 1)}) {
            QVERIFY(QColor(image.pixel(corner)) != look.arrow);
        }

        const auto arrowShown = [&r, &look](const QString& key) {
            const QRect row = r.Tree().visualRect(r.Px(key));
            const QImage band =
                r.Tree().viewport()->grab(QRect(0, row.top(), r.Tree().viewport()->width(), row.height())).toImage();
            for (int x = 0; x < band.width(); ++x) {
                for (int y = 0; y < band.height(); ++y) {
                    if (QColor(band.pixel(x, y)) == look.arrow) {
                        return true;
                    }
                }
            }
            return false;
        };
        QVERIFY(arrowShown(kD2));
        QVERIFY(!arrowShown(kD1));
    }

    r.Tree().setLayoutDirection(Qt::RightToLeft);
    const theme::TreeHintLook rtlLook = theme::TreeHint(theme::Themes().back());
    const QRect rtlRow = r.Tree().visualRect(r.Px(kD2));
    const QImage rtlBand =
        r.Tree().viewport()->grab(QRect(0, rtlRow.top(), r.Tree().viewport()->width(), rtlRow.height())).toImage();
    bool rtlArrowShown = false;
    for (int x = 0; x < rtlBand.width() && !rtlArrowShown; ++x) {
        for (int y = 0; y < rtlBand.height() && !rtlArrowShown; ++y) {
            rtlArrowShown = QColor(rtlBand.pixel(x, y)) == rtlLook.arrow;
        }
    }
    QVERIFY(rtlArrowShown);
    r.Tree().setLayoutDirection(Qt::LeftToRight);
}

void WindowTreeTest::HintOnAMarkedRowKeepsTheChipsText() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    const QJsonArray items =
        With(Without(Deep(), kDeepNote),
             nr::Note({.key = kDeepNote, .parent = kD3, .id = QStringLiteral("deep"), .title = QStringLiteral("Deep"),
                       .draft = true}));
    r.core.Start(items);
    r.Tree().expandAll();
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kDeepNote), QItemSelectionModel::ClearAndSelect);
    r.Tree().collapse(r.Px(kD2));
    const em::NotesMarkDelegate& delegate = *r.Pane().Delegate();
    for (const theme::Theme& item : theme::Themes()) {
        theme::Apply(Qapp(), item, 1.0);
        r.Pane().SetTheme(item);
        const theme::TreeHintLook look = theme::TreeHint(item);
        QCOMPARE(delegate.OptionFor(r.Px(kD2)).palette.color(QPalette::Text), look.text);
        const QRect row = r.Tree().visualRect(r.Px(kD2));
        const QImage band =
            r.Tree().viewport()->grab(QRect(0, row.top(), r.Tree().viewport()->width(), row.height())).toImage();
        bool arrowShown = false;
        for (int x = 0; x < band.width() && !arrowShown; ++x) {
            for (int y = 0; y < band.height() && !arrowShown; ++y) {
                arrowShown = QColor(band.pixel(x, y)) == look.arrow;
            }
        }
        QVERIFY(arrowShown);
    }
}

void WindowTreeTest::FolderSelectionSurvivesUnrelatedReplies() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kF1);
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kF1));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kF1)));
    QVERIFY(r.core.Notes().active.isEmpty());

    r.core.Scan(Base());
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kF1));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kF1)));
    QVERIFY(r.core.Notes().active.isEmpty());

    r.core.Act(em::person_actions::kSortFolder,
               {{QStringLiteral("key"), QString(kF2)}, {QStringLiteral("sortby"), QStringLiteral("size")},
                {QStringLiteral("order"), QStringLiteral("desc")}});
    r.core.Reply(r.core.LastId(), {{QStringLiteral("items"), Base()}});
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kF1));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kF1)));
    QVERIFY(r.core.Notes().active.isEmpty());
}

void WindowTreeTest::RevealOnActiveChange() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.window.RevealOpenNoteAction()->trigger();
    QVERIFY(r.core.store.settings.revealOpenNote);
    QVERIFY(r.window.RevealOpenNoteAction()->isChecked());
    r.core.Start(Deep());
    r.Tree().expandAll();
    for (const QString& key : {QString(kDeepNote), QString(kN9), QString(kN3)}) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, key);
    }
    QCOMPARE(r.core.Notes().active, QString(kN3));
    r.Tree().collapseAll();

    r.sent.clear();
    r.Tabs().setCurrentWidget(r.TabOf(kDeepNote));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kEditNote)});
    for (const QString& folder : {QString(kD1), QString(kD2), QString(kD3)}) {
        QVERIFY2(r.Tree().isExpanded(r.Px(folder)), qPrintable(folder));
    }
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kDeepNote));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kDeepNote)));
    QVERIFY(r.Tree().viewport()->rect().contains(r.Tree().visualRect(r.Px(kDeepNote))));
    QVERIFY(!r.Pane().HintRow().isValid());

    r.Tree().collapseAll();
    r.sent.clear();
    r.CloseTab(kDeepNote);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
    QCOMPARE(r.core.Notes().active, QString(kN9));
    QVERIFY(r.Tree().isExpanded(r.Px(kF9)));
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kN9));

    r.Tree().collapse(r.Px(kF9));
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kN3), QItemSelectionModel::ClearAndSelect);
    r.core.Scan(With(Without(Deep(), kN3), nr::Note({.key = kN3, .parent = nr::kNotes, .id = QStringLiteral("n3"), .title = QStringLiteral("Renamed")})));
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kN3));
    QVERIFY(!r.Tree().isExpanded(r.Px(kF9)));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
}

void WindowTreeTest::MoveOfTheActiveNoteRevealsNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.window.RevealOpenNoteAction()->trigger();
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    r.Tree().collapse(r.Px(kF1));
    r.Tree().collapse(r.Px(kF2));
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kF1), QItemSelectionModel::ClearAndSelect);
    QVERIFY(!r.Tree().isExpanded(r.Px(kF2)));
    r.sent.clear();
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kF1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString f1 = QStringLiteral("notes/f2/f1");
    const QString n1 = QStringLiteral("notes/f2/f1/n1.md");
    const QString n2 = QStringLiteral("notes/f2/f1/n2.md");
    r.core.Reply(r.core.LastId(),
                 {{QStringLiteral("moved"), QJsonArray{nr::Moved(kF1, f1), nr::Moved(kN1, n1), nr::Moved(kN2, n2)}},
                  {QStringLiteral("items"),
                   nr::WithRoots({F2(), N3(), nr::Folder({.key = f1, .parent = kF2, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}),
                                  nr::Note({.key = n1, .parent = f1, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}),
                                  nr::Note({.key = n2, .parent = f1, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")})})}});
    QCOMPARE(r.core.Notes().active, n1);
    QCOMPARE(KeyOf(r.Tree().currentIndex()), f1);
    QVERIFY(!r.Tree().isExpanded(r.Px(kF2)));
    QVERIFY(!r.Tree().isExpanded(r.Px(f1)));
    QVERIFY(r.sent.isEmpty());
}

void WindowTreeTest::RevealOffChangesNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QVERIFY(!r.window.RevealOpenNoteAction()->isChecked());
    r.core.Start(Deep());
    r.Tree().expandAll();
    for (const QString& key : {QString(kDeepNote), QString(kN9), QString(kN3)}) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, key);
    }
    r.Tree().collapseAll();
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kN3), QItemSelectionModel::ClearAndSelect);
    r.Tabs().setCurrentWidget(r.TabOf(kDeepNote));
    QCOMPARE(r.core.Notes().active, QString(kDeepNote));
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kDeepNote));
    QCOMPARE(r.Pane().HintRow(), r.Px(kD1));
    r.CloseTab(kDeepNote);
    QCOMPARE(r.core.Notes().active, QString(kN9));
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kN9));
    QCOMPARE(r.Pane().HintRow(), r.Px(kF9));
    r.window.NewNoteAction()->trigger();
    const QString create = r.core.IdOf(em::disk::kCreateNote);
    const QString made = r.core.Notes().active;
    for (const QString& folder : {QString(kD1), QString(kF9)}) {
        QVERIFY2(!r.Tree().isExpanded(r.Px(folder)), qPrintable(folder));
    }
    QVERIFY(KeyOf(r.Tree().currentIndex()) != made);
    r.core.Reply(create, {{QStringLiteral("items"), With(Deep(), nr::Note({.key = made, .parent = nr::kNotes,
                                                                            .id = QStringLiteral("new-1"),
                                                                            .title = QStringLiteral("Untitled")}))}});
    QCOMPARE(KeyOf(r.Tree().currentIndex()), made);
    QVERIFY(made != QString(kN3));
}

void WindowTreeTest::SelectOnActiveChangeSettingOff() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QVERIFY(!r.window.RevealOpenNoteAction()->isChecked());
    r.core.Start(Deep());
    r.Tree().expandAll();
    for (const QString& key : {QString(kN9), QString(kDeepNote)}) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, key);
    }
    r.Tree().collapseAll();
    r.Tree().expand(r.Px(kF9));

    r.sent.clear();
    r.Tabs().setCurrentWidget(r.TabOf(kN9));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kEditNote)});
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kN9));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kN9)));
    QVERIFY(r.Tree().viewport()->rect().contains(r.Tree().visualRect(r.Px(kN9))));
    QVERIFY(!r.Pane().HintRow().isValid());
    for (const QString& folder : {QString(kD1), QString(kD2), QString(kD3)}) {
        QVERIFY2(!r.Tree().isExpanded(r.Px(folder)), qPrintable(folder));
    }

    r.sent.clear();
    r.Tabs().setCurrentWidget(r.TabOf(kDeepNote));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kEditNote)});
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kDeepNote));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kDeepNote)));
    QCOMPARE(r.Pane().HintRow(), r.Px(kD1));
    for (const QString& folder : {QString(kD1), QString(kD2), QString(kD3)}) {
        QVERIFY2(!r.Tree().isExpanded(r.Px(folder)), qPrintable(folder));
    }
}

void WindowTreeTest::RevealSettingIsSaved() {
    {
        App app(Qapp(), TestPaths());
        app.Start();
        QVERIFY(!app.window().RevealOpenNoteAction()->isChecked());
        app.window().RevealOpenNoteAction()->trigger();
        QVERIFY(app.state().settings.revealOpenNote);
        QCOMPARE(IniValue(TestPaths(), QStringLiteral("reveal_open_note")).toString(), QStringLiteral("true"));
        QVERIFY(app.StopNotes());
    }
    {
        App app(Qapp(), TestPaths());
        app.Start();
        QVERIFY(app.state().settings.revealOpenNote);
        QVERIFY(app.window().RevealOpenNoteAction()->isChecked());
        QVERIFY(app.StopNotes());
    }
    init();
    WriteIni(TestPaths(), {{QStringLiteral("reveal_open_note"), QStringLiteral("maybe")}});
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(!app.state().settings.revealOpenNote);
    QVERIFY(!app.window().RevealOpenNoteAction()->isChecked());
    QVERIFY(app.StopNotes());
}

void WindowTreeTest::RestoreTabsSettingIsSavedAndOnlyFalseIsOff() {
    {
        App app(Qapp(), TestPaths());
        app.Start();
        QVERIFY(app.window().RestoreTabsAction()->isChecked());
        app.window().RestoreTabsAction()->trigger();
        QVERIFY(!app.state().settings.restoreTabs);
        QCOMPARE(IniValue(TestPaths(), QStringLiteral("restore_tabs")).toString(), QStringLiteral("false"));
        QVERIFY(app.StopNotes());
    }
    {
        App app(Qapp(), TestPaths());
        app.Start();
        QVERIFY(!app.state().settings.restoreTabs);
        QVERIFY(!app.window().RestoreTabsAction()->isChecked());
        QVERIFY(app.StopNotes());
    }
    init();
    WriteIni(TestPaths(), {{QStringLiteral("restore_tabs"), QStringLiteral("maybe")}});
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(app.state().settings.restoreTabs);
    QVERIFY(app.window().RestoreTabsAction()->isChecked());
    QVERIFY(app.StopNotes());
}

void WindowTreeTest::TabsFollowOpenOrder() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    for (const QString& key : {QString(kN3), QString(kN1), QString(kN2)}) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, key);
    }
    const auto texts = [&r] {
        QStringList shown;
        for (int i = 0; i < r.Tabs().count(); ++i) {
            shown.append(r.Tabs().tabText(i));
        }
        return shown;
    };
    QCOMPARE(texts(), (QStringList{QStringLiteral("Three"), QStringLiteral("One"), QStringLiteral("Two")}));
    QVERIFY(!r.Tabs().isMovable());
    r.Tabs().setCurrentWidget(r.TabOf(kN3));
    r.CloseTab(kN3);
    QCOMPARE(r.core.Notes().active, QString(kN1));
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN1));
    QCOMPARE(texts(), (QStringList{QStringLiteral("One"), QStringLiteral("Two")}));
}

void WindowTreeTest::DuplicateFromATab() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    for (const QString& key : {QString(kN1), QString(kN3)}) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, key);
    }
    r.sent.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN1);
    QCOMPARE(Texts(*menu),
             (QStringList{QStringLiteral("Duplicate"), QStringLiteral("Copy"), QStringLiteral("Move to trash"),
                          QStringLiteral("Discard changes"), QStringLiteral("Restore"), QStringLiteral("Show changes"),
                          QStringLiteral("Show in tree")}));
    ActionOf(*menu, QStringLiteral("Duplicate"))->trigger();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDuplicate)});
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("key"), QString(kN1)}}));
    const QString copy = QStringLiteral("notes/f1/new-1.md");
    QCOMPARE(r.core.Notes().active, copy);
    QCOMPARE(r.core.Notes().openOrder, (QList<QString>{QString(kN1), copy, QString(kN3)}));
    QCOMPARE(r.Tabs().indexOf(r.TabOf(kN1)), 0);
    QCOMPARE(r.Tabs().indexOf(r.TabOf(copy)), 1);
    QCOMPARE(r.Tabs().indexOf(r.TabOf(kN3)), 2);
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(copy));
    QCOMPARE(r.core.outbox.disk.at(r.core.outbox.disk.size() - 2).value(QStringLiteral("verb")).toString(),
             nr::Word(em::disk::kDuplicate));
    QCOMPARE(r.core.LastVerb(), nr::Word(em::disk::kOpenNote));

    QLabel* chip = r.Pane().FlashOf(kN1);
    QVERIFY(chip != nullptr);
    QCOMPARE(chip->property("status").toString(), QStringLiteral("attention"));
    auto* timer = chip->findChild<QTimer*>();
    QVERIFY(timer != nullptr && timer->isActive());
    QCOMPARE(timer->intervalAsDuration(), em::NotesPane::kFlash);
    timer->start(0);
    QVERIFY(QTest::qWaitFor([&r] { return r.Pane().FlashOf(kN1) == nullptr; }));

    const std::unique_ptr<QMenu> again = r.Pane().TabMenuAt(kN1);
    ActionOf(*again, QStringLiteral("Duplicate"))->trigger();
    const QPointer<QLabel> second(r.Pane().FlashOf(kN1));
    QVERIFY(!second.isNull());
    r.CloseTab(kN1);
    QVERIFY(r.Pane().FlashOf(kN1) == nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(second.isNull());

    const std::unique_ptr<QMenu> tree = r.Pane().MenuAt(r.Px(kN2));
    ActionOf(*tree, QStringLiteral("Duplicate"))->trigger();
    QCOMPARE(r.core.Notes().openOrder.last(), r.core.Notes().active);
    QVERIFY(r.Pane().FlashOf(kN2) == nullptr);
    QCOMPARE(r.Tabs().indexOf(r.TabOf(r.core.Notes().active)), r.Tabs().count() - 1);
}

void WindowTreeTest::TabMenuShowInTree() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Deep());
    r.Tree().expandAll();
    r.Click(kDeepNote);
    r.core.Opened(r.core.LastId(), kDeepNote, QStringLiteral("deep"));
    r.Tree().collapseAll();
    r.Tree().selectionModel()->setCurrentIndex(r.Px(kN3), QItemSelectionModel::ClearAndSelect);
    r.sent.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kDeepNote);
    ActionOf(*menu, QStringLiteral("Show in tree"))->trigger();
    for (const QString& folder : {QString(kD1), QString(kD2), QString(kD3)}) {
        QVERIFY2(r.Tree().isExpanded(r.Px(folder)), qPrintable(folder));
    }
    QCOMPARE(KeyOf(r.Tree().currentIndex()), QString(kDeepNote));
    QVERIFY(r.Tree().selectionModel()->isSelected(r.Px(kDeepNote)));
    QVERIFY(r.Tree().viewport()->rect().contains(r.Tree().visualRect(r.Px(kDeepNote))));
    QVERIFY(r.sent.isEmpty());
}

void WindowTreeTest::TabMenuItemChangedSendsNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN1);
    r.core.Scan(With(Without(Base(), kN1), nr::Note({.key = kN1, .parent = kF1, .id = QStringLiteral("other"), .title = QStringLiteral("One")})));
    r.sent.clear();
    ActionOf(*menu, QStringLiteral("Duplicate"))->trigger();
    ActionOf(*menu, QStringLiteral("Move to trash"))->trigger();
    QVERIFY(r.sent.isEmpty());
}

void WindowTreeTest::MarkedRowShowsNoHover() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.core.Scan(Without(Base(), kN3));
    const em::NotesMarkDelegate& delegate = *r.Pane().Delegate();
    const QStyle::State hovered = QStyle::State_Enabled | QStyle::State_MouseOver;

    for (const theme::Theme& item : theme::Themes()) {
        theme::Apply(Qapp(), item, 1.0);
        r.Pane().SetTheme(item);
        const auto paint = [&r, &delegate, hovered](const QString& key) {
            constexpr int kWidth = 200;
            constexpr int kHeight = 24;
            QImage image(kWidth, kHeight, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            QStyleOptionViewItem option;
            option.rect = image.rect();
            option.state = hovered | QStyle::State_Active;
            option.widget = &r.Tree();
            delegate.paint(&painter, option, r.Px(key));
            painter.end();
            return QColor(image.pixel(kWidth - 4, kHeight / 2));
        };
        QCOMPARE(paint(kN3), theme::Color(item, Role::CDanger));
        QCOMPARE(paint(kN1), theme::Color(item, Role::BgHover));
    }
    QVERIFY(!delegate.OptionFor(r.Px(kN3), hovered).state.testFlag(QStyle::State_MouseOver));
    QVERIFY(delegate.OptionFor(r.Px(kN1), hovered).state.testFlag(QStyle::State_MouseOver));
    const QStyle::State selected = QStyle::State_Enabled | QStyle::State_Selected;
    QVERIFY(delegate.OptionFor(r.Px(kN3), selected).state.testFlag(QStyle::State_Selected));
}

void WindowTreeTest::MenusPerKind() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Full());
    r.core.Scan(Without(Full(), kN2));
    const auto texts = [&r](const QModelIndex& at) { return Texts(*r.Pane().MenuAt(at)); };
    QCOMPARE(texts(r.Px(kN1)), (QStringList{QStringLiteral("Duplicate"), QStringLiteral("Copy"),
                                            QStringLiteral("Show changes"), QStringLiteral("Move to trash")}));
    QCOMPARE(texts(r.Px(kF1)), (QStringList{QStringLiteral("New note"), QStringLiteral("New folder"), QStringLiteral("Rename"),
                                            QStringLiteral("Sort by"), QStringLiteral("Move to trash")}));
    QCOMPARE(texts(r.Px(kPdf)), QStringList{QStringLiteral("Move to trash")});
    QCOMPARE(texts(r.Px(kTrashed)), (QStringList{QStringLiteral("Restore"), QStringLiteral("Delete forever")}));
    QCOMPARE(texts(r.Px(nr::kTrash)), QStringList{QStringLiteral("Empty trash")});
    QCOMPARE(texts(r.Px(kN2)), QStringList{QStringLiteral("Remove from list")});
    QCOMPARE(texts({}), (QStringList{QStringLiteral("New note"), QStringLiteral("New folder"), QStringLiteral("Sort by")}));
    QVERIFY(texts(r.Pane().Proxy()->index(0, 0)).isEmpty());  

    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    QMenu* sort = ActionOf(*folder, QStringLiteral("Sort by"))->menu();
    QCOMPARE(Texts(*sort), (QStringList{QStringLiteral("Name"), QStringLiteral("Created"), QStringLiteral("Modified"),
                                        QStringLiteral("Size"), QString(), QStringLiteral("Ascending"),
                                        QStringLiteral("Descending")}));
    QVERIFY(ActionOf(*sort, QStringLiteral("Modified"))->isChecked());
    QVERIFY(ActionOf(*sort, QStringLiteral("Descending"))->isChecked());
    ActionOf(*sort, QStringLiteral("Size"))->trigger();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kSortFolder)});
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("key"), QString(kF1)}, {QStringLiteral("sortby"), QStringLiteral("size")},
                                              {QStringLiteral("order"), QStringLiteral("desc")}}));
    QCOMPARE(r.core.LastVerb(), nr::Word(em::disk::kSortFolder));

    const QList<std::pair<QString, std::pair<QString, std::string_view>>> cases{
        {QString(kN1), {QStringLiteral("Duplicate"), em::person_actions::kDuplicate}},
        {QString(kPdf), {QStringLiteral("Move to trash"), em::person_actions::kTrash}},
        {QString(kTrashed), {QStringLiteral("Restore"), em::person_actions::kRestore}},
        {QString(kN2), {QStringLiteral("Remove from list"), em::person_actions::kRemoveGone}},
    };
    for (const auto& [key, action] : cases) {
        r.sent.clear();
        const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(key));
        ActionOf(*menu, action.first)->trigger();
        QCOMPARE(r.SentNames(), QStringList{nr::Word(action.second)});
        QCOMPARE(r.sent.last().args.value(QStringLiteral("key")).toString(), key);
    }
    r.sent.clear();
    const std::unique_ptr<QMenu> root = r.Pane().MenuAt({});
    ActionOf(*ActionOf(*root, QStringLiteral("Sort by"))->menu(), QStringLiteral("Descending"))->trigger();
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("key"), QStringLiteral("notes")}, {QStringLiteral("sortby"), QStringLiteral("name")},
                                              {QStringLiteral("order"), QStringLiteral("desc")}}));
}

void WindowTreeTest::CopyFromATabPutsTheOpenNotesTextOnTheClipboard() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral(" world"));
    r.requests.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN3);
    ActionOf(*menu, QStringLiteral("Copy"))->trigger();
    QVERIFY(r.requests.isEmpty());
    QCOMPARE(QGuiApplication::clipboard()->text(QClipboard::Clipboard), QStringLiteral("hello world"));
}

void WindowTreeTest::CopyFromTheTreeOnAClosedNoteRoundTripsThroughReadNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.requests.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN1));
    ActionOf(*menu, QStringLiteral("Copy"))->trigger();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kReadNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN1));
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                  {QStringLiteral("key"), QString(kN1)}, {QStringLiteral("hash"), QStringLiteral("h1")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("closed note text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(QGuiApplication::clipboard()->text(QClipboard::Clipboard), QStringLiteral("closed note text"));
}

void WindowTreeTest::TypingInSearchSendsSearchNotesAndFiltersTheTree() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    auto* empty = r.window.findChild<QLabel*>(QStringLiteral("coverEmpty"));
    r.requests.clear();
    auto* search = r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    search->setText(QStringLiteral("hello"));
    r.window.FireSearchTimerForTest();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSearchNotes)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("query")).toString(), QStringLiteral("hello"));
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{QString(kN1)}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Px(kN1).isValid());
    QVERIFY(!r.Px(kN3).isValid());
    QVERIFY(!empty->isVisible());
    search->setText(QStringLiteral("zzz"));
    r.window.FireSearchTimerForTest();
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{}}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(empty->text(), QStringLiteral("No matches"));
    QVERIFY(empty->isVisible());
    r.requests.clear();
    search->setText(QString());
    QVERIFY(r.requests.isEmpty());
    QVERIFY(r.Px(kN1).isValid());
    QVERIFY(r.Px(kN3).isValid());
    QVERIFY(!empty->isVisible());
}

void WindowTreeTest::SearchDropsAReplyAfterClearOrASupersedingQuery() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    auto* search = r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));

    r.requests.clear();
    search->setText(QStringLiteral("hello"));
    r.window.FireSearchTimerForTest();
    const QString clearedId = r.LastRequestId();
    search->setText(QString());
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), clearedId}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{QString(kN1)}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Px(kN1).isValid());
    QVERIFY(r.Px(kN3).isValid());

    r.requests.clear();
    search->setText(QStringLiteral("a"));
    r.window.FireSearchTimerForTest();
    const QString oldId = r.LastRequestId();
    search->setText(QStringLiteral("ab"));
    r.window.FireSearchTimerForTest();
    const QString newId = r.LastRequestId();
    QVERIFY(oldId != newId);
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), newId}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{QString(kN3)}}});
    QCoreApplication::sendPostedEvents();
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), oldId}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{QString(kN1)}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Px(kN3).isValid());
    QVERIFY(!r.Px(kN1).isValid());
}

void WindowTreeTest::SearchResendsAfterATreeChange() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    auto* search = r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    search->setText(QStringLiteral("hello"));
    r.window.FireSearchTimerForTest();
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{QString(kN1)}}});
    QCoreApplication::sendPostedEvents();
    r.requests.clear();
    r.core.Scan(Without(Base(), kN2));
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSearchNotes)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("query")).toString(), QStringLiteral("hello"));
}

void WindowTreeTest::SearchClearsAtAStop() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    auto* search = r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    search->setText(QStringLiteral("hello"));
    r.window.FireSearchTimerForTest();
    r.Pane().TakeSearchReply(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                         {QStringLiteral("keys"), QJsonArray{QString(kN1)}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.Px(kN3).isValid());

    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(search->text().isEmpty());
    QVERIFY(!r.Pane().Proxy()->IsSearching());
}

void WindowTreeTest::CopyOnALoadingTabRoundTripsThroughReadNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.requests.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN3);
    ActionOf(*menu, QStringLiteral("Copy"))->trigger();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kReadNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
}

namespace {
const Area kArea{&MakeArea<WindowTreeTest>};
}  

}  

#include "window_tree_test.moc"
