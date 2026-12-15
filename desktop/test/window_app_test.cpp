
#include "test/window_rig.h"

namespace window_rig {

class WindowAppTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void MenuItemChangedSendsNothing();
    void DialogItemChangedDuring();
    void NameDialog();
    void ConfirmNoYes();
    void FileNewAtRootWhatever();
    void DropOnViewport();
    void MarkPaintPerTheme();
    void FileTrashFollowsCurrent();
    void WindowLogsKeysNoTitles();
    void AppWiresTreeTabsAndText();
    void AppKeeperLinesReachTheStore();
    void AppKeeperEndIsKeeperGone();
    void AppStateDirOnlyWhenSet();
    void BeforeScanInputIsOffAfterTabsOpenInOrderWithActive();
    void MarkedKeyLeftOutFirstOpenedIsActiveOthersLeftOutKeysOpen();
    void FileUnchangedUntilRestoreOpensTabs();
    void RestoreOpensEachKeyOnceAndNeverRunsTwice();
    void OpenCloseSwitchAndMoveEachUpdateTheFile();
    void MessengerStopDoesNotChangeTheFile();
    void QuitDoesNotChangeTheFile();
    void RestoreTabsOffDeletesFileOnAgainWritesAtOnce();
    void SecondLaunchShowsTheWindowUntilQuit();
    void RestoreTabsOffAtLaunchThenOnWritesAtOnce();
    void TimeoutEnablesInputWithBannerLaterScanFillsTreeOpensNoTabs();
};

constexpr QLatin1StringView kTabA{"notes/20261001-080000-a001.md"};
constexpr QLatin1StringView kTabB{"notes/20261001-080000-a002.md"};
constexpr QLatin1StringView kTabC{"notes/20261001-080000-a003.md"};
constexpr QLatin1StringView kTabMissing{"notes/20261001-080000-9999.md"};
constexpr QLatin1StringView kTabTrashed{"trash/20261001-080000-a004.md"};
constexpr QLatin1StringView kTabSubFolder{"notes/20261001-090000-b7c1"};
constexpr QLatin1StringView kTabAMoved{"notes/20261001-090000-b7c1/20261001-080000-a001.md"};

namespace {

void WriteNote(const Paths& paths, const QString& relPath, const QByteArray& text) {
    const QString abs = paths.dataDir + QLatin1Char('/') + relPath;
    QVERIFY(QDir().mkpath(QFileInfo(abs).absolutePath()));
    QFile file(abs);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(text), static_cast<qint64>(text.size()));
}

void WriteFolderMarker(const Paths& paths, const QString& relPath, const QString& name) {
    WriteNote(paths, relPath + QStringLiteral("/.haoma-notes-folder"), ("name=" + name + "\n").toUtf8());
}

QString TabsFilePath(const Paths& paths) { return paths.stateDir + QStringLiteral("/open-tabs"); }

void WriteTabsFile(const Paths& paths, const QStringList& keys, const QString& active) {
    QVERIFY(QDir().mkpath(paths.stateDir));
    const haoma::desktop::OpenTabs tabs(TabsFilePath(paths));
    QVERIFY(tabs.Write(keys, active));
}

haoma::desktop::OpenTabsRead ReadTabsFile(const Paths& paths) {
    const haoma::desktop::OpenTabs tabs(TabsFilePath(paths));
    return tabs.Read();
}

QByteArray TabsFileBytes(const Paths& paths) {
    QFile file(TabsFilePath(paths));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

}  

void WindowAppTest::MenuItemChangedSendsNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    const std::unique_ptr<QMenu> one = r.Pane().MenuAt(r.Px(kN1));
    r.core.Scan(With(Without(Base(), kN1), nr::Note({.key = kN1, .parent = kF1, .id = QStringLiteral("other"), .title = QStringLiteral("One")})));
    ActionOf(*one, QStringLiteral("Duplicate"))->trigger();
    QVERIFY(r.sent.isEmpty());
    const std::unique_ptr<QMenu> three = r.Pane().MenuAt(r.Px(kN3));
    r.core.Scan(Without(Base(), kN3));
    ActionOf(*three, QStringLiteral("Move to trash"))->trigger();
    QVERIFY(r.sent.isEmpty());
    const std::unique_ptr<QMenu> two = r.Pane().MenuAt(r.Px(kN2));
    const QString moved = QStringLiteral("notes/f2/n2.md");
    r.core.Scan(With(Without(Base(), kN2), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")})));
    ActionOf(*two, QStringLiteral("Duplicate"))->trigger();
    QVERIFY(r.sent.isEmpty());
    const std::unique_ptr<QMenu> again = r.Pane().MenuAt(r.Px(moved));
    ActionOf(*again, QStringLiteral("Duplicate"))->trigger();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDuplicate)});
}

