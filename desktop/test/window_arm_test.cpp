
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMimeData>

#include <cstdint>

#include "src/ui/armed_search.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowArmTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ArmKeysTakeThePinOutOfTheField();
    void ArmNeedsTheKeeper();
    void ArmedFieldTakesNoPasteMenuOrDrop();
    void ArmedMiddleClickPastesNothing();
    void ArmedBackspaceDropsOneCharacter();
    void ArmedKeysStayThePinWhenFocusMoves();
    void ArmedClickElsewhereDisarms();
    void ArmedEnterWithNoPinOnlyDisarms();
    void ArmTimeoutDisarms();
    void LockDisarmsAndClearsThePin();
    void ArmingWritesDraftsAndKeepsTabs();
    void NoMatchesEndsAtTheNextKey();
    void AppPassphraseScreenTimesOut();
};

namespace {

void Started(NotesWindow& r, const char* mode) {
    r.core.dispatcher.OnKeeperLine(
        QByteArray(R"({"event":"started","first_run":false,"vault_exists":true,"mode":")") + mode + R"("})");
}

QLineEdit& Search(NotesWindow& r) { return *r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch")); }

QLabel& Empty(NotesWindow& r) { return *r.window.findChild<QLabel*>(QStringLiteral("coverEmpty")); }

void TypeLetter(QWidget& widget, const QString& letter) {
    QTest::sendKeyEvent(QTest::Press, &widget, Qt::Key_unknown, letter, Qt::NoModifier);
    QTest::sendKeyEvent(QTest::Release, &widget, Qt::Key_unknown, letter, Qt::NoModifier);
}

void ArmKeys(NotesWindow& r) { QTest::keyClick(&Search(r), Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier); }

QJsonObject LastKeeperArgs(NotesWindow& r) {
    if (r.core.outbox.keeper.isEmpty()) {
        return {};
    }
    const QJsonObject line = QJsonDocument::fromJson(r.core.outbox.keeper.last()).object();
    return line.value(QStringLiteral("args")).toObject();
}

bool SearchedFor(const NotesWindow& r, const QString& text) {
    return std::ranges::any_of(r.requests, [&text](const SentRequest& one) {
        return one.name == nr::Word(em::disk::kSearchNotes) &&
               one.args.value(QStringLiteral("query")).toString().contains(text);
    });
}

bool Activate(NotesWindow& r) {
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

}  

void WindowArmTest::ArmKeysTakeThePinOutOfTheField() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Start(Base());
    Started(r, "hard-lock");
    QTest::keyClicks(&Search(r), QStringLiteral("fo"));
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Armed);
    QTest::keyClicks(&Search(r), QStringLiteral("12"));
    TypeLetter(Search(r), QStringLiteral("é"));
    QTest::keyClicks(&Search(r), QStringLiteral("4"));
    QCOMPARE(Search(r).text(), QStringLiteral("fo"));
    r.window.FireSearchTimerForTest();
    QVERIFY(!SearchedFor(r, QStringLiteral("12")));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(r.order.mid(r.order.size() - 2),
             (QStringList{nr::Word(em::person_actions::kSubmitUnlockPin), nr::Word(em::keeper::kCheckPin)}));
    QCOMPARE(LastKeeperArgs(r).value(QStringLiteral("pin")).toString(), QStringLiteral("12é4"));
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QCOMPARE(r.core.store.lock.pinChecks, 1);
    QCOMPARE(Search(r).text(), QString());
    QVERIFY(Empty(r).isVisible());
    QCOMPARE(Empty(r).text(), QStringLiteral("No matches"));
    QVERIFY(!SearchedFor(r, QStringLiteral("12")));
}

void WindowArmTest::ArmNeedsTheKeeper() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Start(Base());
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QTest::keyClicks(&Search(r), QStringLiteral("ab"));
    QCOMPARE(Search(r).text(), QStringLiteral("ab"));
}

