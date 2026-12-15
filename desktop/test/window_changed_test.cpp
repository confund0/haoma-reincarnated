
#include "test/window_rig.h"

namespace window_rig {

class WindowChangedTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void CheckReadOnlyModifiedHidesSaveAsShownSaveDoesNothing();
    void SaveAsShownSendsSaveWithSeenHashBannerGoes();
    void CtrlSWhileChangedShownDoesSameAsSaveAsShown();
    void SaveAsShownRefusedNotFoundAfterMoveSentAgainWithSeenHash();
    void UseThisExternalTakesSeenTextWritesNothing();
    void UseThisOriginalSavesItWithSeenHash();
    void UseThisDraftSavesWindowsDraftText();
    void UseThisStaleWindowDisabled();
    void UseThisExternalOnReadOnlyTabTakesReplyState();
    void UseThisExternalReadOnlyReplyMakesTabReadOnly();
    void UseThisWhileChangedHiddenOnCleanNoteSaves();
    void UseThisWhileSaveOutDoesNothing();
    void UseThisStaleWindowNotReusedWhenCurrentAgain();
    void ChangedSaveAsShownOnCleanNoteSendsSaveWithSeenHash();
    void ChangedSaveAsShownWithSeenTextWritesNothing();
    void ChangedHideUntilNextActivation();
    void ChangedMenuShowChangesEnabledOnCleanNote();
    void ChangedHideOnReadOnlyTabComesBackOnActivation();
    void EqualHashCheckKeepsDraftReapplyLabel();
    void OkSaveWhileChangedHiddenEndsChangedState();
    void ChangedHideHidesDraftLineAndKeepsOwnLabel();
    void ShowChangesOnChangedSendsReadNoteOpensVersionWindow();
    void ChangedWindowNoEditsDraftNotColoured();
    void ChangedWindowOriginalNotKnown();
    void ShowChangesOnChangedAskedAgainSameTextsRaisesSameWindow();
    void ShowChangesOnChangedNewerHashUpdatesSeenHashAndSaveAsShownUsesIt();
    void ShowChangesOnChangedReplyAfterSaveAsShownOpensNoWindow();
    void ShowChangesOnChangedReplyAfterTabClosedOpensNoWindow();
    void ShowChangesOnChangedRefusedNotFoundAfterMoveSentAgainOnceThenNotAgain();
    void OpenDraftHashDiffersFromReplyShowsChangedNotDraft();
    void OpenDraftHashEqualsReplyStillShowsDraft();
    void SaveAsShownOnDraftChangedSendsSaveWithReplyHashAndDraftText();
    void TabMenuShowChangesOnDraftChangedSendsReadNotDraftWindow();
    void ActivationWhileDraftChangedLineShownStartsNoDraftBanner();
    void ReadOnlyOpenShowsLineAndNoSave();
    void ReadOnlyOpenNoDirectoryShowsBanner();
    void DraftBroughtBackBannerDiscardTogglesTextAndHash();
    void DiscardThenUndoRepeatedlyTracksModifiedByText();
    void HideDraftBannerHidesLineKeepsText();
    void RefusedWhileDraftShownKeepsDraftThenShowsRefused();
    void BannerAndButtonTakeNoFocus();
    void SaveReplyOfAClosedNoteChangesNothing();
};

namespace {

void TakeCheck(NotesWindow& r, const QString& key, const QString& text, const QString& hash, bool readOnly = false) {
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), key}, {QStringLiteral("text"), text},
                                    {QStringLiteral("hash"), hash},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("readOnly"), readOnly},
                                    {QStringLiteral("reason"), readOnly ? nr::Word(em::disk::kReasonTooLarge) : QString()},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
}

QPushButton* BannerDiscard(NotesWindow& r, const QString& key) {
    return r.TabOf(key)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
}

}  