void WindowAppTest::DialogItemChangedDuring() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Full());
    r.ask->names = {QStringLiteral("New name")};
    r.ask->during = [&r] { r.core.Scan(Without(Without(Without(Full(), kF1), kN1), kN2)); };
    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("Rename"))->trigger();
    QCOMPARE(r.ask->asked, QList<em::NotesQuestion>{em::NotesQuestion::Rename});
    QCOMPARE(r.ask->currents, QStringList{QStringLiteral("Alpha")});
    QVERIFY(r.sent.isEmpty());

    r.ask->during = [&r] { r.core.Scan(Without(Full(), kTrashed)); };
    const std::unique_ptr<QMenu> trashed = r.Pane().MenuAt(r.Px(kTrashed));
    ActionOf(*trashed, QStringLiteral("Delete forever"))->trigger();
    QVERIFY(r.sent.isEmpty());
}

void WindowAppTest::NameDialog() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.ask->names = {std::nullopt, QString()};
    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("New folder"))->trigger();
    QVERIFY(r.sent.isEmpty());
    ActionOf(*folder, QStringLiteral("New folder"))->trigger();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kNewFolder)});
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("parent"), QString(kF1)}, {QStringLiteral("name"), QString()}}));
    QCOMPARE(r.core.LastVerb(), nr::Word(em::disk::kCreateFolder));
    const QString made = QStringLiteral("notes/f1/nf");
    r.core.Reply(r.core.LastId(), {{QStringLiteral("items"), With(Base(), nr::Folder({.key = made, .parent = kF1, .id = QStringLiteral("nf")}))}});
    QCOMPARE(r.Px(made).data().toString(), QStringLiteral("Untitled folder"));
    QCOMPARE(r.ask->asked, (QList<em::NotesQuestion>{em::NotesQuestion::NewFolder, em::NotesQuestion::NewFolder}));
}

void WindowAppTest::ConfirmNoYes() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Full());
    r.ask->yes = false;
    const std::unique_ptr<QMenu> trashed = r.Pane().MenuAt(r.Px(kTrashed));
    ActionOf(*trashed, QStringLiteral("Delete forever"))->trigger();
    const std::unique_ptr<QMenu> trash = r.Pane().MenuAt(r.Px(nr::kTrash));
    ActionOf(*trash, QStringLiteral("Empty trash"))->trigger();
    QVERIFY(r.sent.isEmpty());
    QCOMPARE(r.ask->asked, (QList<em::NotesQuestion>{em::NotesQuestion::DeleteForever, em::NotesQuestion::EmptyTrash}));
    r.ask->yes = true;
    ActionOf(*trashed, QStringLiteral("Delete forever"))->trigger();
    ActionOf(*trash, QStringLiteral("Empty trash"))->trigger();
    QCOMPARE(r.SentNames(), (QStringList{nr::Word(em::person_actions::kDeleteForever), nr::Word(em::person_actions::kEmptyTrash)}));
    QCOMPARE(r.sent.first().args.value(QStringLiteral("key")).toString(), QString(kTrashed));
}

void WindowAppTest::FileNewAtRootWhatever() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().setCurrentIndex(r.Px(kF1));
    r.window.NewNoteAction()->trigger();
    QCOMPARE(r.sent.last().args, QJsonObject());
    QVERIFY(r.core.Notes().openNotes.contains(QStringLiteral("notes/new-1.md")));
    r.ask->names = {QStringLiteral("X")};
    r.window.NewFolderAction()->trigger();
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("parent"), QStringLiteral("notes")}, {QStringLiteral("name"), QStringLiteral("X")}}));
    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("New note"))->trigger();
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("folder"), QString(kF1)}}));
    QVERIFY(r.core.Notes().openNotes.contains(QStringLiteral("notes/f1/new-2.md")));
}

