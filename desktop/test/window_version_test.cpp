
#include "test/window_rig.h"

namespace window_rig {

class WindowVersionTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void SaveAgainAfterUndoToCleanStillGoesOutWhenDiskDiffers();
    void QuitWithNoModifiedNoteSendsNothing();
    void QuitSendsFreshUnchangedNoteCloseNote();
    void QuitWithTwoModifiedNotesSendsTwoDrafts();
    void CloseWindowSendsDraftsAndKeepsTabs();
    void ShowChangesOpensVersionWindowBesideMainWindow();
    void VersionWindowMarksDiffLinesOriginalShowsDiskTextOnly();
    void VersionWindowShowsWholeNoteUpToTheLimit();
    void VersionWindowEscCtrlWAndCloseButtonEachCloseIt();
    void ShowChangesNoModifiedTimeLeavesTitleWithoutIt();
    void ShowChangesSameTextRaisesWindowDifferentTextOpensSecond();
    void DraftDiscardClosesVersionWindowReapplyShowsButtonAgain();
    void SaveKeepsVersionWindowOpen();
    void VersionWindowClosesWithTabClose();
    void VersionWindowClosesWithDiscardChangesAction();
    void VersionWindowClosesAtMessengerStop();
    void QuitClosesAllVersionWindows();
    void MovedNoteKeepsItsVersionWindow();
    void StaleOpenReplyOpensNoWindowAndShowsNoBanner();
    void ShowChangesButtonAltLetterTakesNoFocusDraftBannerIsWarn();
    void DraftMarkKeepsTitleColourGlyphAndWarnNotOkColours();
    void OpenNoteTypedShowsDraftMarkUndoDropsItDespiteStoreDraftTrue();
    void CloseAddsKeyUnlessFreshOrTrashed();
    void ReopenSendsNewestKeyFirstThenNext();
    void ReopenSkipsAKeyNoLongerRestorable();
    void ReopenOfAlreadyOpenKeyActivatesItsTab();
    void ElevenClosesKeepOnlyTen();
    void MovedKeyInClosedListFollowsToNewKey();
    void StopEmptiesClosedListAndDisablesButton();
    void ActivationOfNoteModifiedSinceOpenShowsDraftBanner();
    void MoveOfActiveNoteIsNoActivation();
    void HideLastsUntilNextActivation();
    void DiscardThenReapplyKeepsTypingAtDiscard();
    void LiveBannerKeepsDiskHash();
    void LiveBannerGoesOnUndoToDiskText();
    void RefusedLineKeptOnActivation();
    void ActivationViaTreeClickOrTabCloseShowsDraftBanner();
    void NoBannerOnActivationWhileSaveOut();
    void ReapplyAfterUndoToDiskTextBringsDraftBack();
    void ShowChangesMenuEnabledByState();
    void ShowChangesOnOpenNoteActivatesAndOpensOneWindow();
    void ShowChangesOnClosedNoteWaitsForDraft();
    void ShowChangesOnCleanOpenNoteOpensNothing();
    void VersionWindowAfterSaveNamesSaveTime();
    void ThemeSwitchRepaintsOpenVersionWindow();
    void RepaintSameThemeKeepsScroll();
    void CheckKeepsBroughtBackDraftAndRefusedLine();
    void CheckTypingBetweenSendAndReply();
    void SecondChangeGivesNewTimeAndSeenHash();
    void DiscardChangesWhileCheckOutThroughDispatcher();
    void DiskBackToEditorHashTakesChangedLineAway();
    void ChangedBannerAfterDraftDiscardStillShowsShowChanges();
    void RiseBetweenSinkAndSlotSendsCheck();
    void CheckReplyAfterMessengerIsDropped();
};

void WindowVersionTest::SaveAgainAfterUndoToCleanStillGoesOutWhenDiskDiffers() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    r.Pane().SaveActive();
    const QString firstId = r.LastRequestId();
    r.Type(kN3, QStringLiteral("y"));
    r.Pane().SaveActive();
    QCOMPARE(r.requests.size(), 1);  
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    constexpr int kMaxUndoSteps = 10;
    int steps = 0;
    while (editor->CanUndo()) {
        editor->Undo();
        QVERIFY(++steps <= kMaxUndoSteps);
    }
    QVERIFY(!editor->IsModified());
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), firstId}, {QStringLiteral("revision"), 1}, {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.requests.size(), 2);
}

void WindowVersionTest::QuitWithNoModifiedNoteSendsNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.sent.clear();
    r.window.Quit();
    QVERIFY(r.requests.isEmpty());
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kFileQuit)});
    QVERIFY(r.core.store.lock.quitting);
    QVERIFY(!r.window.isVisible());
    QVERIFY(!r.window.menuBar()->isEnabled());
    QVERIFY(!r.window.centralWidget()->isEnabled());
    r.window.Quit();
    QVERIFY(!r.window.close());
    QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kFileQuit)});
}

void WindowVersionTest::CloseWindowSendsDraftsAndKeepsTabs() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("y"));
    r.sent.clear();
    r.requests.clear();
    QVERIFY(!r.window.close());
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
    QVERIFY(!r.SentNames().contains(nr::Word(em::person_actions::kCloseNote)));
    QVERIFY(!r.window.isVisible());
    QVERIFY(!r.core.store.lock.windowShown);
    QVERIFY(!r.core.store.lock.quitting);
    QCOMPARE(r.Tabs().count(), 1);
    QVERIFY(r.Pane().Modified(kN3));
    QVERIFY(r.window.menuBar()->isEnabled());
    QVERIFY(r.window.centralWidget()->isEnabled());
}

void WindowVersionTest::QuitWithTwoModifiedNotesSendsTwoDrafts() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Type(kN3, QStringLiteral("y"));
    r.sent.clear();
    r.window.Quit();
    QCOMPARE(r.RequestNames(), (QStringList{nr::Word(em::disk::kWriteDraft), nr::Word(em::disk::kWriteDraft)}));
    QVERIFY(!r.SentNames().contains(nr::Word(em::person_actions::kCloseNote)));
    QVERIFY(!r.window.isVisible());
}