namespace {

em::VersionWindow* OpenChangedWindow(NotesWindow& r, const QString& key, const QString& text, const QString& hash) {
    r.requests.clear();
    QTest::mouseClick(r.TabOf(key)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton")),
                      Qt::LeftButton);
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                  {QStringLiteral("key"), key}, {QStringLiteral("hash"), hash},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), text}});
    QCoreApplication::sendPostedEvents();
    const QList<em::VersionWindow*> windows = r.window.findChildren<em::VersionWindow*>();
    return windows.isEmpty() ? nullptr : windows.last();
}

QPushButton* UseButton(em::VersionWindow* window, const char* pane) {
    return window->findChild<QPushButton*>(QStringLiteral("coverChangedUse") + QLatin1StringView(pane));
}

qsizetype LiveVersionWindows(NotesWindow& r) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    return r.window.findChildren<em::VersionWindow*>().size();
}

}  

void WindowChangedTest::UseThisExternalTakesSeenTextWritesNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    r.requests.clear();
    r.sent.clear();
    QTest::mouseClick(UseButton(win, "External"), Qt::LeftButton);
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("other"));
    QVERIFY(!r.Pane().Modified(kN3));
    QVERIFY(!r.RequestNames().contains(nr::Word(em::disk::kSaveNote)));
    QCOMPARE(r.Count(em::person_actions::kDiscardEdits), 1);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QCOMPARE(LiveVersionWindows(r), 0);
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
    QVERIFY(r.Pane().Modified(kN3));
    r.requests.clear();
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
}

void WindowChangedTest::UseThisOriginalSavesItWithSeenHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    r.requests.clear();
    QTest::mouseClick(UseButton(win, "Original"), Qt::LeftButton);
    QCOMPARE(r.RequestNames().count(nr::Word(em::disk::kSaveNote)), 1);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("text")).toString(), QStringLiteral("hello"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QCOMPARE(LiveVersionWindows(r), 0);
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
}

void WindowChangedTest::UseThisDraftSavesWindowsDraftText() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    r.Type(kN3, QStringLiteral("y"));
    r.requests.clear();
    QTest::mouseClick(UseButton(win, "Draft"), Qt::LeftButton);
    QCOMPARE(r.RequestNames().count(nr::Word(em::disk::kSaveNote)), 1);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("text")).toString(), QStringLiteral("hellox"));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("helloxy"));
}

void WindowChangedTest::UseThisStaleWindowDisabled() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    QVERIFY(UseButton(win, "External")->isEnabled());
    TakeCheck(r, kN3, QStringLiteral("third"), QStringLiteral("h3"));
    QVERIFY(!UseButton(win, "Original")->isEnabled());
    QVERIFY(!UseButton(win, "External")->isEnabled());
    QVERIFY(!UseButton(win, "Draft")->isEnabled());
    r.requests.clear();
    emit win->UseClicked(em::VersionWindow::PaneId::Original);
    QVERIFY(r.requests.isEmpty());
    QCOMPARE(r.Pane().PageOf(kN3)->Text(), QStringLiteral("hellox"));
}

void WindowChangedTest::UseThisExternalOnReadOnlyTabTakesReplyState() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)},
                                   {QStringLiteral("text"), QStringLiteral("big")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("read_only"), true},
                                   {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor->IsReadOnly());
    TakeCheck(r, kN3, QStringLiteral("small"), QStringLiteral("h2"));
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(!saveAsShown->isVisible());
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("small"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    QVERIFY(!UseButton(win, "Original")->isEnabled());
    QVERIFY(!UseButton(win, "Draft")->isEnabled());
    QTest::mouseClick(UseButton(win, "External"), Qt::LeftButton);
    QVERIFY(!editor->IsReadOnly());
    QCOMPARE(editor->Text(), QStringLiteral("small"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::UseThisExternalReadOnlyReplyMakesTabReadOnly() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    TakeCheck(r, kN3, QStringLiteral("huge"), QStringLiteral("h2"), true);
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("huge"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    QVERIFY(!UseButton(win, "Original")->isEnabled());
    QTest::mouseClick(UseButton(win, "External"), Qt::LeftButton);
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor->IsReadOnly());
    QCOMPARE(editor->Text(), QStringLiteral("huge"));
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note is too big to edit here."));
}

void WindowChangedTest::UseThisWhileChangedHiddenOnCleanNoteSaves() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton")), Qt::LeftButton);
    QVERIFY(!r.Pane().CanSaveActive());
    r.requests.clear();
    QTest::mouseClick(UseButton(win, "Original"), Qt::LeftButton);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("text")).toString(), QStringLiteral("hello"));
}

