
#include "test/window_rig.h"

namespace window_rig {

class WindowSaveTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void OkSaveMarksCleanAndTabLosesStar();
    void FileMenuKeys();
    void CloseActionClosesTheActiveTab();
    void OpenGivesTheEditorFocus();
    void EditWhileSaveOutStaysModified();
    void CtrlSTwiceSendsOneMoreAfterOk();
    void RefusedSaveShowsLineAndStaysModified();
    void NotFoundAfterMoveSentAgainAtNewKey();
    void EmptyRequestIdCountsAsRefused();
    void SaveRefusedChangedKeepsEditorEditableNoReloadDraftsStillGoOut();
    void RefusedReloadKeepsNoteOpenAndEditable();
    void DiskChangeSendsCheckWithoutDraftHeldDraftStillGoesOut();
    void DiskChangeWhileSaveOutSendsNothingUntilCheckDue();
    void CheckSameHashShowsNoBannerEditorUnchanged();
    void CheckNotModifiedShowsChangedBannerEditorUnchanged();
    void CheckModifiedShowsChangedBanner();
    void DiskChangeWhileSaveOutSendsCheckAfterSaveOk();
    void DiskChangeWhileCheckOutSendsAnotherAfterReply();
    void CheckRefusedTooLargeShowsSentenceDraftStillGoesOut();
    void CheckRefusedIoShowsNothing();
    void UndoToCleanWhileChangedShownSendsNoCheck();
    void ChangedBannerShowsButtonsCriticalAltKeysNoFocus();
    void BannerButtonsShareOneHeight();
};

void WindowSaveTest::OkSaveMarksCleanAndTabLosesStar() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.window.SaveAction()->isEnabled());
    r.Type(kN3, QStringLiteral("x"));
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
    QVERIFY(r.window.SaveAction()->isEnabled());
    r.window.SaveAction()->trigger();
    QCOMPARE(r.requests.last().name, nr::Word(em::disk::kSaveNote));
    const QString id = r.LastRequestId();
    QVERIFY(!id.isEmpty());
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.Pane().PageOf(kN3)->IsModified());
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
}

void WindowSaveTest::FileMenuKeys() {
    NotesWindow r;
    QAction* close = FileAction(r.window, QStringLiteral("&Close"));
    QAction* closeWindow = FileAction(r.window, QStringLiteral("Close &window"));
    QAction* quit = FileAction(r.window, QStringLiteral("&Quit"));
    QVERIFY(close != nullptr && closeWindow != nullptr && quit != nullptr);
    QCOMPARE(close->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_W));
    QCOMPARE(closeWindow->shortcut(), QKeySequence(Qt::ALT | Qt::Key_F4));
    QCOMPARE(quit->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Q));
    const QRegularExpression banned(QStringLiteral("(?<!b)lock|panic"), QRegularExpression::CaseInsensitiveOption);
    for (const QAction* action : r.window.findChildren<QAction*>()) {
        QVERIFY2(!action->text().contains(banned), qPrintable(action->text()));
    }
}

void WindowSaveTest::CloseActionClosesTheActiveTab() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    FileAction(r.window, QStringLiteral("&Close"))->trigger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.SentNames().contains(nr::Word(em::person_actions::kCloseNote)));
    QVERIFY(r.window.isVisible());
    QCOMPARE(r.Tabs().count(), 0);
    r.sent.clear();
    FileAction(r.window, QStringLiteral("&Close"))->trigger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.sent.isEmpty());
    QVERIFY(r.window.isVisible());
}

void WindowSaveTest::OpenGivesTheEditorFocus() {
    NotesWindow r;
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QVERIFY(editor->hasFocus());
}

void WindowSaveTest::EditWhileSaveOutStaysModified() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    editor->Undo();
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    QVERIFY(!editor->IsModified());
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
}

void WindowSaveTest::CtrlSTwiceSendsOneMoreAfterOk() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString firstId = r.LastRequestId();
    QCOMPARE(r.requests.size(), 1);
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().SaveActive();
    QCOMPARE(r.requests.size(), 1);  
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), firstId}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.requests.size(), 2);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("revision")).toInteger(), qint64{2});
}

void WindowSaveTest::RefusedSaveShowsLineAndStaysModified() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    r.Pane().TakeRefused(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be saved."));
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
}

void WindowSaveTest::SaveRefusedChangedKeepsEditorEditableNoReloadDraftsStillGoOut() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    r.requests.clear();
    r.Pane().TakeRefused(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("code"), QStringLiteral("changed")}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QVERIFY(!editor->IsReadOnly());
    QVERIFY(editor->IsModified());
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
    QCOMPARE(r.RequestNames(), QStringList{});
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Type(kN3, QStringLiteral("y"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
}

void WindowSaveTest::NotFoundAfterMoveSentAgainAtNewKey() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), moved},
                                   {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                                   {QStringLiteral("items"), With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCOMPARE(r.requests.size(), 1);
    r.Pane().TakeRefused(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.requests.size(), 2);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), moved);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
}

void WindowSaveTest::EmptyRequestIdCountsAsRefused() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.nextRequestEmpty = true;
    r.Pane().SaveActive();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be saved."));
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
}