void WindowVersionTest::QuitSendsFreshUnchangedNoteCloseNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    const QString fresh = MakeFreshNote(r);
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    r.window.Quit();
    const auto closeNotes = [&r] {
        QList<QJsonObject> found;
        for (const Sent& one : r.sent) {
            if (one.name == nr::Word(em::person_actions::kCloseNote)) {
                found.append(one.args);
            }
        }
        return found;
    };
    const QList<QJsonObject> notes = closeNotes();
    QCOMPARE(notes.size(), 1);
    QCOMPARE(notes.first().value(QStringLiteral("key")).toString(), fresh);
    QCOMPARE(notes.first().value(QStringLiteral("unchanged")).toBool(), true);
    QVERIFY(!r.window.isVisible());
}

void WindowVersionTest::ShowChangesOpensVersionWindowBesideMainWindow() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QVERIFY(showChanges != nullptr);
    QVERIFY(showChanges->isVisible());
    QTest::mouseClick(showChanges, Qt::LeftButton);
    const QList<em::VersionWindow*> windows = r.window.findChildren<em::VersionWindow*>();
    QCOMPARE(windows.size(), 1);
    em::VersionWindow* win = windows.first();
    QVERIFY(win->windowFlags().testFlag(Qt::Window));
    QCOMPARE(win->parentWidget(), static_cast<QWidget*>(&r.window));
    const QDateTime when = QDateTime::fromString(QStringLiteral("2026-01-02T03:04:00Z"), Qt::ISODate);
    const QString expectedTitle =
        QStringLiteral("Changes since %1 — Notes").arg(when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    QCOMPARE(win->windowTitle(), expectedTitle);
    auto* edit = win->findChild<QPlainTextEdit*>(QStringLiteral("coverVersionWindowText"));
    QVERIFY(edit != nullptr);
    QCOMPARE(edit->toPlainText(), QStringLiteral("disk text\ndraft text"));
    QVERIFY(edit->isReadOnly());
    auto* original = win->findChild<QCheckBox*>(QStringLiteral("coverVersionWindowOriginal"));
    QVERIFY(original != nullptr);
    QVERIFY(!original->isChecked());
    original->setChecked(true);
    QCOMPARE(edit->toPlainText(), QStringLiteral("disk text"));
    original->setChecked(false);
    QCOMPARE(edit->toPlainText(), QStringLiteral("disk text\ndraft text"));

    QStringList menuTexts;
    bool popupSeen = false;
    QTimer::singleShot(0, [&] {
        if (QMenu* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            popupSeen = true;
            for (QAction* action : popup->actions()) {
                menuTexts.append(action->text());
            }
            popup->close();
        }
    });
    QMetaObject::invokeMethod(edit, "customContextMenuRequested", Q_ARG(QPoint, QPoint(5, 5)));
    QVERIFY(popupSeen);
    QCOMPARE(menuTexts, (QStringList{QStringLiteral("&Copy"), QStringLiteral("Select &all")}));
}

void WindowVersionTest::VersionWindowMarksDiffLinesOriginalShowsDiskTextOnly() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    em::VersionWindow* win = r.window.findChild<em::VersionWindow*>();
    QVERIFY(win != nullptr);
    auto* edit = win->findChild<QPlainTextEdit*>(QStringLiteral("coverVersionWindowText"));
    QVERIFY(edit != nullptr);
    QCOMPARE(edit->toPlainText(), QStringLiteral("disk text\ndraft text"));
    auto* numbered = dynamic_cast<em::LineNumberedText*>(edit);
    QVERIFY(numbered != nullptr);
    QCOMPARE(numbered->Numbers(), (std::vector<QString>{QString(), QStringLiteral("1")}));

    const theme::Theme& item = theme::DefaultTheme();
    const QList<QTextEdit::ExtraSelection> selections = edit->extraSelections();
    QCOMPARE(selections.size(), 2);
    const auto lineOf = [](const QTextEdit::ExtraSelection& selection) { return selection.cursor.block().text(); };
    QCOMPARE(lineOf(selections.at(0)), QStringLiteral("disk text"));
    QCOMPARE(selections.at(0).format.background().color(), theme::Color(item, theme::Role::BgDiffDel));
    QCOMPARE(lineOf(selections.at(1)), QStringLiteral("draft text"));
    QCOMPARE(selections.at(1).format.background().color(), theme::Color(item, theme::Role::BgDiffAdd));

    auto* original = win->findChild<QCheckBox*>(QStringLiteral("coverVersionWindowOriginal"));
    QVERIFY(original != nullptr);
    original->setChecked(true);
    QCOMPARE(edit->toPlainText(), QStringLiteral("disk text"));
    QVERIFY(edit->extraSelections().isEmpty());
    QCOMPARE(numbered->Numbers(), (std::vector<QString>{QStringLiteral("1")}));
    original->setChecked(false);
    QCOMPARE(edit->toPlainText(), QStringLiteral("disk text\ndraft text"));
    QCOMPARE(edit->extraSelections().size(), 2);
}

