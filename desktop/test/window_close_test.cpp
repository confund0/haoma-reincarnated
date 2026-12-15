
#include "test/window_rig.h"

namespace window_rig {

class WindowCloseTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void TwoReloadsOnlyOneRefused();
    void DiscardChangesWhileCheckOutWaitsThenReloadsOutcomeDropped();
    void DiscardChangesWhileCheckOutRefusedWaitsThenReloadsOutcomeDropped();
    void DiscardChangesReloadReplyClearsChangedShowsSaveAsShownAgain();
    void CheckReplyWhileSaveOutDroppedFreshCheckAfterSaveOk();
    void CheckRefusedTooLargeHidesSaveAsShownThenOkCheckClearsIt();
    void SaveRefusedChangedSendsOneCheck();
    void ReadReplyAfterMessengerOpensNoWindow();
    void CheckNotModifiedStartsNoDraftTimer();
    void OpenedArrivesAfterKeyRenamedFindsTheNewKey();
    void ReloadRefusedArrivesAfterKeyRenamedFindsTheNewKey();
    void DraftTimerFiresOnceWithLatestTextAfterTwoEdits();
    void DraftTimerSendsNothingWhenCleanBeforeItFires();
    void DraftRefusedNotFoundAfterMoveSendsAtNewKey();
    void HeldDraftDuringDiscardThenReloadOkSendsDiscardEdits();
    void DraftShownTabTitleStarAndSaveCarriesDraftHash();
    void UndoBroughtBackDraftRestoresDiskTextThenSaveUsesDraftHash();
    void RedoBackToDraftAfterDiscardCarriesDraftHash();
    void UndoThenRedoBackToDraftCarriesDraftHash();
    void HideThenUndoRedoBackToDraftCarriesDraftHash();
    void MixedLineEndsOpenShowsNotModifiedNoDraftOnClose();
    void LoneCrOpenShowsNotModifiedNoDraftOnClose();
    void UndoToSavedTextSendsDiscardEdits();
    void UndoToOldCleanPointWhileDiskDiffersSendsNoDiscardEdits();
    void BannerRankReadOnlyUnderRefused();
    void DraftLineClearsAtSaveSent();
    void DraftLineClearsAtReloadSent();
    void DiscardButtonAltDSwapsLabelNoSend();
    void DropOnTrashOfModifiedNoteSendsDraftThenMove();
    void SaveAsShownModifiedSendsSaveWithShownTextAndClearsBanner();
    void SaveAsShownNotModifiedSendsDiscardEditsNoSaveAndClearsBanner();
    void CloseCleanTabAsksNothing();
    void CloseModifiedTabSendsDraftThenCloses();
    void QuitWithRefusedDraftLeavesNoteModifiedWithTabOpen();
    void TrashRecheckSendsNothingWhenItemChanged();
    void FreshUnchangedNoteClosesWithUnchangedTrue();
    void NonFreshUnchangedNoteClosesWithNoUnchanged();
    void TrashOfOneModifiedNoteSendsDraftThenTrash();
    void TrashFolderAboveTwoModifiedNotesSendsBothDraftsThenOneTrash();
    void GoneNoteWithEditsIsWrittenBackOnClose();
    void RemoveFromListWritesBackAModifiedGoneNote();
    void RemoveFromListWritesBackAGoneNoteBelowAGoneFolder();
    void StaleRemoveFromListWritesBackNothing();
    void QuitWritesBackAModifiedGoneNote();
    void GoneNoteClosedWithAWriteBackOutQueuesADraftOfTheNewerEdits();
    void GoneNoteWithASaveOutQueuesAWriteBackOfTheNewerEditsOnClose();
    void GoneLineWriteBackSendsTheChainAndTheReplyEndsIt();
    void RefusedWriteBackShowsItsLineThenGoneComesBack();
    void TrashedBannerShowsForAModifiedHandTrash();
    void TrashedBannerRestoreSendsTheSaveOnceMoved();
    void TrashedUnmodifiedHandTrashClosesTheTab();
    void TrashedRestoreRefusedShowsItsLineThenClearsOnRestoreElsewhere();
    void GoneCleanNoteCloseLeavesClosedListEmpty();
    void DraftReplyAfterItsTabClosedChangesNothing();
    void DraftRefusedNotFoundOfANoteNotGoneShowsNoLine();
    void GoneNoteWithDraftRefusedNotFoundShowsTheGoneLine();
    void GoneNoteTimerSendsNothingAndShowsTheGoneLine();
    void OkDraftAfterRefusedClearsItsLine();
    void DraftDiscardThenCheckKeepsEditorAndUndo();
};