void WindowChangedTest::UseThisWhileSaveOutDoesNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* win = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(win != nullptr);
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton")), Qt::LeftButton);
    r.Pane().SaveActive();
    QCOMPARE(r.RequestNames().last(), nr::Word(em::disk::kSaveNote));
    r.requests.clear();
    r.sent.clear();
    QTest::mouseClick(UseButton(win, "Original"), Qt::LeftButton);
    QTest::mouseClick(UseButton(win, "External"), Qt::LeftButton);
    QVERIFY(r.requests.isEmpty());
    QVERIFY(r.sent.isEmpty());
    QCOMPARE(r.Pane().PageOf(kN3)->Text(), QStringLiteral("hellox"));
    QCOMPARE(LiveVersionWindows(r), 1);
}

void WindowChangedTest::UseThisStaleWindowNotReusedWhenCurrentAgain() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    em::VersionWindow* first = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    TakeCheck(r, kN3, QStringLiteral("third"), QStringLiteral("h3"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(!UseButton(first, "External")->isEnabled());
    em::VersionWindow* second = OpenChangedWindow(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(second != nullptr && second != first);
    QVERIFY(UseButton(second, "External")->isEnabled());
}

void WindowChangedTest::ChangedSaveAsShownOnCleanNoteSendsSaveWithSeenHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(!r.Pane().Modified(kN3));
    QVERIFY(r.Pane().CanSaveActive());
    r.requests.clear();
    r.Pane().SaveActive();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("text")).toString(), QStringLiteral("hello"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::ChangedSaveAsShownWithSeenTextWritesNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    TakeCheck(r, kN3, QStringLiteral("hellox"), QStringLiteral("h2"));
    r.Type(kN3, QStringLiteral("x"));
    r.requests.clear();
    r.sent.clear();
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShown != nullptr && saveAsShown->isVisible());
    QTest::mouseClick(saveAsShown, Qt::LeftButton);
    QVERIFY(!r.RequestNames().contains(nr::Word(em::disk::kSaveNote)));
    QCOMPARE(r.Count(em::person_actions::kDiscardEdits), 1);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QVERIFY(!r.Pane().Modified(kN3));
    r.Type(kN3, QStringLiteral("y"));
    r.requests.clear();
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
}

void WindowChangedTest::ChangedHideUntilNextActivation() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    auto* hide = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(hide != nullptr && hide->isVisible());
    QTest::mouseClick(hide, Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Click(kN3);
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QCOMPARE(BannerDiscard(r, kN3)->text(), QStringLiteral("&Discard"));
}

void WindowChangedTest::ChangedMenuShowChangesEnabledOnCleanNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.Pane().CanShowChanges(kN3));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(r.Pane().CanShowChanges(kN3));
    r.requests.clear();
    r.Pane().ShowChanges(kN3);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kReadNote)});
}

void WindowChangedTest::ChangedHideOnReadOnlyTabComesBackOnActivation() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)},
                                   {QStringLiteral("text"), QStringLiteral("big")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("read_only"), true},
                                   {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)}});
    QCoreApplication::sendPostedEvents();
    TakeCheck(r, kN3, QStringLiteral("small"), QStringLiteral("h2"));
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton")), Qt::LeftButton);
    QVERIFY(!r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN3);
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
}

void WindowChangedTest::EqualHashCheckKeepsDraftReapplyLabel() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"), QString(), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    QPushButton* discard = BannerDiscard(r, kN3);
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(discard->text(), QStringLiteral("&Re-apply"));
    TakeCheck(r, kN3, QStringLiteral("disk text"), QStringLiteral("h"));
    QCOMPARE(discard->text(), QStringLiteral("&Re-apply"));
}