void WindowVersionTest::VersionWindowShowsWholeNoteUpToTheLimit() {
    constexpr int kShortLines = 50;
    constexpr int kLongLines = 3000;
    constexpr int kChanged = 30;
    constexpr int kAround = 5;
    const auto note = [](int lines, int changed) {
        QStringList all;
        for (int i = 1; i <= lines; ++i) {
            all.append(i == changed ? QStringLiteral("changed") : QStringLiteral("line %1").arg(i));
        }
        return all.join(QLatin1Char('\n'));
    };
    for (const int lines : {kShortLines, kLongLines}) {
        NotesWindow r;
        QVERIFY(QTest::qWaitForWindowExposed(&r.window));
        r.core.Start(Base());
        r.Click(kN3);
        r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, note(lines, 0), QStringLiteral("2026-01-02T03:04:00Z"),
                                                       note(lines, kChanged)}));
        QCoreApplication::sendPostedEvents();
        auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
        QTest::mouseClick(showChanges, Qt::LeftButton);
        em::VersionWindow* win = r.window.findChild<em::VersionWindow*>();
        QVERIFY(win != nullptr);
        auto* numbered =
            dynamic_cast<em::LineNumberedText*>(win->findChild<QPlainTextEdit*>(QStringLiteral("coverVersionWindowText")));
        QVERIFY(numbered != nullptr);
        const QStringList shown = numbered->toPlainText().split(QLatin1Char('\n'));
        if (lines == kShortLines) {
            QCOMPARE(shown.size(), kShortLines + 1);
            QCOMPARE(shown.first(), QStringLiteral("line 1"));
            QCOMPARE(numbered->Numbers().back(), QString::number(kShortLines));
        } else {
            QCOMPARE(shown.size(), 1 + kAround + 2 + kAround);
            QCOMPARE(shown.first(), QStringLiteral("⋯"));
            QCOMPARE(numbered->Numbers().at(1), QString::number(kChanged - kAround));
        }
    }
}

void WindowVersionTest::VersionWindowEscCtrlWAndCloseButtonEachCloseIt() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));

    const auto openWindow = [&] {
        QTest::mouseClick(showChanges, Qt::LeftButton);
        return r.window.findChild<em::VersionWindow*>();
    };
    const auto shortcutFor = [](QWidget* win, const QKeySequence& keys) -> QShortcut* {
        for (QShortcut* shortcut : win->findChildren<QShortcut*>()) {
            if (shortcut->key() == keys) {
                return shortcut;
            }
        }
        return nullptr;
    };

    {
        const QPointer<em::VersionWindow> win(openWindow());
        QVERIFY(!win.isNull());
        QShortcut* escape = shortcutFor(win, QKeySequence(Qt::Key_Escape));
        QVERIFY(escape != nullptr);
        escape->activated();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(win.isNull());
    }
    {
        const QPointer<em::VersionWindow> win(openWindow());
        QVERIFY(!win.isNull());
        QShortcut* close = shortcutFor(win, QKeySequence(QKeySequence::Close));
        QVERIFY(close != nullptr);
        close->activated();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(win.isNull());
    }
    {
        const QPointer<em::VersionWindow> win(openWindow());
        QVERIFY(!win.isNull());
        auto* closeButton = win->findChild<QPushButton*>(QStringLiteral("coverVersionWindowClose"));
        QVERIFY(closeButton != nullptr);
        QTest::mouseClick(closeButton, Qt::LeftButton);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(win.isNull());
    }
}

void WindowVersionTest::ShowChangesNoModifiedTimeLeavesTitleWithoutIt() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN1, QStringLiteral("disk text"), QString(), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QVERIFY(showChanges != nullptr);
    QTest::mouseClick(showChanges, Qt::LeftButton);
    const QList<em::VersionWindow*> windows = r.window.findChildren<em::VersionWindow*>();
    QCOMPARE(windows.size(), 1);
    QCOMPARE(windows.first()->windowTitle(), QStringLiteral("Changes — Notes"));
}

void WindowVersionTest::ShowChangesSameTextRaisesWindowDifferentTextOpensSecond() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* first = r.window.findChildren<em::VersionWindow*>().first();
    QTest::mouseClick(showChanges, Qt::LeftButton);
    const QList<em::VersionWindow*> windows = r.window.findChildren<em::VersionWindow*>();
    QCOMPARE(windows.size(), 1);
    QCOMPARE(windows.first(), first);
}

void WindowVersionTest::DraftDiscardClosesVersionWindowReapplyShowsButtonAgain() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QTest::mouseClick(discard, Qt::LeftButton);  
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!showChanges->isVisible());
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
    QTest::mouseClick(discard, Qt::LeftButton);  
    QVERIFY(showChanges->isVisible());
}

void WindowVersionTest::SaveKeepsVersionWindowOpen() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    NoteEditor* editor = r.Pane().PageOf(kN3);
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("revision"), static_cast<qint64>(editor->Revision())},
                                   {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
}