void WindowAppTest::DropOnViewport() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    const std::unique_ptr<QMimeData> mime(r.Pane().Model()->mimeData({r.Src(kN1)}));
    QVERIFY(mime != nullptr);
    const QPoint onBeta = r.PointOf(kF2);

    QDragEnterEvent enter(onBeta, Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(r.Tree().viewport(), &enter);
    QVERIFY(!enter.isAccepted());
    QDragMoveEvent move(onBeta, Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(r.Tree().viewport(), &move);
    QVERIFY(!move.isAccepted());
    QDropEvent drop(QPointF(onBeta), Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(r.Tree().viewport(), &drop);
    QVERIFY(r.sent.isEmpty());

    QCOMPARE(r.Tree().TargetAt(r.PointOf(kN2), mime.get()).action, em::NotesDrop::None);
    QCOMPARE(r.Tree().TargetAt(onBeta, mime.get()).action, em::NotesDrop::Move);
    r.Tree().DropAt(r.PointOf(kF2), mime.get());
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kMove)});
    QCOMPARE(r.sent.last().args, (QJsonObject{{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}}));
    QCOMPARE(KeyOf(r.Src(kN1).parent()), QString(kF1));

    r.sent.clear();
    QMimeData stale;
    stale.setData(NotesTreeModel::kMimeType, R"([{"key":"notes/f1/n1.md","id":"other"}])");
    r.Tree().DropAt(r.PointOf(kF2), &stale);
    QVERIFY(r.sent.isEmpty());
    r.Tree().DropAt(r.PointOf(nr::kTrash), mime.get());
    QVERIFY(r.sent.isEmpty());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kTrash)});
}

void WindowAppTest::MarkPaintPerTheme() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.core.Scan(Without(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}), kN3));
    for (const theme::Theme& item : theme::Themes()) {
        r.Pane().SetTheme(item);
        const em::NotesMarkDelegate& delegate = *r.Pane().Delegate();
        const QStyleOptionViewItem gone = delegate.OptionFor(r.Px(kN3));
        QCOMPARE(gone.backgroundBrush.color(), theme::Color(item, Role::CDanger));
        QCOMPARE(gone.palette.color(QPalette::Text), theme::Color(item, Role::FgOnStatus));
        const QStyleOptionViewItem note = delegate.OptionFor(r.Px(kN1));
        const QStyleOptionViewItem plainNote = delegate.OptionFor(r.Px(kN2));
        QCOMPARE(note.backgroundBrush.style(), Qt::NoBrush);
        QCOMPARE(note.palette.color(QPalette::Text), plainNote.palette.color(QPalette::Text));
        QCOMPARE(delegate.OptionFor(r.Px(kF1)).backgroundBrush.style(), Qt::NoBrush);
        const QStyleOptionViewItem trash = delegate.OptionFor(r.Px(nr::kTrash));
        QCOMPARE(trash.backgroundBrush.style(), Qt::NoBrush);
        QCOMPARE(trash.palette.color(QPalette::Text), theme::Color(item, Role::FgDim));
        QCOMPARE(plainNote.backgroundBrush.style(), Qt::NoBrush);
    }
    QCOMPARE(r.Tree().itemDelegate(), r.Pane().Delegate());
}

void WindowAppTest::FileTrashFollowsCurrent() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Full());
    r.core.Scan(Without(Full(), kN2));
    QVERIFY(!r.window.TrashAction()->isEnabled());
    for (const QString& key : {QString(nr::kTrash), QString(kTrashed), QString(kN2)}) {
        r.Tree().setCurrentIndex(r.Px(key));
        QVERIFY2(!r.window.TrashAction()->isEnabled(), qPrintable(key));
    }
    r.Tree().setCurrentIndex(r.Pane().Proxy()->index(0, 0));  
    QVERIFY(!r.window.TrashAction()->isEnabled());
    r.Tree().setCurrentIndex(r.Px(kPdf));
    QVERIFY(r.window.TrashAction()->isEnabled());
    r.Tree().setCurrentIndex(r.Px(kN1));
    QVERIFY(r.window.TrashAction()->isEnabled());
    r.window.TrashAction()->trigger();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kTrash)});
    QCOMPARE(r.sent.last().args.value(QStringLiteral("key")).toString(), QString(kN1));
}