void WindowChangedTest::OkSaveWhileChangedHiddenEndsChangedState() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton")), Qt::LeftButton);
    r.requests.clear();
    r.Pane().SaveActive();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h"));
    const qint64 revision = r.requests.last().args.value(QStringLiteral("revision")).toInteger();
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), r.LastRequestId()},
                                   {QStringLiteral("revision"), revision},
                                   {QStringLiteral("hash"), QStringLiteral("h3")}});
    QCoreApplication::sendPostedEvents();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::ChangedHideHidesDraftLineAndKeepsOwnLabel() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"), QString(), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    QPushButton* discard = BannerDiscard(r, kN3);
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(discard->text(), QStringLiteral("&Re-apply"));
    TakeCheck(r, kN3, QStringLiteral("other"), QStringLiteral("h2"));
    QVERIFY(!discard->isVisible());
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton")), Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN3);
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QCOMPARE(discard->text(), QStringLiteral("&Re-apply"));
}

void WindowChangedTest::SaveAsShownSendsSaveWithSeenHashBannerGoes() {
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
    r.requests.clear();
    r.Pane().SaveChangedAsShown(kN3);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::CtrlSWhileChangedShownDoesSameAsSaveAsShown() {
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
    r.requests.clear();
    r.Pane().SaveActive();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::CheckReadOnlyModifiedHidesSaveAsShownSaveDoesNothing() {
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
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    auto* saveAsShown = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShown != nullptr);
    QVERIFY(!saveAsShown->isVisible());
    r.requests.clear();
    r.Pane().SaveChangedAsShown(kN3);
    QVERIFY(r.RequestNames().isEmpty());
    r.Pane().SaveActive();
    QVERIFY(r.RequestNames().isEmpty());
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:05:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(saveAsShown->isVisible());
}

void WindowChangedTest::SaveAsShownRefusedNotFoundAfterMoveSentAgainWithSeenHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    r.Pane().SaveChangedAsShown(kN1);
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
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
}

void WindowChangedTest::ShowChangesOnChangedSendsReadNoteOpensVersionWindow() {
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
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    r.requests.clear();
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kReadNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    const QString id = r.LastRequestId();
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* win = r.window.findChildren<em::VersionWindow*>().first();
    QVERIFY(win->findChild<QPlainTextEdit*>(QStringLiteral("coverVersionWindowText")) == nullptr);
    QVERIFY(win->findChild<QCheckBox*>(QStringLiteral("coverVersionWindowOriginal")) == nullptr);
    const auto pane = [win](const char* name) {
        return dynamic_cast<em::LineNumberedText*>(
            win->findChild<QPlainTextEdit*>(QStringLiteral("coverChangedText") + QLatin1StringView(name)));
    };
    const auto header = [win](const char* name) {
        return win->findChild<QLabel*>(QStringLiteral("coverChangedHeader") + QLatin1StringView(name))->text();
    };
    QVERIFY(pane("Original") != nullptr && pane("External") != nullptr && pane("Draft") != nullptr);
    QCOMPARE(pane("Original")->toPlainText(), QStringLiteral("hello"));
    QVERIFY(pane("Original")->extraSelections().isEmpty());
    QCOMPARE(pane("External")->toPlainText(), QStringLiteral("disk text"));
    QVERIFY(pane("External")->extraSelections().isEmpty());
    QCOMPARE(pane("Draft")->toPlainText(), QStringLiteral("hello\nhellox"));
    QCOMPARE(pane("Draft")->extraSelections().size(), 2);
    QCOMPARE(pane("Draft")->Numbers(), (std::vector<QString>{QString(), QStringLiteral("1")}));
    QCOMPARE(header("Original"), QStringLiteral("Original"));
    QVERIFY(header("External").startsWith(QStringLiteral("External: 2026-")));
    QVERIFY(header("Draft").startsWith(QStringLiteral("Draft: ")));
    QVERIFY(header("Draft") != QStringLiteral("Draft: no edits"));
    QCOMPARE(win->windowTitle(), QStringLiteral("Changes — Notes"));
    const auto copy = [win](const char* name) {
        QTest::mouseClick(win->findChild<QPushButton*>(QStringLiteral("coverChangedCopy") + QLatin1StringView(name)),
                          Qt::LeftButton);
        return QGuiApplication::clipboard()->text(QClipboard::Clipboard);
    };
    QCOMPARE(copy("Original"), QStringLiteral("hello"));
    QCOMPARE(copy("External"), QStringLiteral("disk text"));
    QCOMPARE(copy("Draft"), QStringLiteral("hellox"));
    QVERIFY(pane("Original")->verticalScrollBar() != pane("Draft")->verticalScrollBar());
    QTest::mouseClick(BannerDiscard(r, kN3), Qt::LeftButton);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
}