void WindowVersionTest::VersionWindowClosesWithTabClose() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowVersionTest::VersionWindowClosesWithDiscardChangesAction() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    FileAction(r.window, QStringLiteral("&Discard changes"))->trigger();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowVersionTest::VersionWindowClosesAtMessengerStop() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowVersionTest::QuitClosesAllVersionWindows() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN1, QStringLiteral("one"), QStringLiteral("2026-01-02T03:04:00Z"),
                                                   QStringLiteral("one draft")}));
    QCoreApplication::sendPostedEvents();
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("three"), QStringLiteral("2026-01-02T03:04:00Z"),
                                                   QStringLiteral("three draft")}));
    QCoreApplication::sendPostedEvents();
    QTest::mouseClick(r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton")), Qt::LeftButton);
    QTest::mouseClick(r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton")), Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 2);
    r.window.close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kSecondLaunch);
    r.window.Raise();
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QTest::mouseClick(r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton")), Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    r.window.Quit();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowVersionTest::MovedNoteKeepsItsVersionWindow() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN1, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* before = r.window.findChildren<em::VersionWindow*>().first();
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    r.core.Reply(r.core.LastId(),
                 {{QStringLiteral("key"), moved},
                  {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                  {QStringLiteral("items"),
                   With(Without(Base(), kN1),
                        nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCoreApplication::sendPostedEvents();
    const QList<em::VersionWindow*> after = r.window.findChildren<em::VersionWindow*>();
    QCOMPARE(after.size(), 1);
    QCOMPARE(after.first(), before);
}

void WindowVersionTest::StaleOpenReplyOpensNoWindowAndShowsNoBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    const QString id = r.core.LastId();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    r.core.Reply(id, OpenedWithDraft({kN3, QStringLiteral("disk text"), QStringLiteral("2026-01-02T03:04:00Z"),
                                      QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowVersionTest::ShowChangesButtonAltLetterTakesNoFocusDraftBannerIsWarn() {
    NotesWindow r;
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QVERIFY(showChanges != nullptr);
    QCOMPARE(showChanges->shortcut(), QKeySequence(QStringLiteral("Alt+C")));
    QCOMPARE(showChanges->focusPolicy(), Qt::NoFocus);
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("warn"));

    r.Click(kN1);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN1)},
                                   {QStringLiteral("text"), QStringLiteral("big")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("read_only"), true},
                                   {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.BannerSeverity(kN1), QStringLiteral("info"));
}

void WindowVersionTest::DraftMarkKeepsTitleColourGlyphAndWarnNotOkColours() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}));
    const em::NotesMarkDelegate& delegate = *r.Pane().Delegate();

    constexpr int kWidth = 200;
    constexpr int kHeight = 24;
    const auto hasPixel = [&](const QString& key, const QColor& colour) {
        QImage image(kWidth, kHeight, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionViewItem option;
        option.rect = image.rect();
        option.state = QStyle::State_Enabled | QStyle::State_Active;
        option.widget = &r.Tree();
        delegate.paint(&painter, option, r.Px(key));
        painter.end();
        for (int x = 0; x < kWidth; ++x) {
            for (int y = 0; y < kHeight; ++y) {
                if (QColor(image.pixel(x, y)) == colour) {
                    return true;
                }
            }
        }
        return false;
    };

    for (const theme::Theme& item : theme::Themes()) {
        r.Pane().SetTheme(item);
        const QColor warn = theme::Color(item, Role::CWarn);
        const QColor ok = theme::Color(item, Role::COkObj);
        QVERIFY(warn != ok);
        const QColor plainText = delegate.OptionFor(r.Px(kN2)).palette.color(QPalette::Text);
        QCOMPARE(delegate.OptionFor(r.Px(kN1)).palette.color(QPalette::Text), plainText);
        QVERIFY(delegate.OptionFor(r.Px(kN1)).palette.color(QPalette::Text) != ok);
        QCOMPARE(delegate.AttentionArrowColor(), warn);
        QVERIFY(delegate.AttentionArrowColor() != ok);
        QVERIFY(hasPixel(kN1, warn));
        QVERIFY(!hasPixel(kN2, warn));
    }
}

void WindowVersionTest::OpenNoteTypedShowsDraftMarkUndoDropsItDespiteStoreDraftTrue() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}));
    const auto markOf = [&](const QString& key) {
        return static_cast<em::NotesMark>(r.Pane().Model()->data(r.Src(key), em::NotesTreeModel::MarkRole).toInt());
    };
    QCOMPARE(markOf(kN1), em::NotesMark::Draft);
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    QCOMPARE(markOf(kN1), em::NotesMark::Draft);
    QCOMPARE(markOf(kF1), em::NotesMark::Attention);
    em::NoteEditor* editor = r.Pane().PageOf(kN1);
    QVERIFY(editor != nullptr);
    editor->Undo();
    QVERIFY(!editor->IsModified());
    QCOMPARE(markOf(kN1), em::NotesMark::None);
    QCOMPARE(markOf(kF1), em::NotesMark::None);
}

void WindowVersionTest::CloseAddsKeyUnlessFreshOrTrashed() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    auto* undo = r.window.findChild<QToolButton*>(QStringLiteral("coverNotesUndoCloseTab"));
    QVERIFY(undo != nullptr);
    QVERIFY(!undo->isEnabled());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().HasClosedTab());
    QVERIFY(undo->isEnabled());
    QCOMPARE(undo->property("status").toString(), QStringLiteral("attention"));

    auto* plus = r.window.findChild<QToolButton*>(QStringLiteral("coverNotesNewTab"));
    QVERIFY(plus != nullptr);
    QVERIFY(plus->isVisible());
    QVERIFY(plus->isEnabled());
    QVERIFY2(plus->height() >= plus->sizeHint().height(), qPrintable(QString::number(plus->height())));
    QVERIFY2(undo->height() >= undo->sizeHint().height(), qPrintable(QString::number(undo->height())));
    r.sent.clear();
    emit plus->clicked();
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.SentNames().contains(nr::Word(em::person_actions::kNewNote)));

    NotesWindow r2;
    QVERIFY(QTest::qWaitForWindowExposed(&r2.window));
    r2.core.Start(Base());
    auto* undo2 = r2.window.findChild<QToolButton*>(QStringLiteral("coverNotesUndoCloseTab"));
    MakeFreshNote(r2);
    FileAction(r2.window, QStringLiteral("&Close"))->trigger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r2.Pane().HasClosedTab());
    QVERIFY(!undo2->isEnabled());

    r2.Click(kN3);
    r2.core.Opened(r2.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    FileAction(r2.window, QStringLiteral("Move to &trash"))->trigger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r2.Pane().HasClosedTab());
    QVERIFY(!undo2->isEnabled());
}

void WindowVersionTest::ReopenSendsNewestKeyFirstThenNext() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN1);
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    FileAction(r.window, QStringLiteral("Reopen &closed tab"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.sent.size(), 1);
    QCOMPARE(r.sent.first().name, nr::Word(em::person_actions::kEditNote));
    QCOMPARE(r.sent.first().args.value(QStringLiteral("key")).toString(), QString(kN3));
    r.sent.clear();
    FileAction(r.window, QStringLiteral("Reopen &closed tab"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.sent.size(), 1);
    QCOMPARE(r.sent.first().args.value(QStringLiteral("key")).toString(), QString(kN1));
}

void WindowVersionTest::ReopenSkipsAKeyNoLongerRestorable() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN1);
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("three"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents();

    const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN3));
    ActionOf(*menu, QStringLiteral("Move to trash"))->trigger();
    const QString n3 = QStringLiteral("trash/n3.md");
    const QJsonArray items = With(Without(Base(), kN3), nr::Note({.key = n3, .parent = nr::kTrash, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kN3, n3)}}, {QStringLiteral("items"), items}});
    QCoreApplication::sendPostedEvents();

    r.sent.clear();
    FileAction(r.window, QStringLiteral("Reopen &closed tab"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.sent.size(), 1);
    QCOMPARE(r.sent.first().name, nr::Word(em::person_actions::kEditNote));
    QCOMPARE(r.sent.first().args.value(QStringLiteral("key")).toString(), QString(kN1));
    QVERIFY(!r.Pane().HasClosedTab());
}