void WindowArmTest::ArmedFieldTakesNoPasteMenuOrDrop() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    QGuiApplication::clipboard()->setText(QStringLiteral("9999"));
    ArmKeys(r);
    QTest::keyClick(&Search(r), Qt::Key_V, Qt::ControlModifier);
    QTest::keyClick(&Search(r), Qt::Key_Insert, Qt::ShiftModifier);
    QContextMenuEvent menu(QContextMenuEvent::Keyboard, QPoint(1, 1), Search(r).mapToGlobal(QPoint(1, 1)));
    QApplication::sendEvent(&Search(r), &menu);
    QCOMPARE(QApplication::activePopupWidget(), nullptr);
    QMimeData dropped;
    dropped.setText(QStringLiteral("8888"));
    QDropEvent drop(QPointF(2, 2), Qt::CopyAction, &dropped, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&Search(r), &drop);
    QCOMPARE(Search(r).text(), QString());
    QTest::keyClicks(&Search(r), QStringLiteral("1"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(LastKeeperArgs(r).value(QStringLiteral("pin")).toString(), QStringLiteral("1"));
}

void WindowArmTest::ArmedMiddleClickPastesNothing() {
    if (!QGuiApplication::clipboard()->supportsSelection()) {
        QSKIP("this platform has no selection clipboard");
    }
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    QGuiApplication::clipboard()->setText(QStringLiteral("7777"), QClipboard::Selection);
    ArmKeys(r);
    QTest::mouseClick(&Search(r), Qt::MiddleButton);
    QCOMPARE(Search(r).text(), QString());
}

void WindowArmTest::ArmedBackspaceDropsOneCharacter() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    ArmKeys(r);
    QTest::keyClicks(&Search(r), QStringLiteral("12x"));
    TypeLetter(Search(r), QStringLiteral("é"));
    QTest::keyClick(&Search(r), Qt::Key_Backspace);
    QTest::keyClick(&Search(r), Qt::Key_Backspace);
    QTest::keyClicks(&Search(r), QStringLiteral("3"));
    const QString face = QString::fromUcs4(U"\U0001F600", 1);
    TypeLetter(Search(r), face);
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(LastKeeperArgs(r).value(QStringLiteral("pin")).toString(), QStringLiteral("123") + face);
}

void WindowArmTest::ArmedKeysStayThePinWhenFocusMoves() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Start(Base());
    Started(r, "hard-lock");
    QGuiApplication::clipboard()->setText(QStringLiteral("9999"));
    r.Click(kN3);
    const QString open = r.core.LastId();
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Armed);
    r.core.Opened(open, kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    em::NoteEditor* editor = r.Pane().PageOf(kN3);
    QVERIFY(editor != nullptr);
    QCOMPARE(QApplication::focusWidget(), &Search(r));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_V, Qt::ControlModifier);
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_E, Qt::AltModifier);
    QCOMPARE(QApplication::activePopupWidget(), nullptr);
    QWidget* inEditor = editor->focusProxy() != nullptr ? editor->focusProxy() : editor;
    QTest::keyClicks(inEditor, QStringLiteral("12"));
    QTest::keyClicks(&Search(r), QStringLiteral("34"));
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    QCOMPARE(Search(r).text(), QString());
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    QCOMPARE(LastKeeperArgs(r).value(QStringLiteral("pin")).toString(), QStringLiteral("1234"));
}

void WindowArmTest::ArmedClickElsewhereDisarms() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Start(Base());
    Started(r, "hard-lock");
    ArmKeys(r);
    QTest::keyClicks(&Search(r), QStringLiteral("55"));
    QTest::mouseClick(r.Tree().viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QVERIFY(!r.window.findChild<em::ArmedSearch*>()->Armed());
    ArmKeys(r);
    QTest::keyClicks(&Search(r), QStringLiteral("6"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(LastKeeperArgs(r).value(QStringLiteral("pin")).toString(), QStringLiteral("6"));
}

void WindowArmTest::ArmedEnterWithNoPinOnlyDisarms() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    ArmKeys(r);
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QCOMPARE(r.core.store.lock.pinChecks, 0);
    QVERIFY(!r.order.contains(nr::Word(em::person_actions::kSubmitUnlockPin)));
    QVERIFY(r.core.outbox.keeper.isEmpty());
    QTest::keyClicks(&Search(r), QStringLiteral("ab"));
    QCOMPARE(Search(r).text(), QStringLiteral("ab"));
}

void WindowArmTest::ArmTimeoutDisarms() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    ArmKeys(r);
    auto* armed = r.window.findChild<em::ArmedSearch*>();
    QVERIFY(armed != nullptr);
    QVERIFY(armed->Armed());
    auto* timer = armed->findChild<QTimer*>();
    QVERIFY(timer != nullptr && timer->isActive());
    QCOMPARE(std::chrono::milliseconds(timer->interval()), em::ArmedSearch::kDisarmAfter);
    timer->setInterval(1);
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.lock.screen == em::screens::Screen::Cover; }));
    QVERIFY(!armed->Armed());
    QTest::keyClicks(&Search(r), QStringLiteral("ab"));
    QCOMPARE(Search(r).text(), QStringLiteral("ab"));
}