void WindowChangedTest::ChangedWindowNoEditsDraftNotColoured() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    TakeCheck(r, kN3, QStringLiteral("disk text"), QStringLiteral("h2"));
    r.requests.clear();
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton")),
                      Qt::LeftButton);
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                  {QStringLiteral("key"), QString(kN3)}, {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* win = r.window.findChildren<em::VersionWindow*>().first();
    QCOMPARE(win->findChild<QLabel*>(QStringLiteral("coverChangedHeaderDraft"))->text(), QStringLiteral("Draft: no edits"));
    auto* draft = win->findChild<QPlainTextEdit*>(QStringLiteral("coverChangedTextDraft"));
    QCOMPARE(draft->toPlainText(), QStringLiteral("hello"));
    QVERIFY(draft->extraSelections().isEmpty());
}

void WindowChangedTest::ChangedWindowOriginalNotKnown() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h2")},
         {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:00:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    r.requests.clear();
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton")),
                      Qt::LeftButton);
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("ok"), true},
                                  {QStringLiteral("key"), QString(kN3)}, {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* win = r.window.findChildren<em::VersionWindow*>().first();
    QCOMPARE(win->windowTitle(), QStringLiteral("Changes — Notes"));
    QCOMPARE(win->findChild<QLabel*>(QStringLiteral("coverChangedHeaderOriginal"))->text(),
             QStringLiteral("Original: not known"));
    QCOMPARE(win->findChild<QPlainTextEdit*>(QStringLiteral("coverChangedTextOriginal"))->toPlainText(),
             QStringLiteral("The draft was made from an older text."));
    QVERIFY(!win->findChild<QPushButton*>(QStringLiteral("coverChangedCopyOriginal"))->isEnabled());
    QVERIFY(!win->findChild<QPushButton*>(QStringLiteral("coverChangedUseOriginal"))->isEnabled());
    QVERIFY(win->findChild<QPushButton*>(QStringLiteral("coverChangedUseDraft"))->isEnabled());
    auto* draft = win->findChild<QPlainTextEdit*>(QStringLiteral("coverChangedTextDraft"));
    QCOMPARE(draft->toPlainText(), QStringLiteral("draft text"));
    QVERIFY(draft->extraSelections().isEmpty());
    QVERIFY(win->findChild<QLabel*>(QStringLiteral("coverChangedHeaderDraft"))->text().startsWith(QStringLiteral("Draft: 2026-")));
}

void WindowChangedTest::ShowChangesOnChangedAskedAgainSameTextsRaisesSameWindow() {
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
    QString id = r.LastRequestId();
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* first = r.window.findChildren<em::VersionWindow*>().first();
    QTest::mouseClick(showChanges, Qt::LeftButton);
    id = r.LastRequestId();
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    const QList<em::VersionWindow*> windows = r.window.findChildren<em::VersionWindow*>();
    QCOMPARE(windows.size(), 1);
    QCOMPARE(windows.first(), first);
}

void WindowChangedTest::ShowChangesOnChangedNewerHashUpdatesSeenHashAndSaveAsShownUsesIt() {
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
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h3")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T05:06:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("newer disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Modified externally at 2026-01-02 05:06."));
    r.requests.clear();
    r.Pane().SaveChangedAsShown(kN3);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h3"));
}