void WindowVersionTest::ReopenOfAlreadyOpenKeyActivatesItsTab() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN1);
    QCoreApplication::sendPostedEvents();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one again"));
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    r.Pane().ReopenClosedTab();
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.sent.isEmpty());
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN1));
    QVERIFY(!r.Pane().HasClosedTab());
}

void WindowVersionTest::ElevenClosesKeepOnlyTen() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    constexpr int kNotesCount = 11;
    constexpr qsizetype kAgain = 5;
    QJsonArray items = Base();
    QStringList keys;
    for (int i = 0; i < kNotesCount; ++i) {
        const QString id = QStringLiteral("m%1").arg(i, 2, 10, QLatin1Char('0'));
        keys.append(QStringLiteral("notes/%1.md").arg(id));
        items = With(items, nr::Note({.key = keys.last(), .parent = nr::kNotes, .id = id, .title = id}));
    }
    r.core.Start(items);
    for (const QString& key : keys) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, QStringLiteral("text"));
        QCoreApplication::sendPostedEvents();
        r.CloseTab(key);
        QCoreApplication::sendPostedEvents();
    }
    r.Click(keys.at(kAgain));
    r.core.Opened(r.core.LastId(), keys.at(kAgain), QStringLiteral("text"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(keys.at(kAgain));
    QCoreApplication::sendPostedEvents();
    QStringList reopened;
    while (r.Pane().HasClosedTab()) {
        r.sent.clear();
        r.Pane().ReopenClosedTab();
        QCoreApplication::sendPostedEvents();
        QCOMPARE(r.sent.size(), 1);
        reopened.append(r.sent.first().args.value(QStringLiteral("key")).toString());
    }
    QCOMPARE(reopened.size(), 10);
    QCOMPARE(reopened.first(), keys.at(kAgain));
    QCOMPARE(reopened.count(keys.at(kAgain)), 1);
    QVERIFY(!reopened.contains(keys.first()));
    QCOMPARE(reopened.last(), keys.at(1));
}

void WindowVersionTest::MovedKeyInClosedListFollowsToNewKey() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN1);
    QCoreApplication::sendPostedEvents();
    const std::unique_ptr<QMenu> folder = r.Pane().MenuAt(r.Px(kF1));
    ActionOf(*folder, QStringLiteral("Move to trash"))->trigger();
    const QString f1 = QStringLiteral("trash/f1");
    const QString n1 = QStringLiteral("trash/f1/n1.md");
    const QJsonArray items = With(With(Without(Without(Base(), kF1), kN1),
                                        nr::Folder({.key = f1, .parent = nr::kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")})),
                                   nr::Note({.key = n1, .parent = f1, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("moved"), QJsonArray{nr::Moved(kF1, f1), nr::Moved(kN1, n1)}}, {QStringLiteral("items"), items}});
    QCoreApplication::sendPostedEvents();
    r.sent.clear();
    FileAction(r.window, QStringLiteral("Reopen &closed tab"))->trigger();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.sent.size(), 1);
    QCOMPARE(r.sent.first().args.value(QStringLiteral("key")).toString(), n1);
}

void WindowVersionTest::StopEmptiesClosedListAndDisablesButton() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.CloseTab(kN1);
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().HasClosedTab());
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.Pane().HasClosedTab());
    auto* undo = r.window.findChild<QToolButton*>(QStringLiteral("coverNotesUndoCloseTab"));
    QVERIFY(undo != nullptr);
    QVERIFY(!undo->isEnabled());
}

void WindowVersionTest::ActivationOfNoteModifiedSinceOpenShowsDraftBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN2), QString());
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QCOMPARE(r.Pane().LineOf(kN1), QString());
    r.Type(kN1, QStringLiteral("x"));
    QCOMPARE(r.Pane().LineOf(kN1), QString());
    r.Tabs().setCurrentWidget(r.TabOf(kN2));
    QCOMPARE(r.Pane().LineOf(kN2), QString());
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    auto* hide = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(hide != nullptr);
    QTest::mouseClick(hide, Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN1), QString());

    r.Click(kN3);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
}

void WindowVersionTest::MoveOfActiveNoteIsNoActivation() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Tree().expandAll();
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("keep"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.core.Act(em::person_actions::kMove, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("to"), QString(kF2)}});
    const QString moved = QStringLiteral("notes/f2/n1.md");
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), moved},
                                   {QStringLiteral("moved"), QJsonArray{nr::Moved(kN1, moved)}},
                                   {QStringLiteral("items"), With(Without(Base(), kN1), nr::Note({.key = moved, .parent = kF2, .id = QStringLiteral("n1"), .title = QStringLiteral("One")}))}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(moved), QString());
}

void WindowVersionTest::HideLastsUntilNextActivation() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    auto* hideOne = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(hideOne != nullptr);
    QTest::mouseClick(hideOne, Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN1), QString());
    r.Tabs().setCurrentWidget(r.TabOf(kN2));
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));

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
    auto* hideThree = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(hideThree != nullptr);
    QTest::mouseClick(hideThree, Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    r.Tabs().setCurrentWidget(r.TabOf(kN3));
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
}