void WindowSaveTest::RefusedReloadKeepsNoteOpenAndEditable() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().DiscardChanges(kN3);
    QCoreApplication::sendPostedEvents();
    const QString reloadId = r.core.IdOf(em::disk::kOpenNote);
    r.core.Refuse(reloadId, em::disk::kCodeIo);
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(r.Tabs().count(), 1);
    QVERIFY(!editor->IsReadOnly());
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be read again."));
}

void WindowSaveTest::DiskChangeSendsCheckWithoutDraftHeldDraftStillGoesOut() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    ScanEdited(r.core, kN3);
    QCOMPARE(r.sent.last().name, nr::Word(em::person_actions::kReloadNote));
    QCOMPARE(r.sent.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
    r.requests.clear();
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
}

void WindowSaveTest::DiskChangeWhileSaveOutSendsNothingUntilCheckDue() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 0);
}

void WindowSaveTest::CheckSameHashShowsNoBannerEditorUnchanged() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h")}, {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowSaveTest::CheckModifiedShowsChangedBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QVERIFY(!editor->IsReadOnly());
    QCOMPARE(editor->Text(), QStringLiteral("helloy"));
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
}

void WindowSaveTest::CheckNotModifiedShowsChangedBannerEditorUnchanged() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    r.sent.clear();
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("new text")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    QVERIFY(!editor->IsModified());
    QVERIFY(!editor->IsReadOnly());
    QVERIFY(r.sent.isEmpty());
}

void WindowSaveTest::UndoToCleanWhileChangedShownSendsNoCheck() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    r.sent.clear();
    editor->Undo();
    QVERIFY(!editor->IsModified());
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 0);
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
}

void WindowSaveTest::DiskChangeWhileSaveOutSendsCheckAfterSaveOk() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 0);
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
}

void WindowSaveTest::DiskChangeWhileCheckOutSendsAnotherAfterReply() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h")}, {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 2);
}

void WindowSaveTest::CheckRefusedTooLargeShowsSentenceDraftStillGoesOut() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    ScanEdited(r.core, kN3);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
    r.Pane().TakeReloadRefused(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("check"), true},
                                            {QStringLiteral("code"), nr::Word(em::disk::kCodeTooLarge)}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QVERIFY(!editor->IsReadOnly());
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note is too big to edit here."));
    r.Type(kN3, QStringLiteral("y"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
}

void WindowSaveTest::CheckRefusedIoShowsNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    ScanEdited(r.core, kN3);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
    r.Pane().TakeReloadRefused(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("check"), true},
                                            {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QVERIFY(!editor->IsReadOnly());
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowSaveTest::ChangedBannerShowsButtonsCriticalAltKeysNoFocus() {
    NotesWindow r;
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QWidget* tab = r.TabOf(kN3);
    auto* banner = tab->findChild<QWidget*>(QStringLiteral("coverNoteBanner"));
    auto* showChanges = tab->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    auto* discard = tab->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    auto* saveAsShown = tab->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    auto* hide = tab->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(banner != nullptr);
    QVERIFY(showChanges != nullptr);
    QVERIFY(discard != nullptr);
    QVERIFY(saveAsShown != nullptr);
    QVERIFY(hide != nullptr);
    QVERIFY(showChanges->isVisible());
    QVERIFY(!discard->isVisible());
    QVERIFY(saveAsShown->isVisible());
    QVERIFY(hide->isVisible());
    QVERIFY(showChanges->x() < saveAsShown->x());
    QVERIFY(saveAsShown->x() < hide->x());
    QCOMPARE(showChanges->shortcut(), QKeySequence(QStringLiteral("Alt+C")));
    QCOMPARE(saveAsShown->shortcut(), QKeySequence(QStringLiteral("Alt+S")));
    QCOMPARE(hide->shortcut(), QKeySequence(QStringLiteral("Alt+I")));
    QCOMPARE(banner->focusPolicy(), Qt::NoFocus);
    QCOMPARE(showChanges->focusPolicy(), Qt::NoFocus);
    QCOMPARE(saveAsShown->focusPolicy(), Qt::NoFocus);
    QCOMPARE(hide->focusPolicy(), Qt::NoFocus);
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("critical"));
}

void WindowSaveTest::BannerButtonsShareOneHeight() {
    NotesWindow r;
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"), QString(), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* banner = r.TabOf(kN3)->findChild<QWidget*>(QStringLiteral("coverNoteBanner"));
    QVERIFY(banner != nullptr);
    const auto heights = [banner](int& shown) {
        shown = 0;
        int height = -1;
        bool same = true;
        for (const QPushButton* button : banner->findChildren<QPushButton*>()) {
            if (!button->isVisible()) {
                continue;
            }
            ++shown;
            if (height < 0) {
                height = button->height();
            }
            same = same && button->height() == height;
        }
        return same;
    };
    int shown = 0;
    QVERIFY(heights(shown));
    QCOMPARE(shown, 4);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(heights(shown));
    QCOMPARE(shown, 3);
}

namespace {
const Area kArea{&MakeArea<WindowSaveTest>};
}  

}  

#include "window_save_test.moc"
