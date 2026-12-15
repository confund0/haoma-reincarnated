
#include <QLoggingCategory>

#include "test/window_rig.h"

namespace window_rig {

class WindowLockTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ArmKeysWaitForTheLockReply();
    void ArmKeysAfterTheMessengerIsGone();
    void IdleTimerRunsWithTheMessengerOnly();
    void IdleTimerRunsTheIdleAction();
    void QuitSendsTheLockAgainAfterARefusal();
    void QuitSendsTheLockAgainAfterAFailedStop();
    void IdleTimerPausesWhileACallIsAccepted();
    void CallHoldTimerSendsTheHeldVerb();
    void CallWatchTimerRunsWhileACallIsAccepted();
    void KeepAwakeEndsWhenTheSamplesAge();
    void KeepAwakeEndsAtALock();
};

namespace {

QLineEdit& Search(NotesWindow& r) { return *r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch")); }

void ArmKeys(NotesWindow& r) { QTest::keyClick(&Search(r), Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier); }

bool Activate(NotesWindow& r) {
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

QString LastKeeperId(NotesWindow& r) {
    return QJsonDocument::fromJson(r.core.outbox.keeper.last()).object().value(QStringLiteral("id")).toString();
}

void Unlock(App& app) {
    em::Dispatcher& dispatcher = app.dispatcher();
    const auto keeper = [&dispatcher](const char* line) { dispatcher.OnKeeperLine(QByteArray(line)); };
    keeper(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"})");
    dispatcher.OnAction(em::Source::System, em::system_events::kArmKeys);
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitUnlockPin);
    nr::SendSecret(dispatcher, em::keeper::kCheckPin, u"0000");
    keeper(R"({"id":"k-1","ok":true,"match":true})");
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitPassphrase);
    nr::SendSecret(dispatcher, em::keeper::kUnlock, u"p");
    keeper(R"({"event":"mode_changed","mode":"unlocked","reason":"person"})");
}

constexpr int kSavedTimeout = 300;
constexpr int kIdleWaitMs = 10000;

void ReadSettings(App& app, int idleSeconds) {
    app.dispatcher().OnKeeperLine(
        QByteArray(R"({"id":"k-3","ok":true,"pin_set":true,"fields":{"idle_timeout_seconds":)") +
        QByteArray::number(idleSeconds) + "}}");
}

}  

void WindowLockTest::ArmKeysWaitForTheLockReply() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Messenger();
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Messenger);
    r.core.System(em::system_events::kTripleEscape);
    const QString panic = LastKeeperId(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QCOMPARE(r.core.store.lock.locksOut, 1);
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    r.core.dispatcher.OnKeeperLine(R"({"event":"mode_changed","mode":"safe-lock","reason":"panic"})");
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    r.core.dispatcher.OnKeeperLine(
        QByteArray(R"({"id":")") + panic.toUtf8() + R"(","ok":true,"mode":"safe-lock"})");
    QCOMPARE(r.core.store.lock.locksOut, 0);
    ArmKeys(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Armed);
}

void WindowLockTest::ArmKeysAfterTheMessengerIsGone() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Messenger();
    auto* box = r.window.findChild<QPlainTextEdit*>();
    QVERIFY(box != nullptr);
    box->setFocus();
    QCOMPARE(QApplication::focusWidget(), box);
    r.core.System(em::system_events::kTripleEscape);
    r.core.dispatcher.OnKeeperLine(
        QByteArray(R"({"id":")") + LastKeeperId(r).toUtf8() + R"(","ok":true,"mode":"safe-lock"})");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(r.window.isActiveWindow());
    ArmKeys(r);
    QVERIFY2(r.core.store.lock.screen == em::screens::Screen::Armed,
             qPrintable(QStringLiteral("focus: %1").arg(QApplication::focusWidget() == nullptr
                                                            ? QStringLiteral("none")
                                                            : QApplication::focusWidget()->objectName())));
}

void WindowLockTest::IdleTimerRunsWithTheMessengerOnly() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    QVERIFY(!app.idleTimer().Running());
    Unlock(app);
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Messenger);
    QVERIFY(app.idleTimer().Running());
    QCOMPARE(app.idleTimer().Timeout(), em::IdleTimer::kDefaultTimeout);
    QCOMPARE(app.dispatcher().PendingName(QStringLiteral("k-3")), QStringLiteral("read_settings"));
    ReadSettings(app, kSavedTimeout);
    QCOMPARE(app.idleTimer().Timeout(), std::chrono::milliseconds(std::chrono::seconds(kSavedTimeout)));
    QVERIFY(app.idleTimer().Running());
    app.dispatcher().OnAction(em::Source::System, em::system_events::kLidClosed);
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Cover);
    QVERIFY(!app.idleTimer().Running());
    QVERIFY(app.StopNotes());
}