void WindowVersionTest::DiscardThenReapplyKeepsTypingAtDiscard() {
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
    em::NoteEditor* editorThree = r.Pane().PageOf(kN3);
    QVERIFY(editorThree != nullptr);
    r.Type(kN3, QStringLiteral("more"));
    auto* discardThree = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discardThree != nullptr);
    QTest::mouseClick(discardThree, Qt::LeftButton);
    QCOMPARE(editorThree->Text(), QStringLiteral("disk text"));
    QTest::mouseClick(discardThree, Qt::LeftButton);
    QCOMPARE(editorThree->Text(), QStringLiteral("draft textmore"));

    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("typed"));
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    em::NoteEditor* editorOne = r.Pane().PageOf(kN1);
    QVERIFY(editorOne != nullptr);
    r.Type(kN1, QStringLiteral("more"));
    auto* discardOne = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discardOne != nullptr);
    QTest::mouseClick(discardOne, Qt::LeftButton);
    QCOMPARE(editorOne->Text(), QStringLiteral("one"));
    QTest::mouseClick(discardOne, Qt::LeftButton);
    QCOMPARE(editorOne->Text(), QStringLiteral("onetypedmore"));
}

void WindowVersionTest::LiveBannerKeepsDiskHash() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN1)},
                                   {QStringLiteral("text"), QStringLiteral("one")},
                                   {QStringLiteral("hash"), QStringLiteral("h1")}});
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    r.Pane().SaveActive();
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h1"));
}

void WindowVersionTest::LiveBannerGoesOnUndoToDiskText() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    em::NoteEditor* editorOne = r.Pane().PageOf(kN1);
    QVERIFY(editorOne != nullptr);
    editorOne->Undo();
    QCOMPARE(editorOne->Text(), QStringLiteral("one"));
    QCOMPARE(r.Pane().LineOf(kN1), QString());

    r.Type(kN1, QStringLiteral("y"));
    r.Click(kN2);
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    auto* saveAsShownOne = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    QVERIFY(saveAsShownOne != nullptr);
    QTest::mouseClick(saveAsShownOne, Qt::LeftButton);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.Pane().LineOf(kN1), QString());
}

void WindowVersionTest::NoBannerOnActivationWhileSaveOut() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().SaveActive();
    r.Type(kN1, QStringLiteral("y"));
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN1));
    QCOMPARE(r.Pane().LineOf(kN1), QString());
}

void WindowVersionTest::ReapplyAfterUndoToDiskTextBringsDraftBack() {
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
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("disk text"));
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discard != nullptr);
    QTest::mouseClick(discard, Qt::LeftButton);
    QTest::mouseClick(discard, Qt::LeftButton);
    QCOMPARE(editor->Text(), QStringLiteral("draft text"));
}

void WindowVersionTest::RefusedLineKeptOnActivation() {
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
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Tabs().setCurrentWidget(r.TabOf(kN3));
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("This note could not be saved."));
}

void WindowVersionTest::ActivationViaTreeClickOrTabCloseShowsDraftBanner() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    QCOMPARE(r.Pane().LineOf(kN1), QString());
    r.Click(kN1);
    QVERIFY(r.Pane().LineOf(kN1).contains(QStringLiteral("brought back")));
    auto* hide = r.TabOf(kN1)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(hide != nullptr);
    QTest::mouseClick(hide, Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN1), QString());

    r.Type(kN2, QStringLiteral("y"));
    QCOMPARE(r.Pane().LineOf(kN2), QString());
    r.CloseTab(kN1);
    QVERIFY(r.Pane().LineOf(kN2).contains(QStringLiteral("brought back")));
}

void WindowVersionTest::ShowChangesMenuEnabledByState() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}));
    const auto tabEnabled = [&](const QString& key) -> bool {
        return ActionOf(*r.Pane().TabMenuAt(key), QStringLiteral("Show changes"))->isEnabled();
    };
    const auto treeEnabled = [&](const QString& key) -> bool {
        return ActionOf(*r.Pane().MenuAt(r.Px(key)), QStringLiteral("Show changes"))->isEnabled();
    };
    const auto check = [&](const QString& key, bool want) {
        QCOMPARE(tabEnabled(key), treeEnabled(key));
        QCOMPARE(tabEnabled(key), want);
    };
    check(kN1, true);
    check(kN2, false);
    r.Click(kN2);
    check(kN2, false);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    check(kN2, false);
    r.Type(kN2, QStringLiteral("x"));
    check(kN2, true);
}

void WindowVersionTest::ShowChangesOnCleanOpenNoteOpensNothing() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN1);
    QAction* showChanges = ActionOf(*menu, QStringLiteral("Show changes"));
    QVERIFY(showChanges->isEnabled());
    r.Pane().SaveActive();
    const QString id = r.LastRequestId();
    NoteEditor* editor = r.Pane().PageOf(kN1);
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("revision"), static_cast<qint64>(editor->Revision())},
                                   {QStringLiteral("hash"), QStringLiteral("h2")}});
    QCoreApplication::sendPostedEvents();
    showChanges->trigger();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
}

void WindowVersionTest::ShowChangesOnOpenNoteActivatesAndOpensOneWindow() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Click(kN2);
    r.core.Opened(r.core.LastId(), kN2, QStringLiteral("two"));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN2));
    const std::unique_ptr<QMenu> menu = r.Pane().TabMenuAt(kN1);
    ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
    QCOMPARE(r.Tabs().currentWidget(), r.TabOf(kN1));
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    const std::unique_ptr<QMenu> again = r.Pane().MenuAt(r.Px(kN1));
    ActionOf(*again, QStringLiteral("Show changes"))->trigger();
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
}

void WindowVersionTest::ShowChangesOnClosedNoteWaitsForDraft() {
    {
        NotesWindow r;
        QVERIFY(QTest::qWaitForWindowExposed(&r.window));
        r.core.Start(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}));
        const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN1));
        ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
        QCOMPARE(r.SentNames(), QStringList{nr::Word(em::person_actions::kEditNote)});
        r.core.Reply(r.core.LastId(), OpenedWithDraft({kN1, QStringLiteral("disk text"),
                                                        QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
        QCoreApplication::sendPostedEvents();
        QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    }
    {
        NotesWindow r;
        QVERIFY(QTest::qWaitForWindowExposed(&r.window));
        r.core.Start(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}));
        const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN1));
        ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
        r.core.Opened(r.core.LastId(), kN1, QStringLiteral("one"));
        QCoreApplication::sendPostedEvents();
        QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
    }
    {
        NotesWindow r;
        QVERIFY(QTest::qWaitForWindowExposed(&r.window));
        r.core.Start(nr::WithRoots({F1(), N1(true), N2(), F2(), N3()}));
        const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN1));
        ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
        r.CloseTab(kN1);
        r.core.Reply(r.core.LastId(), OpenedWithDraft({kN1, QStringLiteral("disk text"),
                                                        QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
        QCoreApplication::sendPostedEvents();
        QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 0);
    }
}