void WindowCloseTest::TwoReloadsOnlyOneRefused() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hi"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN1);
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().DiscardChanges(kN1);
    QCoreApplication::sendPostedEvents();
    const QString reloadId1 = r.core.IdOf(em::disk::kOpenNote);
    r.Click(kN3);
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().DiscardChanges(kN3);
    QCoreApplication::sendPostedEvents();
    r.core.Refuse(reloadId1, em::disk::kCodeIo);
    QCoreApplication::sendPostedEvents();
    NoteEditor* one = r.Pane().PageOf(kN1);
    NoteEditor* three = r.Pane().PageOf(kN3);
    QVERIFY(!one->IsReadOnly());
    QVERIFY(!three->IsReadOnly());
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QCOMPARE(r.Pane().LineOf(kN1), QStringLiteral("This note could not be read again."));
    r.Tabs().setCurrentWidget(r.TabOf(kN3));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::DiscardChangesWhileCheckOutWaitsThenReloadsOutcomeDropped() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().DiscardChanges(kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 2);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), false);
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("disk updated")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")}, {QStringLiteral("reload"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(editor->Text(), QStringLiteral("disk updated"));
    r.Type(kN3, QStringLiteral("z"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
}

void WindowCloseTest::DiscardChangesWhileCheckOutRefusedWaitsThenReloadsOutcomeDropped() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().DiscardChanges(kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().TakeReloadRefused(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("check"), true},
                                           {QStringLiteral("code"), nr::Word(em::disk::kCodeTooLarge)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 2);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), false);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
}

void WindowCloseTest::DiscardChangesReloadReplyClearsChangedShowsSaveAsShownAgain() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")}, {QStringLiteral("readOnly"), true},
                                    {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShown != nullptr);
    QVERIFY(!saveAsShown->isVisible());
    r.Pane().DiscardChanges(kN3);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("disk updated")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")}, {QStringLiteral("reload"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h4")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:05:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QVERIFY(saveAsShown->isVisible());
}

void WindowCloseTest::CheckReplyWhileSaveOutDroppedFreshCheckAfterSaveOk() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Pane().TakeSaved(
        QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h3")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 2);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
}