void WindowLockTest::IdleTimerRunsTheIdleAction() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    Unlock(app);
    ReadSettings(app, 1);
    QVERIFY(QTest::qWaitFor([&app] { return app.state().lock.screen == em::screens::Screen::Cover; }, kIdleWaitMs));
    QCOMPARE(app.state().lock.locksOut, 1);
    QCOMPARE(app.dispatcher().PendingName(QStringLiteral("k-4")), QStringLiteral("idle"));
    QVERIFY(!app.idleTimer().Running());
    QVERIFY(app.StopNotes());
}

void WindowLockTest::QuitSendsTheLockAgainAfterARefusal() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    em::Dispatcher& dispatcher = app.dispatcher();
    const auto keeper = [&dispatcher](const QByteArray& line) { dispatcher.OnKeeperLine(line); };
    keeper(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"soft-lock"})");
    int done = 0;
    app.SetQuitHooks({.started = {}, .done = [&done] { ++done; }});
    app.window().Quit();
    QCOMPARE(dispatcher.PendingName(QStringLiteral("k-1")), QStringLiteral("lock"));
    keeper(R"({"event":"mode_changed","mode":"safe-lock","reason":"pin_validity"})");
    keeper(QByteArray(R"({"id":"k-1","ok":false,"code":")") + QByteArray(em::keeper::kCodeDeadlinePassed) + "\"}");
    app.ShowAsked({});
    QCOMPARE(dispatcher.PendingName(QStringLiteral("k-2")), QStringLiteral("lock"));
    QCOMPARE(app.state().lock.locksOut, 1);
    QCOMPARE(done, 0);
    keeper(R"({"event":"mode_changed","mode":"hard-lock","reason":"person"})");
    keeper(R"({"id":"k-2","ok":true,"mode":"hard-lock"})");
    app.ShowAsked({});
    QCOMPARE(done, 1);
    QVERIFY(!app.window().isVisible());
    app.SetQuitHooks({});
    QVERIFY(app.StopNotes());
}

void WindowLockTest::QuitSendsTheLockAgainAfterAFailedStop() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    em::Dispatcher& dispatcher = app.dispatcher();
    const auto keeper = [&dispatcher](const char* line) { dispatcher.OnKeeperLine(QByteArray(line)); };
    keeper(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"soft-lock"})");
    int done = 0;
    app.SetQuitHooks({.started = {}, .done = [&done] { ++done; }});
    app.window().Quit();
    keeper(R"({"event":"mode_changed","mode":"hard-lock","reason":"daemon_failed"})");
    keeper(R"({"id":"k-1","ok":true,"mode":"hard-lock"})");
    app.ShowAsked({});
    QCOMPARE(dispatcher.PendingName(QStringLiteral("k-2")), QStringLiteral("lock"));
    QCOMPARE(done, 0);
    keeper(R"({"id":"k-2","ok":true,"mode":"hard-lock"})");
    app.ShowAsked({});
    QCOMPARE(done, 1);
    app.SetQuitHooks({});
    QVERIFY(app.StopNotes());
}

namespace {

QByteArray CallPush(const char* status) {
    return QByteArray(R"({"type":"call.state-changed","payload":{"call":{"call_id":"call-a","chat_id":"c-alice",)"
                      R"("peer_id":"p-alice","direction":"in","status":")") +
           status + R"(","modalities":["audio"],"started_at":1}}})";
}

}  

void WindowLockTest::IdleTimerPausesWhileACallIsAccepted() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    Unlock(app);
    QVERIFY(app.idleTimer().Running());
    app.dispatcher().OnHaomaFrame(CallPush("ringing"));
    QVERIFY(app.idleTimer().Running());
    app.dispatcher().OnHaomaFrame(CallPush("accepted"));
    QVERIFY(!app.idleTimer().Running());
    app.dispatcher().OnHaomaFrame(CallPush("ended"));
    QVERIFY(app.idleTimer().Running());
    QVERIFY(app.StopNotes());
}