void WindowAppTest::WindowLogsKeysNoTitles() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    ClearWindowLines();
    const QtMessageHandler before = qInstallMessageHandler(KeepWindowLine);
    r.core.Start(nr::WithRoots({nr::Folder({.key = kF1, .parent = nr::kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("SECRET-NAME")}),
                                nr::Note({.key = kN3, .parent = nr::kNotes, .id = QStringLiteral("n3"), .title = QStringLiteral("SECRET-TITLE")})}));
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("SECRET-TEXT"));
    r.ask->names = {QStringLiteral("SECRET-TYPED")};
    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("Rename"))->trigger();
    const std::unique_ptr<QMimeData> mime(r.Pane().Model()->mimeData({r.Src(kN3)}));
    r.Tree().DropAt(r.PointOf(kF1), mime.get());
    qInstallMessageHandler(before);
    QLoggingCategory::setFilterRules(QString());
    const QStringList lines = WindowLinesNow();
    QVERIFY(std::ranges::any_of(lines, [](const QString& line) { return line.contains(QStringLiteral("notes/n3.md")); }));
    for (const QString& line : lines) {
        QVERIFY2(!line.contains(QStringLiteral("SECRET")), qPrintable(line));
    }
}

void WindowAppTest::AppWiresTreeTabsAndText() {
    App app(Qapp(), TestPaths());
    app.Start();
    em::NotesPane& pane = app.window().Notes();
    QVERIFY(QTest::qWaitFor([&pane] { return pane.Proxy()->rowCount() > 0; }));
    QVERIFY(pane.Model()->IndexOf(QStringLiteral("trash")).isValid());
    app.window().NewNoteAction()->trigger();
    const QString made = app.state().coverNotes.active;
    QVERIFY(!made.isEmpty());
    QVERIFY(QTest::qWaitFor([&pane, &made] {
        return pane.PageOf(made) != nullptr && pane.PageOf(made)->Text().contains(QStringLiteral("Untitled"));
    }));
    QVERIFY(QTest::qWaitFor([&pane, &made] { return pane.Model()->IndexOf(made).isValid(); }));
    QVERIFY(app.StopNotes());
}

namespace {

KeeperLink::Options FakeKeeper(const QTemporaryDir& dir, const QByteArray& body) {
    const QString path = dir.filePath(QStringLiteral("fake-keeper.sh"));
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write("#!/bin/sh\n" + body);
        file.close();
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    KeeperLink::Options options;
    options.program = path;
    return options;
}

}  

void WindowAppTest::AppKeeperLinesReachTheStore() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    App app(Qapp(), TestPaths(),
            FakeKeeper(dir, R"({ echo '{"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"}'; cat >/dev/null; })"
                            "\n"));
    QVERIFY(app.state().lock.mode.isEmpty());
    app.Start();
    QVERIFY(QTest::qWaitFor([&app] { return app.state().lock.mode == QLatin1StringView("hard-lock"); }));
    QVERIFY(app.state().lock.vaultExists);
    app.CloseKeeper();
    QVERIFY(app.StopNotes());
    QVERIFY(app.WaitKeeper());
    QVERIFY(!app.state().session.keeperGone);
}