void WindowCloseTest::CheckRefusedTooLargeHidesSaveAsShownThenOkCheckClearsIt() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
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
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShown != nullptr);
    QVERIFY(saveAsShown->isVisible());
    r.Pane().TakeReloadRefused(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("check"), true},
                                            {QStringLiteral("code"), nr::Word(em::disk::kCodeTooLarge)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note is too big to edit here."));
    QVERIFY(!saveAsShown->isVisible());
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::SaveRefusedChangedSendsOneCheck() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString saveId = r.LastRequestId();
    QVERIFY(!saveId.isEmpty());
    ScanEdited(r.core, kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 0);
    r.Pane().TakeRefused(QJsonObject{{QStringLiteral("id"), saveId}, {QStringLiteral("code"), nr::Word(em::disk::kCodeChanged)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    QCOMPARE(r.sent.last().args.value(QStringLiteral("check")).toBool(), true);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
}

void WindowCloseTest::ReadReplyAfterMessengerOpensNoWindow() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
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
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    const QString id = r.LastRequestId();
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowCloseTest::CheckNotModifiedStartsNoDraftTimer() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    bool sawTextChanged = false;
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    connect(editor, &NoteEditor::TextChanged, &r.window, [&] { sawTextChanged = true; });
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("new text")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::processEvents();
    QVERIFY(r.RequestNames().isEmpty());
    QVERIFY(!sawTextChanged);
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
}

void WindowCloseTest::OpenedArrivesAfterKeyRenamedFindsTheNewKey() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN1)},
                                    {QStringLiteral("text"), QStringLiteral("keep")},
                                    {QStringLiteral("hash"), QStringLiteral("h1")}});
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Reply(r.core.LastId(),
                 {{QStringLiteral("key"), moved},
                  {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                  {QStringLiteral("items"),
                   With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().PageOf(kN1) == nullptr);
    NoteEditor* editor = r.Pane().PageOf(moved);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("keep"));
}

void WindowCloseTest::ReloadRefusedArrivesAfterKeyRenamedFindsTheNewKey() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().DiscardChanges(kN1);
    QCoreApplication::sendPostedEvents();
    const QString reloadId = r.core.IdOf(em::disk::kOpenNote);
    r.core.Refuse(reloadId, em::disk::kCodeIo);
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Reply(r.core.LastId(),
                 {{QStringLiteral("key"), moved},
                  {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                  {QStringLiteral("items"),
                   With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().PageOf(kN1) == nullptr);
    NoteEditor* editor = r.Pane().PageOf(moved);
    QVERIFY(editor != nullptr);
    QVERIFY(!editor->IsReadOnly());
    QCOMPARE(r.Pane().LineOf(moved), QStringLiteral("This note could not be read again."));
}

void WindowCloseTest::DraftTimerFiresOnceWithLatestTextAfterTwoEdits() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    const int startsBefore = r.Pane().DraftTimerStartsForTest();
    r.Type(kN3, QStringLiteral("x"));
    QCOMPARE(r.Pane().DraftTimerStartsForTest(), startsBefore + 1);
    r.Type(kN3, QStringLiteral("y"));
    QCOMPARE(r.Pane().DraftTimerStartsForTest(), startsBefore + 1);
    QVERIFY(r.requests.isEmpty());
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    const qint64 revision = static_cast<qint64>(editor->Revision());
    QVERIFY(r.Pane().FireDraftTimerForTest(kN3));
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    const QJsonObject draft = r.requests.last().args;
    QCOMPARE(draft.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(draft.value(QStringLiteral("revision")).toInteger(), revision);
    QCOMPARE(draft.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
    QCOMPARE(draft.value(QStringLiteral("text")).toString(), QStringLiteral("helloxy"));
}

void WindowCloseTest::DraftTimerSendsNothingWhenCleanBeforeItFires() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    editor->Undo();
    QVERIFY(!editor->IsModified());
    QCoreApplication::processEvents();
    QVERIFY(r.requests.isEmpty());
}

void WindowCloseTest::DraftRefusedNotFoundAfterMoveSendsAtNewKey() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    const QString draftId = r.LastRequestId();
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Reply(r.core.LastId(),
                 {{QStringLiteral("key"), moved},
                  {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                  {QStringLiteral("items"),
                   With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCoreApplication::sendPostedEvents();
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), draftId}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), (QStringList{nr::Word(em::disk::kWriteDraft), nr::Word(em::disk::kWriteDraft)}));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), moved);
}

void WindowCloseTest::HeldDraftDuringDiscardThenReloadOkSendsDiscardEdits() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.sent.clear();
    r.Pane().DiscardChanges(kN3);
    QCOMPARE(r.SentNames(), (QStringList{nr::Word(em::person_actions::kDiscardEdits), nr::Word(em::person_actions::kReloadNote)}));
    r.Type(kN3, QStringLiteral("y"));
    QCoreApplication::processEvents();
    QVERIFY(r.requests.isEmpty());
    r.sent.clear();
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("helloxy")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")}, {QStringLiteral("reload"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDiscardEdits)});
    QVERIFY(r.requests.isEmpty());
}

void WindowCloseTest::DraftShownTabTitleStarAndSaveCarriesDraftHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::UndoBroughtBackDraftRestoresDiskTextThenSaveUsesDraftHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    r.sent.clear();
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    QVERIFY(!editor->IsModified());
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDiscardEdits)});
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
    r.Type(kN3, QStringLiteral("z"));
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
}

void WindowCloseTest::RedoBackToDraftAfterDiscardCarriesDraftHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discard != nullptr);
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    QVERIFY(editor->IsModified());
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
}

void WindowCloseTest::DraftDiscardThenCheckKeepsEditorAndUndo() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discard != nullptr);
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)},
                                    {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:05:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    editor->Redo();
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
}

void WindowCloseTest::UndoThenRedoBackToDraftCarriesDraftHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    editor->Redo();
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    QVERIFY(editor->IsModified());
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
}

void WindowCloseTest::HideThenUndoRedoBackToDraftCarriesDraftHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    auto* dismiss = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(dismiss != nullptr);
    QTest::mouseClick(dismiss, Qt::LeftButton);
    QVERIFY(!r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    editor->Redo();
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
}

void WindowCloseTest::MixedLineEndsOpenShowsNotModifiedNoDraftOnClose() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("a\r\nb\nc"));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
    r.sent.clear();
    r.CloseTab(kN3);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
}