void WindowLockTest::CallHoldTimerSendsTheHeldVerb() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    Unlock(app);
    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionMade);
    dispatcher.OnHaomaFrame(CallPush("accepted"));
    dispatcher.OnAction(em::Source::System, em::system_events::kLidClosed);
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Cover);
    QCOMPARE(app.state().lock.locksOut, 1);
    QVERIFY(!app.state().calls.held.verb.isEmpty());
    QVERIFY(dispatcher.PendingName(QStringLiteral("k-4")).isEmpty());
    app.ShowAsked({});
    QVERIFY(QTest::qWaitFor([&dispatcher] { return dispatcher.PendingName(QStringLiteral("k-4")) == QStringLiteral("idle"); },
                            kIdleWaitMs));
    QVERIFY(app.state().calls.held.verb.isEmpty());
    QCOMPARE(app.state().lock.locksOut, 1);
    QVERIFY(app.StopNotes());
}

void WindowLockTest::CallWatchTimerRunsWhileACallIsAccepted() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    Unlock(app);
    QVERIFY(!app.callWatchTimer().isActive());
    app.dispatcher().OnHaomaFrame(CallPush("ringing"));
    QVERIFY(!app.callWatchTimer().isActive());
    app.dispatcher().OnHaomaFrame(CallPush("accepted"));
    QVERIFY(app.callWatchTimer().isActive());
    app.dispatcher().OnHaomaFrame(CallPush("ended"));
    QVERIFY(!app.callWatchTimer().isActive());
    app.dispatcher().OnHaomaFrame(CallPush("accepted").replace("call-a", "call-b"));
    QVERIFY(app.callWatchTimer().isActive());
    app.dispatcher().OnKeeperLine(R"({"event":"mode_changed","mode":"safe-lock","reason":"person"})");
    QVERIFY(app.state().calls.live.isEmpty());
    QVERIFY(!app.callWatchTimer().isActive());
    QVERIFY(app.StopNotes());
}

namespace {

QByteArray MicSample() {
    return QByteArray(R"({"type":"call.stream-event","payload":{"call_id":"call-a","side":"mic",)"
                      R"("type":"stats","frames_in":0,"frames_out":100}})");
}

struct KeepAwakeLog {
    KeepAwakeLog() : previous(Begin()) {}
    KeepAwakeLog(const KeepAwakeLog&) = delete;
    KeepAwakeLog& operator=(const KeepAwakeLog&) = delete;
    KeepAwakeLog(KeepAwakeLog&&) = delete;
    KeepAwakeLog& operator=(KeepAwakeLog&&) = delete;
    ~KeepAwakeLog() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Begin() {
        ClearWindowLines();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.system.info=true"));
        return KeepAndForwardWindowLines();
    }

    [[nodiscard]] static int Count(const char* line) {
        return static_cast<int>(WindowLinesNow().count(QLatin1StringView(line)));
    }

    QtMessageHandler previous = nullptr;
};

constexpr int kStaleWaitMs = 12000;
constexpr int kTickWaitMs = 4000;

void InAwakeCall(App& app) {
    Unlock(app);
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Messenger);
    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionMade);
    dispatcher.OnHaomaFrame(CallPush("accepted"));
    QCOMPARE(KeepAwakeLog::Count("screen kept awake"), 0);
    QVERIFY(QTest::qWaitFor(
        [&dispatcher] {
            dispatcher.OnHaomaFrame(MicSample());
            return KeepAwakeLog::Count("screen kept awake") == 1;
        },
        kTickWaitMs));
}

}  

void WindowLockTest::KeepAwakeEndsWhenTheSamplesAge() {
    const KeepAwakeLog log;
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    InAwakeCall(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(QTest::qWaitFor([] { return KeepAwakeLog::Count("screen may sleep") == 1; }, kStaleWaitMs));
    QCOMPARE(KeepAwakeLog::Count("screen kept awake"), 1);
    QVERIFY(app.StopNotes());
}

void WindowLockTest::KeepAwakeEndsAtALock() {
    const KeepAwakeLog log;
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    InAwakeCall(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    app.dispatcher().OnAction(em::Source::System, em::system_events::kLidClosed);
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Cover);
    QCOMPARE(KeepAwakeLog::Count("screen may sleep"), 1);
    QVERIFY(app.StopNotes());
}

namespace {
const Area kArea{&MakeArea<WindowLockTest>};
}  

}  

#include "window_lock_test.moc"