void WindowArmTest::LockDisarmsAndClearsThePin() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    ArmKeys(r);
    QTest::keyClicks(&Search(r), QStringLiteral("55"));
    r.core.System(em::system_events::kIdleTimer);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QVERIFY(!r.window.findChild<em::ArmedSearch*>()->Armed());
    const QString idle = QJsonDocument::fromJson(r.core.outbox.keeper.last()).object().value(QStringLiteral("id")).toString();
    r.core.dispatcher.OnKeeperLine(QByteArray(R"({"id":")") + idle.toUtf8() + R"(","ok":true,"mode":"hard-lock"})");
    ArmKeys(r);
    QTest::keyClicks(&Search(r), QStringLiteral("6"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QCOMPARE(LastKeeperArgs(r).value(QStringLiteral("pin")).toString(), QStringLiteral("6"));
}

void WindowArmTest::ArmingWritesDraftsAndKeepsTabs() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.Pane().SetDraftDelayForTest(std::chrono::hours(1));
    r.core.Start(Base());
    Started(r, "hard-lock");
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    r.Type(kN3, QStringLiteral("x"));
    QVERIFY(!r.RequestNames().contains(nr::Word(em::disk::kWriteDraft)));
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Armed);
    QVERIFY(r.RequestNames().contains(nr::Word(em::disk::kWriteDraft)));
    QVERIFY(r.TabOf(kN3) != nullptr);
}

void WindowArmTest::NoMatchesEndsAtTheNextKey() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Start(Base());
    Started(r, "hard-lock");
    ArmKeys(r);
    QTest::keyClicks(&Search(r), QStringLiteral("1"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QVERIFY(Empty(r).isVisible());
    QVERIFY(!r.Tree().isVisible());
    r.core.dispatcher.OnKeeperLine(R"({"id":"k-1","ok":true,"match":false})");
    QCOMPARE(r.core.store.lock.pinChecks, 0);
    const std::uint64_t rev = r.core.Notes().treeRev;
    r.core.System(em::system_events::kNotesScanTimer);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("changed"), true}, {QStringLiteral("items"), Full()}});
    QVERIFY(r.core.Notes().treeRev != rev);
    QVERIFY(Empty(r).isVisible());
    QTest::keyClick(&Search(r), Qt::Key_Control);
    QKeyEvent held(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QString(), true);
    QApplication::sendEvent(&Search(r), &held);
    QVERIFY(Empty(r).isVisible());
    QTest::keyClick(&Search(r), Qt::Key_Backspace);
    QVERIFY(!Empty(r).isVisible());
    QVERIFY(r.Tree().isVisible());
}

void WindowArmTest::AppPassphraseScreenTimesOut() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnKeeperLine(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"})");
    dispatcher.OnAction(em::Source::System, em::system_events::kArmKeys);
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitUnlockPin);
    nr::SendSecret(dispatcher, em::keeper::kCheckPin, u"0000");
    dispatcher.OnKeeperLine(R"({"id":"k-1","ok":true,"match":true})");
    QCOMPARE(app.state().lock.screen, em::screens::Screen::PassphraseWindow);
    QElapsedTimer elapsed;
    elapsed.start();
    constexpr int kCapMs = 30000;
    constexpr qint64 kWaitMs = 4500;
    QVERIFY(QTest::qWaitFor([&app] { return app.state().lock.screen == em::screens::Screen::Cover; }, kCapMs));
    QVERIFY(elapsed.elapsed() >= kWaitMs);
    QCOMPARE(app.state().lock.mode, QStringLiteral("hard-lock"));
    QVERIFY(app.StopNotes());
}

namespace {
const Area kArea{&MakeArea<WindowArmTest>};
}  

}  

#include "window_arm_test.moc"