void WindowCloseTest::LoneCrOpenShowsNotModifiedNoDraftOnClose() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("a\rb"));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
    r.sent.clear();
    r.CloseTab(kN3);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
}

void WindowCloseTest::UndoToSavedTextSendsDiscardEdits() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    r.sent.clear();
    editor->Undo();
    QVERIFY(!editor->IsModified());
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDiscardEdits)});
}

void WindowCloseTest::UndoToOldCleanPointWhileDiskDiffersSendsNoDiscardEdits() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    constexpr int kOtherRevision = 99;
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("revision"), kOtherRevision}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    editor->Undo();
    QVERIFY(!editor->IsModified());
    QVERIFY(!r.SentNames().contains(nr::Word(em::person_actions::kDiscardEdits)));
}

void WindowCloseTest::BannerRankReadOnlyUnderRefused() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("warn"));
    r.Pane().TakeReloadRefused(QJsonObject{{QStringLiteral("key"), QString(kN3)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("warn"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")}, {QStringLiteral("readOnly"), true},
                                    {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be read again."));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("warn"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")}, {QStringLiteral("reload"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note is too big to edit here."));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("info"));
}

void WindowCloseTest::DraftLineClearsAtSaveSent() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("dh")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    r.Pane().SaveActive();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::DraftLineClearsAtReloadSent() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    r.Pane().DiscardChanges(kN3);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::DiscardButtonAltDSwapsLabelNoSend() {
    NotesWindow r;
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    auto* dismiss = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(discard != nullptr);
    QVERIFY(dismiss != nullptr);
    QCOMPARE(discard->shortcut(), QKeySequence(QStringLiteral("Alt+D")));
    QCOMPARE(dismiss->shortcut(), QKeySequence(QStringLiteral("Alt+I")));
    r.sent.clear();
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDiscardEdits)});
    QCOMPARE(discard->text(), QStringLiteral("&Re-apply"));
    QCOMPARE(discard->shortcut(), QKeySequence(QStringLiteral("Alt+R")));
}

void WindowCloseTest::DropOnTrashOfModifiedNoteSendsDraftThenMove() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.sent.clear();
    r.order.clear();
    const std::unique_ptr<QMimeData> mime(r.Pane().Model()->mimeData({r.Src(kN3)}));
    QVERIFY(mime != nullptr);
    r.Tree().DropAt(r.PointOf(nr::kTrash), mime.get());
    QVERIFY(r.sent.isEmpty());
    QVERIFY(r.requests.isEmpty());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kTrash)});
    QCOMPARE(r.order, (QStringList{nr::Word(em::disk::kWriteDraft), nr::Word(em::person_actions::kTrash)}));
}

void WindowCloseTest::SaveAsShownModifiedSendsSaveWithShownTextAndClearsBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShown != nullptr);
    QTest::mouseClick(saveAsShown, Qt::LeftButton);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("text")).toString(), QStringLiteral("draft text"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::SaveAsShownNotModifiedSendsDiscardEditsNoSaveAndClearsBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discard != nullptr);
    QTest::mouseClick(discard, Qt::LeftButton);
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    r.sent.clear();
    r.requests.clear();
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShown != nullptr);
    QTest::mouseClick(saveAsShown, Qt::LeftButton);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDiscardEdits)});
    QVERIFY(r.requests.isEmpty());
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::CloseCleanTabAsksNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
}

void WindowCloseTest::CloseModifiedTabSendsDraftThenCloses() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    const QString text = editor->Text();
    const qint64 revision = static_cast<qint64>(editor->Revision());
    r.sent.clear();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    const QJsonObject draft = r.requests.last().args;
    QCOMPARE(draft.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(draft.value(QStringLiteral("revision")).toInteger(), revision);
    QCOMPARE(draft.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
    QCOMPARE(draft.value(QStringLiteral("text")).toString(), text);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::QuitWithRefusedDraftLeavesNoteModifiedWithTabOpen() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.window.Quit();
    QCoreApplication::sendPostedEvents();
    const QString id = r.LastRequestId();
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().Modified(kN3));
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note's edits could not be kept."));
    QCOMPARE(r.Tabs().count(), 1);
}