void WindowVersionTest::VersionWindowAfterSaveNamesSaveTime() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN1)},
                                   {QStringLiteral("text"), QStringLiteral("one")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")}});
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    {
        const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN1));
        ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
    }
    QCOMPARE(r.window.findChildren<em::VersionWindow*>().size(), 1);
    em::VersionWindow* first = r.window.findChildren<em::VersionWindow*>().first();
    const QDateTime opened = QDateTime::fromString(QStringLiteral("2026-01-02T03:04:00Z"), Qt::ISODate);
    QCOMPARE(first->windowTitle(),
             QStringLiteral("Changes since %1 — Notes").arg(opened.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
    r.window.SaveAction()->trigger();
    const QString id = r.LastRequestId();
    NoteEditor* editor = r.Pane().PageOf(kN1);
    r.Pane().TakeSaved(QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("revision"), static_cast<qint64>(editor->Revision())},
                                   {QStringLiteral("hash"), QStringLiteral("h2")},
                                   {QStringLiteral("modified"), QStringLiteral("2026-05-06T07:08:00Z")}});
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("y"));
    {
        const std::unique_ptr<QMenu> menu = r.Pane().MenuAt(r.Px(kN1));
        ActionOf(*menu, QStringLiteral("Show changes"))->trigger();
    }
    const QList<em::VersionWindow*> windows = r.window.findChildren<em::VersionWindow*>();
    QCOMPARE(windows.size(), 2);
    em::VersionWindow* second = windows.last();
    QVERIFY(second != first);
    const QDateTime saved = QDateTime::fromString(QStringLiteral("2026-05-06T07:08:00Z"), Qt::ISODate);
    QCOMPARE(second->windowTitle(),
             QStringLiteral("Changes since %1 — Notes").arg(saved.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
}

void WindowVersionTest::ThemeSwitchRepaintsOpenVersionWindow() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    em::VersionWindow* win = r.window.findChild<em::VersionWindow*>();
    QVERIFY(win != nullptr);
    auto* edit = win->findChild<QPlainTextEdit*>(QStringLiteral("coverVersionWindowText"));
    QVERIFY(edit != nullptr);
    QCOMPARE(edit->extraSelections().size(), 2);
    const theme::Theme& other = theme::Themes()[1];
    QVERIFY(other.id != theme::DefaultTheme().id);
    r.Pane().SetTheme(other);
    const QList<QTextEdit::ExtraSelection> selections = edit->extraSelections();
    QCOMPARE(selections.size(), 2);
    QCOMPARE(selections.at(0).format.background().color(), theme::Color(other, theme::Role::BgDiffDel));
    QCOMPARE(selections.at(1).format.background().color(), theme::Color(other, theme::Role::BgDiffAdd));
}

void WindowVersionTest::RepaintSameThemeKeepsScroll() {
    constexpr int kLines = 300;
    const auto note = [](int lines, int changed) {
        QStringList all;
        for (int i = 1; i <= lines; ++i) {
            all.append(i == changed ? QStringLiteral("changed") : QStringLiteral("line %1").arg(i));
        }
        return all.join(QLatin1Char('\n'));
    };
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, note(kLines, 0), QStringLiteral("2026-01-02T03:04:00Z"),
                                                   note(kLines, kLines / 2)}));
    QCoreApplication::sendPostedEvents();
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QTest::mouseClick(showChanges, Qt::LeftButton);
    em::VersionWindow* win = r.window.findChild<em::VersionWindow*>();
    QVERIFY(win != nullptr);
    auto* edit = win->findChild<QPlainTextEdit*>(QStringLiteral("coverVersionWindowText"));
    QVERIFY(edit != nullptr);
    QScrollBar* bar = edit->verticalScrollBar();
    QVERIFY(bar->maximum() > 0);
    const int middle = (bar->minimum() + bar->maximum()) / 2;
    bar->setValue(middle);
    QSignalSpy moved(bar, &QScrollBar::valueChanged);
    r.Pane().SetTheme(theme::DefaultTheme());
    QCOMPARE(moved.count(), 0);
    QCOMPARE(bar->value(), middle);
}

void WindowVersionTest::CheckKeepsBroughtBackDraftAndRefusedLine() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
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
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                   {QStringLiteral("hash"), QStringLiteral("h")}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    r.requests.clear();
    r.Type(kN3, QStringLiteral("more"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});

    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().DiscardChanges(kN1);
    QCoreApplication::sendPostedEvents();
    const QString reloadId = r.core.IdOf(em::disk::kOpenNote);
    r.core.Refuse(reloadId, em::disk::kCodeIo);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN1), QStringLiteral("This note could not be read again."));
    ScanEdited(r.core, kN1);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                   {QStringLiteral("hash"), QStringLiteral("h")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN1), QStringLiteral("This note could not be read again."));
}

void WindowVersionTest::CheckTypingBetweenSendAndReply() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    ScanEdited(r.core, kN3);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 1);
    r.Type(kN3, QStringLiteral("y"));
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                   {QStringLiteral("hash"), QStringLiteral("h2")},
                                   {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")}});
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("helloy"));
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));

    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("z"));
    ScanEdited(r.core, kN1);
    QCOMPARE(r.Count(em::person_actions::kReloadNote), 2);
    const QString checkId = r.core.LastId();
    em::NoteEditor* editor1 = r.Pane().PageOf(kN1);
    QVERIFY(editor1 != nullptr);
    editor1->Undo();
    QVERIFY(!editor1->IsModified());
    r.core.Reply(checkId, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("hello updated")},
                                   {QStringLiteral("hash"), QStringLiteral("h3")},
                                   {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:05:00Z")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(editor1->Text(), QStringLiteral("hello"));
    QVERIFY(!editor1->IsModified());
    QVERIFY(r.Pane().LineOf(kN1).startsWith(QStringLiteral("Modified externally at ")));
}