void WindowAppTest::AppKeeperEndIsKeeperGone() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        App app(Qapp(), TestPaths(), FakeKeeper(dir, "exit 1\n"));
        app.Start();
        QVERIFY(QTest::qWaitFor([&app] { return app.state().session.keeperGone; }));
        QVERIFY(app.StopNotes());
    }
    KeeperLink::Options missing;
    missing.program = dir.filePath(QStringLiteral("no-such-keeper"));
    App app(Qapp(), TestPaths(), missing);
    app.Start();
    QVERIFY(QTest::qWaitFor([&app] { return app.state().session.keeperGone; }));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::AppStateDirOnlyWhenSet() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        App app(Qapp(), TestPaths(), FakeKeeper(dir, "exit 1\n"));
        app.Start();
        QCOMPARE(app.state().status.stateDir, QDir(TestPaths().stateDir).absolutePath());
        QVERIFY(QTest::qWaitFor([&app] { return app.state().session.keeperGone; }));
        QVERIFY(app.StopNotes());
    }
    Paths unset = TestPaths();
    unset.stateDir.clear();
    App app(Qapp(), unset, FakeKeeper(dir, "exit 1\n"));
    app.Start();
    QVERIFY(app.state().status.stateDir.isEmpty());
    QVERIFY(QTest::qWaitFor([&app] { return app.state().session.keeperGone; }));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::BeforeScanInputIsOffAfterTabsOpenInOrderWithActive() {
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteNote(TestPaths(), QString(kTabC), "# C\n");
    WriteTabsFile(TestPaths(), {QString(kTabC), QString(kTabA), QString(kTabB)}, QString(kTabA));
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(!app.window().centralWidget()->isEnabled());
    QVERIFY(!app.window().menuBar()->isEnabled());
    QVERIFY(WaitForInputEnabled(app));
    QVERIFY(app.window().menuBar()->isEnabled());
    QCOMPARE(app.state().coverNotes.openOrder, (QList<QString>{QString(kTabC), QString(kTabA), QString(kTabB)}));
    QCOMPARE(app.state().coverNotes.active, QString(kTabA));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::MarkedKeyLeftOutFirstOpenedIsActiveOthersLeftOutKeysOpen() {
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteFolderMarker(TestPaths(), QString(kTabSubFolder), QStringLiteral("Sub"));
    WriteNote(TestPaths(), QString(kTabTrashed), "# T\n");
    WriteTabsFile(TestPaths(), {QString(kTabB), QString(kTabMissing), QString(kTabSubFolder), QString(kTabA), QString(kTabTrashed)},
                  QString(kTabMissing));
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    QCOMPARE(app.state().coverNotes.openOrder, (QList<QString>{QString(kTabB), QString(kTabA)}));
    QCOMPARE(app.state().coverNotes.active, QString(kTabB));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::FileUnchangedUntilRestoreOpensTabs() {
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteTabsFile(TestPaths(), {QString(kTabA), QString(kTabB)}, QString(kTabB));
    const QByteArray before = TabsFileBytes(TestPaths());
    const QDateTime beforeModified = QFileInfo(TabsFilePath(TestPaths())).lastModified();
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    QCOMPARE(app.state().coverNotes.openOrder, (QList<QString>{QString(kTabA), QString(kTabB)}));
    QCOMPARE(app.state().coverNotes.active, QString(kTabB));
    QCOMPARE(TabsFileBytes(TestPaths()), before);
    QCOMPARE(QFileInfo(TabsFilePath(TestPaths())).lastModified(), beforeModified);
    QVERIFY(app.StopNotes());
}

void WindowAppTest::RestoreOpensEachKeyOnceAndNeverRunsTwice() {
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteTabsFile(TestPaths(), {QString(kTabA), QString(kTabB)}, QString(kTabB));
    App app(Qapp(), TestPaths());
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    ClearWindowLines();
    const QtMessageHandler before = qInstallMessageHandler(KeepWindowLine);
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    constexpr int kPumps = 10;
    for (int i = 0; i < kPumps; ++i) {
        QCoreApplication::processEvents();
    }
    qInstallMessageHandler(before);
    QLoggingCategory::setFilterRules(QString());
    QCOMPARE(app.state().coverNotes.openOrder, (QList<QString>{QString(kTabA), QString(kTabB)}));
    QCOMPARE(app.state().coverNotes.active, QString(kTabB));
    const QStringList lines = WindowLinesNow();
    for (const QString& line : lines) {
        QVERIFY2(!line.contains(QStringLiteral("tabs restore: late; dropped")), qPrintable(line));
    }
    QVERIFY(app.StopNotes());
}

void WindowAppTest::OpenCloseSwitchAndMoveEachUpdateTheFile() {
    namespace em = haoma::desktop;
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteFolderMarker(TestPaths(), QString(kTabSubFolder), QStringLiteral("Sub"));
    WriteTabsFile(TestPaths(), {QString(kTabA)}, QString(kTabA));
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    em::Dispatcher& dispatcher = app.dispatcher();

    dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, QJsonObject{{QStringLiteral("key"), QString(kTabB)}});
    QVERIFY(QTest::qWaitFor([this] { return ReadTabsFile(TestPaths()).keys.size() == 2; }));
    QCOMPARE(ReadTabsFile(TestPaths()).keys, (QStringList{QString(kTabA), QString(kTabB)}));
    QCOMPARE(ReadTabsFile(TestPaths()).active, QString(kTabB));

    dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, QJsonObject{{QStringLiteral("key"), QString(kTabA)}});
    QVERIFY(QTest::qWaitFor([this] { return ReadTabsFile(TestPaths()).active == QString(kTabA); }));
    QCOMPARE(ReadTabsFile(TestPaths()).keys, (QStringList{QString(kTabA), QString(kTabB)}));

    dispatcher.OnAction(em::Source::Person, em::person_actions::kCloseNote, QJsonObject{{QStringLiteral("key"), QString(kTabB)}});
    QVERIFY(QTest::qWaitFor([this] { return ReadTabsFile(TestPaths()).keys.size() == 1; }));
    QCOMPARE(ReadTabsFile(TestPaths()).keys, QStringList{QString(kTabA)});
    QCOMPARE(ReadTabsFile(TestPaths()).active, QString(kTabA));

    dispatcher.OnAction(em::Source::Person, em::person_actions::kMove,
                         QJsonObject{{QStringLiteral("key"), QString(kTabA)}, {QStringLiteral("to"), QString(kTabSubFolder)}});
    QVERIFY(QTest::qWaitFor([this] { return ReadTabsFile(TestPaths()).keys == QStringList{QString(kTabAMoved)}; }));
    QCOMPARE(ReadTabsFile(TestPaths()).active, QString(kTabAMoved));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::MessengerStopDoesNotChangeTheFile() {
    namespace em = haoma::desktop;
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteTabsFile(TestPaths(), {QString(kTabA), QString(kTabB)}, QString(kTabB));
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    const QByteArray before = TabsFileBytes(TestPaths());

    em::Dispatcher& dispatcher = app.dispatcher();
    const auto keeper = [&dispatcher](const QByteArray& line) { dispatcher.OnKeeperLine(line); };
    keeper(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"})");
    dispatcher.OnAction(em::Source::System, em::system_events::kArmKeys);
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitUnlockPin);
    nr::SendSecret(dispatcher, em::keeper::kCheckPin, u"0000");
    keeper(R"({"id":"k-1","ok":true,"match":true})");
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitPassphrase);
    nr::SendSecret(dispatcher, em::keeper::kUnlock, u"p");
    keeper(R"({"event":"mode_changed","mode":"unlocked","reason":"person"})");
    QVERIFY(!app.state().coverNotes.running);
    QCOMPARE(TabsFileBytes(TestPaths()), before);

    dispatcher.OnAction(em::Source::System, em::system_events::kTripleEscape);
    QCoreApplication::sendPostedEvents();
    QVERIFY(WaitForInputEnabled(app));
    QCOMPARE(app.state().coverNotes.openOrder, (QList<QString>{QString(kTabA), QString(kTabB)}));
    QCOMPARE(app.state().coverNotes.active, QString(kTabB));
    QCOMPARE(TabsFileBytes(TestPaths()), before);
    QVERIFY(app.StopNotes());
}