void WindowCloseTest::TrashRecheckSendsNothingWhenItemChanged() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN3));
    r.core.Scan(With(Without(Base(), kN3), nr::Note({.key = kN3, .parent = nr::kNotes, .id = QStringLiteral("n3b"), .title = QStringLiteral("Three")})));
    ActionOf(*menu, QStringLiteral("Move to trash"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    QVERIFY(!r.SentNames().contains(nr::Word(em::person_actions::kTrash)));
    QVERIFY(r.Pane().Modified(kN3));
}

void WindowCloseTest::FreshUnchangedNoteClosesWithUnchangedTrue() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    const QString key = MakeFreshNote(r);
    r.CloseTab(key);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.sent.last().name, nr::Word(em::person_actions::kCloseNote));
    QCOMPARE(r.sent.last().args.value(QStringLiteral("unchanged")).toBool(), true);
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::NonFreshUnchangedNoteClosesWithNoUnchanged() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.sent.last().name, nr::Word(em::person_actions::kCloseNote));
    QVERIFY(!r.sent.last().args.contains(QStringLiteral("unchanged")));
}

void WindowCloseTest::TrashOfOneModifiedNoteSendsDraftThenTrash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.sent.clear();
    r.order.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN3));
    ActionOf(*menu, QStringLiteral("Move to trash"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kTrash)});
    QCOMPARE(r.order, (QStringList{nr::Word(em::disk::kWriteDraft), nr::Word(em::person_actions::kTrash)}));
}

void WindowCloseTest::TrashFolderAboveTwoModifiedNotesSendsBothDraftsThenOneTrash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Type(kN2, QStringLiteral("y"));
    r.sent.clear();
    r.order.clear();
    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("Move to trash"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), (QStringList{nr::Word(em::disk::kWriteDraft), nr::Word(em::disk::kWriteDraft)}));
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kTrash)});
    QCOMPARE(r.order,
             (QStringList{nr::Word(em::disk::kWriteDraft), nr::Word(em::disk::kWriteDraft), nr::Word(em::person_actions::kTrash)}));
}

void WindowCloseTest::GoneNoteWithEditsIsWrittenBackOnClose() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.core.Scan(Without(Base(), kN3));
    r.requests.clear();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteBack)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QVERIFY(r.requests.last().args.value(QStringLiteral("text")).toString().contains(QLatin1Char('x')));
    QVERIFY(r.requests.last().args.value(QStringLiteral("folders")).toArray().isEmpty());
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::RemoveFromListWritesBackAModifiedGoneNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.core.Scan(Without(Base(), kN3));
    r.requests.clear();
    r.sent.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN3));
    ActionOf(*menu, QStringLiteral("Remove from list"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteBack)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QVERIFY(r.requests.last().args.value(QStringLiteral("text")).toString().contains(QLatin1Char('x')));
    QCOMPARE(r.SentNames(), (QStringList{nr::Word(em::person_actions::kWriteBack), nr::Word(em::person_actions::kRemoveGone)}));
    QCOMPARE(r.sent.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::RemoveFromListWritesBackAGoneNoteBelowAGoneFolder() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.core.Scan(Without(Without(Without(Base(), kF1), kN1), kN2));
    r.requests.clear();
    r.sent.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*menu, QStringLiteral("Remove from list"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteBack)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN1));
    QVERIFY(r.requests.last().args.value(QStringLiteral("text")).toString().contains(QLatin1Char('x')));
    QCOMPARE(r.SentNames(), (QStringList{nr::Word(em::person_actions::kWriteBack), nr::Word(em::person_actions::kRemoveGone)}));
    QCOMPARE(r.sent.last().args.value(QStringLiteral("key")).toString(), QString(kF1));
}

void WindowCloseTest::StaleRemoveFromListWritesBackNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.core.Scan(Without(Base(), kN3));
    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN3));
    r.core.Scan(With(Without(Base(), kN3),
                     nr::Note({.key = kN3, .parent = nr::kNotes, .id = QStringLiteral("other"), .title = QStringLiteral("Three")})));
    r.requests.clear();
    r.sent.clear();
    ActionOf(*menu, QStringLiteral("Remove from list"))->trigger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.requests.isEmpty());
    QVERIFY(r.sent.isEmpty());
}

void WindowCloseTest::QuitWritesBackAModifiedGoneNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Type(kN1, QStringLiteral("y"));
    r.core.Scan(Without(Base(), kN3));
    r.requests.clear();
    r.window.Quit();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), (QStringList{nr::Word(em::disk::kWriteBack), nr::Word(em::disk::kWriteDraft)}));
    QCOMPARE(r.requests.first().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN1));
}