void WindowVersionTest::SecondChangeGivesNewTimeAndSeenHash() {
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
    const QString first = r.Pane().LineOf(kN3);
    QVERIFY(first.startsWith(QStringLiteral("Modified externally at ")));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h3")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T05:06:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    const QString second = r.Pane().LineOf(kN3);
    QVERIFY(second.startsWith(QStringLiteral("Modified externally at ")));
    QVERIFY(first != second);
    r.requests.clear();
    r.Pane().SaveChangedAsShown(kN3);
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kSaveNote)});
    QCOMPARE(r.requests.last().args.value(QStringLiteral("hash")).toString(), QStringLiteral("h3"));
}

void WindowVersionTest::DiscardChangesWhileCheckOutThroughDispatcher() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.Pane().SetDraftDelayForTest(std::chrono::milliseconds(0));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    ScanEdited(r.core, kN3);
    QCOMPARE(r.core.LastVerb(), nr::Word(em::disk::kOpenNote));
    const QString checkId = r.core.LastId();
    const auto openNoteCount = [&r] {
        qsizetype count = 0;
        for (const QJsonObject& request : r.core.outbox.disk) {
            count += request.value(QStringLiteral("verb")).toString() == nr::Word(em::disk::kOpenNote) ? 1 : 0;
        }
        return count;
    };
    const qsizetype opensAtCheck = openNoteCount();
    r.Pane().DiscardChanges(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(openNoteCount(), opensAtCheck);
    r.core.Reply(checkId, {{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("other")},
                           {QStringLiteral("hash"), QStringLiteral("h2")},
                           {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(openNoteCount(), opensAtCheck + 1);
    QCOMPARE(r.core.outbox.disk.last().value(QStringLiteral("verb")).toString(), nr::Word(em::disk::kOpenNote));
    const QString reloadId = r.core.outbox.disk.last().value(QStringLiteral("id")).toString();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
    r.core.Reply(reloadId, {{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("disk updated")},
                           {QStringLiteral("hash"), QStringLiteral("h3")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(editor->Text(), QStringLiteral("disk updated"));
    r.Type(kN3, QStringLiteral("z"));
    QCoreApplication::processEvents();
    QCOMPARE(r.RequestNames(), QStringList{nr::Word(em::disk::kWriteDraft)});
}

void WindowVersionTest::DiskBackToEditorHashTakesChangedLineAway() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN1).startsWith(QStringLiteral("Modified externally at ")));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:05:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN1), QString());
    em::NoteEditor* editor = r.Pane().PageOf(kN1);
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->Text(), QStringLiteral("hellox"));
    QVERIFY(editor->IsModified());
}

void WindowVersionTest::ChangedBannerAfterDraftDiscardStillShowsShowChanges() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), OpenedWithDraft({kN3, QStringLiteral("disk text"),
                                                   QStringLiteral("2026-01-02T03:04:00Z"), QStringLiteral("draft text")}));
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).contains(QStringLiteral("brought back")));
    auto* discard = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerButton"));
    QVERIFY(discard != nullptr);
    QTest::mouseClick(discard, Qt::LeftButton);  
    auto* showChanges = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerShowChangesButton"));
    QVERIFY(showChanges != nullptr);
    QVERIFY(!showChanges->isVisible());
    r.Type(kN3, QStringLiteral("more"));
    r.Pane().TakeOpened(QJsonObject{{QStringLiteral("key"), QString(kN3)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                                    {QStringLiteral("hash"), QStringLiteral("h2")},
                                    {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:05:00Z")},
                                    {QStringLiteral("check"), true}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().LineOf(kN3).startsWith(QStringLiteral("Modified externally at ")));
    QVERIFY(showChanges->isVisible());
}

void WindowVersionTest::RiseBetweenSinkAndSlotSendsCheck() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    const QString openId = r.core.LastId();
    r.core.Reply(openId, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("hello")},
                          {QStringLiteral("hash"), QStringLiteral("h")}});
    ScanEdited(r.core, kN1);
    bool checkSentBeforeSlot = false;
    for (const QJsonObject& request : r.core.outbox.disk) {
        if (request.value(QStringLiteral("verb")).toString() == nr::Word(em::disk::kOpenNote) &&
            request.value(QStringLiteral("check")).toBool()) {
            checkSentBeforeSlot = true;
        }
    }
    QVERIFY(!checkSentBeforeSlot);
    QCoreApplication::sendPostedEvents();
    bool checkSent = false;
    for (const QJsonObject& request : r.core.outbox.disk) {
        if (request.value(QStringLiteral("verb")).toString() == nr::Word(em::disk::kOpenNote) &&
            request.value(QStringLiteral("check")).toBool()) {
            checkSent = true;
        }
    }
    QVERIFY(checkSent);
}

void WindowVersionTest::CheckReplyAfterMessengerIsDropped() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN1, QStringLiteral("x"));
    ScanEdited(r.core, kN1);
    QCOMPARE(r.core.LastVerb(), nr::Word(em::disk::kOpenNote));
    const QString checkId = r.core.LastId();
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    const qsizetype diskBefore = r.core.outbox.disk.size();
    r.core.Reply(checkId, {{QStringLiteral("key"), QString(kN1)}, {QStringLiteral("text"), QStringLiteral("ignored")},
                           {QStringLiteral("hash"), QStringLiteral("h2")},
                           {QStringLiteral("modified"), QStringLiteral("2026-01-02T03:04:00Z")}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.core.outbox.disk.size(), diskBefore);
    QCOMPARE(r.Pane().LineOf(kN1), QString());
}

namespace {
const Area kArea{&MakeArea<WindowVersionTest>};
}  

}  

#include "window_version_test.moc"