void WindowAppTest::QuitDoesNotChangeTheFile() {
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteTabsFile(TestPaths(), {QString(kTabA)}, QString(kTabA));
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    namespace em = haoma::desktop;
    app.dispatcher().OnAction(em::Source::Person, em::person_actions::kNewNote, QJsonObject{});
    QVERIFY(QTest::qWaitFor([&app] { return !app.state().coverNotes.fresh.isEmpty(); }));
    QVERIFY(QTest::qWaitFor([this] { return ReadTabsFile(TestPaths()).keys.size() == 2; }));
    const QByteArray before = TabsFileBytes(TestPaths());
    app.window().Quit();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(TabsFileBytes(TestPaths()), before);
}

void WindowAppTest::RestoreTabsOffDeletesFileOnAgainWritesAtOnce() {
    namespace em = haoma::desktop;
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    QVERIFY(!QFile::exists(TabsFilePath(TestPaths())));

    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, QJsonObject{{QStringLiteral("key"), QString(kTabA)}});
    QVERIFY(QTest::qWaitFor([this] { return QFile::exists(TabsFilePath(TestPaths())); }));
    QCOMPARE(ReadTabsFile(TestPaths()).keys, QStringList{QString(kTabA)});

    app.window().RestoreTabsAction()->trigger();
    QVERIFY(!QFile::exists(TabsFilePath(TestPaths())));

    dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, QJsonObject{{QStringLiteral("key"), QString(kTabB)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(!QFile::exists(TabsFilePath(TestPaths())));

    app.window().RestoreTabsAction()->trigger();
    QVERIFY(QFile::exists(TabsFilePath(TestPaths())));
    QCOMPARE(ReadTabsFile(TestPaths()).keys, (QStringList{QString(kTabA), QString(kTabB)}));
    QCOMPARE(ReadTabsFile(TestPaths()).active, QString(kTabB));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::RestoreTabsOffAtLaunchThenOnWritesAtOnce() {
    namespace em = haoma::desktop;
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteNote(TestPaths(), QString(kTabB), "# B\n");
    WriteIni(TestPaths(), {{QStringLiteral("restore_tabs"), false}});
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    QVERIFY(!app.state().settings.restoreTabs);
    QVERIFY(QTest::qWaitFor([&app] { return app.state().coverNotes.scanned; }));

    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, QJsonObject{{QStringLiteral("key"), QString(kTabA)}});
    QVERIFY(QTest::qWaitFor([&app] { return app.state().coverNotes.openOrder.size() == 1; }));
    QVERIFY(!QFile::exists(TabsFilePath(TestPaths())));

    app.window().RestoreTabsAction()->trigger();
    QVERIFY(QFile::exists(TabsFilePath(TestPaths())));
    QCOMPARE(ReadTabsFile(TestPaths()).keys, QStringList{QString(kTabA)});

    dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, QJsonObject{{QStringLiteral("key"), QString(kTabB)}});
    QVERIFY(QTest::qWaitFor([this] { return ReadTabsFile(TestPaths()).keys.size() == 2; }));
    QVERIFY(app.StopNotes());
}