void WindowCloseTest::GoneNoteClosedWithAWriteBackOutQueuesADraftOfTheNewerEdits() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.core.Scan(Without(Base(), kN3));
    r.requests.clear();
    r.window.SaveAction()->trigger();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteBack)});
    r.Type(kN3, QStringLiteral("y"));
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), (QStringList{nr::Word(em::disk::kWriteBack), nr::Word(em::disk::kWriteDraft)}));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QVERIFY(r.requests.last().args.value(QStringLiteral("text")).toString().contains(QLatin1Char('y')));
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::GoneNoteWithASaveOutQueuesAWriteBackOfTheNewerEditsOnClose() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.requests.clear();
    r.window.SaveAction()->trigger();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    r.core.Scan(Without(Base(), kN3));
    r.Type(kN3, QStringLiteral("y"));
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), (QStringList{nr::Word(em::disk::kSaveNote), nr::Word(em::disk::kWriteBack)}));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QVERIFY(r.requests.last().args.value(QStringLiteral("text")).toString().contains(QLatin1Char('y')));
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::GoneLineWriteBackSendsTheChainAndTheReplyEndsIt() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.core.Scan(Without(Without(Without(Base(), kN1), kN2), kF1));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN1), QStringLiteral("Deleted externally."));
    QCOMPARE(r.BannerSeverity(kN1), QStringLiteral("critical"));
    auto* writeBack = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerWriteBackButton"));
    QVERIFY(writeBack != nullptr);
    QVERIFY(writeBack->isVisible());
    QVERIFY(r.window.SaveAction()->isEnabled());
    r.requests.clear();
    writeBack->click();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteBack)});
    const QJsonObject args = r.requests.last().args;
    QCOMPARE(args.value(QStringLiteral("text")).toString(), QStringLiteral("one"));
    const QJsonArray folders = args.value(QStringLiteral("folders")).toArray();
    QCOMPARE(folders.size(), 1);
    QCOMPARE(folders.at(0).toObject().value(QStringLiteral("key")).toString(), QString(kF1));
    QCOMPARE(folders.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("f1"));
    QCOMPARE(folders.at(0).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("Alpha"));
    QCOMPARE(r.Pane().LineOf(kN1), QStringLiteral("Deleted externally."));
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), r.LastRequestId()},
                                   {QStringLiteral("revision"), args.value(QStringLiteral("revision"))},
                                   {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN1), QStringLiteral("Deleted externally."));
    r.core.Scan(Base());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN1), QString());
    QVERIFY(!r.Pane().Modified(kN1));
    QCOMPARE(r.Tabs().count(), 1);
}

void WindowCloseTest::RefusedWriteBackShowsItsLineThenGoneComesBack() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.core.Scan(Without(Base(), kN3));
    QCoreApplication::sendPostedEvents();
    r.window.SaveAction()->trigger();
    QCOMPARE(r.requests.last().name, nr::Word(em::disk::kWriteBack));
    r.Pane().TakeRefused(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("code"), nr::Word(em::disk::kCodeTaken)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be written back: its place is taken."));
    QVERIFY(r.Pane().Modified(kN3));
    r.window.SaveAction()->trigger();
    QCOMPARE(r.requests.last().name, nr::Word(em::disk::kWriteBack));
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Deleted externally."));
}

void WindowCloseTest::TrashedBannerShowsForAModifiedHandTrash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    const QString trashedKey = QStringLiteral("trash/n3.md");
    QJsonArray moved = Without(Base(), kN3);
    moved.append(nr::Note({.key = trashedKey, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Scan(moved);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 1);
    QCOMPARE(r.Pane().LineOf(trashedKey), QStringLiteral("This note was moved to the trash."));
    QCOMPARE(r.BannerSeverity(trashedKey), QStringLiteral("warn"));
    auto* restore = r.TabOf(trashedKey)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerRestoreButton"));
    QVERIFY(restore != nullptr);
    QVERIFY(restore->isVisible());
    QVERIFY(r.Pane().Modified(trashedKey));
}

void WindowCloseTest::TrashedBannerRestoreSendsTheSaveOnceMoved() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    const QString trashedKey = QStringLiteral("trash/n3.md");
    QJsonArray moved = Without(Base(), kN3);
    moved.append(nr::Note({.key = trashedKey, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Scan(moved);
    QCoreApplication::sendPostedEvents();
    auto* restore = r.TabOf(trashedKey)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerRestoreButton"));
    QVERIFY(restore != nullptr);
    r.requests.clear();
    r.sent.clear();
    restore->click();
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kRestore)});
    QVERIFY(r.requests.isEmpty());
    QJsonArray back = Without(Base(), kN3);
    back.append(N3());
    r.core.Scan(back);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QVERIFY(r.requests.last().args.value(QStringLiteral("text")).toString().contains(QLatin1Char('x')));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::TrashedUnmodifiedHandTrashClosesTheTab() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three"));
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    const QString trashedKey = QStringLiteral("trash/n3.md");
    QJsonArray moved = Without(Base(), kN3);
    moved.append(nr::Note({.key = trashedKey, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Scan(moved);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kCloseNote)});
}