void WindowChangedTest::ShowChangesOnChangedReplyAfterSaveAsShownOpensNoWindow() {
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
    r.Pane().SaveChangedAsShown(kN3);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowChangedTest::ShowChangesOnChangedReplyAfterTabClosedOpensNoWindow() {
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
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("key"), QString(kN3)},
                                  {QStringLiteral("hash"), QStringLiteral("h2")},
                                  {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                  {QStringLiteral("text"), QStringLiteral("disk text")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowChangedTest::OpenDraftHashDiffersFromReplyShowsChangedNotDraft() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h2")},
         {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h1")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-01T00:00:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Modified externally at 2026-01-02 03:04."));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
}

void WindowChangedTest::OpenDraftHashEqualsReplyStillShowsDraft() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h")},
         {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-01T00:00:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
}

void WindowChangedTest::SaveAsShownOnDraftChangedSendsSaveWithReplyHashAndDraftText() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h2")},
         {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h1")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-01T00:00:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    r.requests.clear();
    r.Pane().SaveChangedAsShown(kN3);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("text")).toString(), QStringLiteral("draft text"));
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::TabMenuShowChangesOnDraftChangedSendsReadNotDraftWindow() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(
        r.core.LastId(),
        {{QStringLiteral("key"), QString(kN3)},
         {QStringLiteral("text"), QStringLiteral("disk text")},
         {QStringLiteral("hash"), QStringLiteral("h2")},
         {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
         {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), QStringLiteral("draft text")},
                                               {QStringLiteral("hash"), QStringLiteral("h1")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-01T00:00:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    r.requests.clear();
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN3);
    ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kReadNote)});
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowChangedTest::ActivationWhileDraftChangedLineShownStartsNoDraftBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("disk text"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    const QString line = r.Pane().LineOf(kN3);
    QVERIFY(line.startsWith(QStringLiteral("Modified externally at ")));
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN3));
    QCOMPARE(r.Pane().LineOf(kN3), line);
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowChangedTest::ShowChangesOnChangedRefusedNotFoundAfterMoveSentAgainOnceThenNotAgain() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    const QString id = r.LastRequestId();
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), moved},
                                   {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                                   {QStringLiteral("items"), With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCOMPARE(r.requests.size(), 1);
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("key"), QString(kN1)},
                                  {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.requests.size(), 2);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), moved);
    const QString id2 = r.LastRequestId();
    r.Pane().TakeRead(QJsonObject{{QStringLiteral("id"), id2}, {QStringLiteral("ok"), false}, {QStringLiteral("key"), moved},
                                  {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.requests.size(), 2);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowChangedTest::ReadOnlyOpenShowsLineAndNoSave() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)},
                                   {QStringLiteral("text"), QStringLiteral("big")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("read_only"), true},
                                   {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor->IsReadOnly());
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note is too big to edit here."));
    QVERIFY(!r.Pane().CanSaveActive());
}

void WindowChangedTest::ReadOnlyOpenNoDirectoryShowsBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)},
                                   {QStringLiteral("text"), QStringLiteral("hello")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("read_only"), true},
                                   {QStringLiteral("reason"), nr::Word(em::disk::kReasonNoDirectory)}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor->IsReadOnly());
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Edits to this note cannot be kept here, so it opens read-only."));
    QVERIFY(!r.Pane().CanSaveActive());
}

void WindowChangedTest::DraftBroughtBackBannerDiscardTogglesTextAndHash() {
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
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discard != nullptr);
    QVERIFY(discard->isVisible());
    QCOMPARE(discard->text(), QStringLiteral("&Discard"));
    r.sent.clear();
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kDiscardEdits)});
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    QCOMPARE(discard->text(), QStringLiteral("&Re-apply"));
    r.sent.clear();
    QTest::mouseClick(discard, Qt::LeftButton);
    QVERIFY(r.sent.isEmpty());
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));
    QCOMPARE(discard->text(), QStringLiteral("&Discard"));
}

void WindowChangedTest::DiscardThenUndoRepeatedlyTracksModifiedByText() {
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
    QTest::mouseClick(discard, Qt::LeftButton);  
    QTest::mouseClick(discard, Qt::LeftButton);  
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
    constexpr int kMaxUndoSteps = 10;
    int steps = 0;
    while (editor->CanUndo()) {
        editor->Undo();
        const bool star = r.TabText(kN3).endsWith(QStringLiteral(" *"));
        QCOMPARE(star, editor->Text() != QStringLiteral("disk text"));
        QVERIFY(++steps <= kMaxUndoSteps);
    }
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    QVERIFY(!r.TabText(kN3).endsWith(QStringLiteral(" *")));
}