void WindowAppTest::TimeoutEnablesInputWithBannerLaterScanFillsTreeOpensNoTabs() {
    WriteNote(TestPaths(), QString(kTabA), "# A\n");
    WriteTabsFile(TestPaths(), {QString(kTabA)}, QString(kTabA));
    const QByteArray before = TabsFileBytes(TestPaths());
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(app.FireRestoreTimeoutForTest());
    QVERIFY(app.window().centralWidget()->isEnabled());
    QVERIFY(app.window().menuBar()->isEnabled());
    auto* search = app.window().findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QVERIFY(search != nullptr);
    QVERIFY(search->isEnabled());
    QLabel* banner = app.window().findChild<QLabel*>(QStringLiteral("coverStorageBanner"));
    QVERIFY(banner != nullptr);
    QVERIFY(banner->isVisible());

    em::NotesPane& pane = app.window().Notes();
    QVERIFY(QTest::qWaitFor([&pane] { return pane.Proxy()->rowCount() > 0; }));
    QVERIFY(!banner->isVisible());
    QVERIFY(app.state().coverNotes.openOrder.isEmpty());
    QCOMPARE(TabsFileBytes(TestPaths()), before);
    QVERIFY(app.StopNotes());
}

void WindowAppTest::SecondLaunchShowsTheWindowUntilQuit() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    QVERIFY(!app.window().close());
    QVERIFY(!app.window().isVisible());
    QVERIFY(!app.state().lock.windowShown);
    app.ShowAsked(QByteArrayLiteral("tok-1"));
    QVERIFY(QTest::qWaitForWindowExposed(&app.window()));
    QVERIFY(app.state().lock.windowShown);
    QVERIFY(!qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN"));
    QCOMPARE(app.state().lock.screen, haoma::desktop::screens::Screen::Cover);
    int started = 0;
    app.SetQuitHooks({.started = [&started] { ++started; }, .done = {}});
    app.window().Quit();
    QCOMPARE(started, 1);
    QVERIFY(!app.window().isVisible());
    app.ShowAsked(QByteArrayLiteral("tok-2"));
    QVERIFY(!app.window().isVisible());
    QVERIFY(!qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN"));
    QCOMPARE(started, 1);
    app.SetQuitHooks({});
    QVERIFY(app.StopNotes());
}

namespace {
const Area kArea{&MakeArea<WindowAppTest>};
}  

}  

#include "window_app_test.moc"