void WindowCloseTest::TrashedRestoreRefusedShowsItsLineThenClearsOnRestoreElsewhere() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    const QString trashedKey = QStringLiteral("trash/n3.md");
    QJsonArray moved = Without(Base(), kN3);
    moved.append(nr::Note({.key = trashedKey, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Scan(moved);
    QCoreApplication::sendPostedEvents();
    auto* restore = r.TabOf(trashedKey)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerRestoreButton"));
    QVERIFY(restore != nullptr);
    restore->click();
    r.Pane().TakeRestored(QJsonObject{{QStringLiteral("key"), trashedKey},
                                      {QStringLiteral("ok"), false},
                                      {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(trashedKey), QStringLiteral("This note could not be found; it was not restored."));
    r.requests.clear();
    QJsonArray back = Without(Base(), kN3);
    back.append(N3());
    r.core.Scan(back);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QVERIFY(r.requests.isEmpty());
}

void WindowCloseTest::GoneCleanNoteCloseLeavesClosedListEmpty() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.core.Scan(Without(Base(), kN3));
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(!r.Pane().HasClosedTab());
}

void WindowCloseTest::DraftReplyAfterItsTabClosedChangesNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    const QString id = r.LastRequestId();
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowCloseTest::DraftRefusedNotFoundOfANoteNotGoneShowsNoLine() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    QVERIFY(r.Pane().FireDraftTimerForTest(kN3));
    r.window.Quit();
    QCoreApplication::sendPostedEvents();
    const QString id = r.LastRequestId();
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().Modified(kN3));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QCOMPARE(r.Tabs().count(), 1);
    constexpr int kNoDraftTimer = -1;
    QVERIFY(r.Pane().DraftTimerIdForTest(kN3) != kNoDraftTimer);
    r.requests.clear();
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
}

void WindowCloseTest::GoneNoteWithDraftRefusedNotFoundShowsTheGoneLine() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    const QString id = r.LastRequestId();
    r.core.Scan(Without(Base(), kN3));
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().Modified(kN3));
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Deleted externally."));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("critical"));
    QCOMPARE(r.Tabs().count(), 1);
    r.window.SaveAction()->trigger();
    QCOMPARE(r.requests.last().name, nr::Word(em::disk::kWriteBack));
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), r.LastRequestId()},
                                   {QStringLiteral("revision"), r.requests.last().args.value(QStringLiteral("revision"))},
                                   {QStringLiteral("hash"), QStringLiteral("h2")}});
    r.core.Scan(Base());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowCloseTest::GoneNoteTimerSendsNothingAndShowsTheGoneLine() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.core.Scan(Without(Base(), kN3));
    QCoreApplication::sendPostedEvents();
    r.requests.clear();
    QVERIFY(r.Pane().FireDraftTimerForTest(kN3));
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.requests.isEmpty());
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Deleted externally."));
}

void WindowCloseTest::OkDraftAfterRefusedClearsItsLine() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.window.close();
    QCoreApplication::sendPostedEvents();
    const QString id = r.LastRequestId();
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note's edits could not be kept."));
    r.window.show();
    r.window.close();
    QCoreApplication::sendPostedEvents();
    const QString id2 = r.LastRequestId();
    QVERIFY(id2 != id);
    r.Pane().TakeDraft(QJsonObject{{QStringLiteral("id"), id2}, {QStringLiteral("ok"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

namespace {
const Area kArea{&MakeArea<WindowCloseTest>};
}  

}  

#include "window_close_test.moc"