[[nodiscard]] static QMenu* MenuOf(em::NoteEditor* editor) {
    if (auto* plain = dynamic_cast<em::PlainNoteEditor*>(editor)) {
        return plain->MakeMenu(QPoint(0, 0));
    }
    return dynamic_cast<em::LumosNoteEditor*>(editor)->MakeMenu(QPoint(0, 0));
}

void WindowChangedTest::HideDraftBannerHidesLineKeepsText() {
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
    auto* banner = r.TabOf(kN3)->findChild<QWidget*>(QStringLiteral("coverNoteBanner"));
    QVERIFY(banner != nullptr);
    auto* showChanges = banner->findChild<QWidget*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    auto* discard = banner->findChild<QWidget*>(QStringLiteral("coverNoteBannerButton"));
    auto* saveAsShown = banner->findChild<QWidget*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    auto* hide = banner->findChild<QWidget*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(showChanges != nullptr && discard != nullptr && saveAsShown != nullptr && hide != nullptr);
    QVERIFY(showChanges->x() < discard->x());
    QVERIFY(discard->x() < saveAsShown->x());
    QVERIFY(saveAsShown->x() < hide->x());

    std::unique_ptr<QMenu> before(MenuOf(editor));
    for (QAction* action : before->actions()) {
        QVERIFY(action->text() != QStringLiteral("Show the draft bar"));
    }

    auto* dismiss = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(dismiss != nullptr);
    QVERIFY(dismiss->isVisible());
    const qsizetype before_sent = r.sent.size();
    QTest::mouseClick(dismiss, Qt::LeftButton);
    QCOMPARE(r.sent.size(), before_sent);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
    QVERIFY(r.TabText(kN3).endsWith(QStringLiteral(" *")));

    std::unique_ptr<QMenu> afterHide(MenuOf(editor));
    QVERIFY(!afterHide->actions().isEmpty());
    QAction* showItem = afterHide->actions().constFirst();
    QCOMPARE(showItem->text(), QStringLiteral("Show the draft bar"));

    showItem->trigger();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));

    r.Pane().SaveActive();
    r.core.Reply(r.requests.last().id, QJsonObject{});
    QCoreApplication::sendPostedEvents();
    std::unique_ptr<QMenu> afterSave(MenuOf(editor));
    for (QAction* action : afterSave->actions()) {
        QVERIFY(action->text() != QStringLiteral("Show the draft bar"));
    }
}

void WindowChangedTest::RefusedWhileDraftShownKeepsDraftThenShowsRefused() {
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
    r.Pane().TakeReloadRefused(QJsonObject{{QStringLiteral("key"), QString(kN3)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    r.Pane().DiscardChanges(kN3);
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be read again."));
}

void WindowChangedTest::BannerAndButtonTakeNoFocus() {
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
                                               {QStringLiteral("hash"), QStringLiteral("dh")},
                                               {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}});
    QCoreApplication::sendPostedEvents();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor->hasFocus());
    QWidget* tab = r.TabOf(kN3);
    auto* banner = tab->findChild<QWidget*>(QStringLiteral("coverNoteBanner"));
    auto* discard = tab->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(banner != nullptr);
    QVERIFY(discard != nullptr);
    QCOMPARE(banner->focusPolicy(), Qt::NoFocus);
    QCOMPARE(discard->focusPolicy(), Qt::NoFocus);
    QTest::mouseClick(discard, Qt::LeftButton);
    QVERIFY(editor->hasFocus());
}

void WindowChangedTest::SaveReplyOfAClosedNoteChangesNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(r.Pane().PageOf(kN3) == nullptr);
}

namespace {
const Area kArea{&MakeArea<WindowChangedTest>};
}  

}  

#include "window_changed_test.moc"
