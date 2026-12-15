
#include "test/calls_rig.h"

namespace calls_rig {

class CallsTest : public QObject {
    Q_OBJECT

   private slots:
    void ReducerTable_data();
    void ReducerTable();
    void CallStartedAfterItsPushKeepsTheRow();
    void CallStartedBeforeItsPushMakesTheRow();
    void CallStartedForAnEndedCallMakesNoRow();
    void PushForAnEndedCallIsDropped();
    void RepeatTerminalPushIsDropped();
    void ErrorCodesGiveWords_data();
    void ErrorCodesGiveWords();
    void ErrorAfterTheCallEndedGivesWordsOnly();
    void StartSendsTheModalities();
    void StartRefusedWhileTheChatHasACall();
    void StartRefusedForARetiredPeer();
    void RespondSendsTheWireShapes();
    void RespondOnACallNotLiveSendsNothing();
    void SecondHangUpIsSkipped();
    void LockFromTheMessengerEndsFirst_data();
    void LockFromTheMessengerEndsFirst();
    void HoldReleasesOnTheTimer();
    void OldSerialTimerDoesNothing();
    void BehindTheCoverNoEnd();
    void PanicIsNotHeld();
    void PanicDuringAHoldSendsOnlyPanic();
    void QuitWaitsForTheHeldLock();
    void SuspendWaitsForTheHeldLock();
    void ResetTorEndsTheCallFirst();
    void StartOutHoldsUntilCallStarted();
    void RingDuringTheHoldGetsNoEnd();
    void StrongerSecondLockReplacesTheHeldVerb();
    void WeakerSecondLockIsNotSent();
    void NotConnectedTheVerbGoesAtOnce();
    void SafeLockDuringTheHoldReleasesAndDrops();
    void KeeperGoneDropsThePart();
    void ReconnectSendsNothing();
    void HangUpAnsweredUnknownCallDropsTheRow();
    void DoubleAnswerKeepsTheAcceptedRow();
    void AnswerThenDeclineSendsNoReject();
    void EndLostAtAConnectionDropGoesAgain();
    void EndRefusedGoesAgain();
    void DoubleCallSendsOneStart();
    void ResetTorWhileAResetIsOutEndsNothing();
    void HeldResetTorUpgradedToALock();
};

void CallsTest::ReducerTable_data() {
    QTest::addColumn<QString>("direction");
    QTest::addColumn<QString>("prior");
    QTest::addColumn<QString>("status");
    QTest::addColumn<QString>("reason");
    QTest::addColumn<bool>("live");
    QTest::addColumn<QString>("words");
    const QString none;
    const QString ringing = QStringLiteral("ringing");
    const QString accepted = QStringLiteral("accepted");
    const QString offered = QStringLiteral("offered");
    QTest::newRow("in ringing") << In() << none << ringing << none << true
                                << QStringLiteral("ringing — incoming call from p-alice");
    QTest::newRow("in accepted") << In() << ringing << accepted << none << true
                                 << QStringLiteral("connected — call with p-alice");
    QTest::newRow("in rejected") << In() << ringing << QStringLiteral("rejected") << none << false
                                 << QStringLiteral("call from p-alice ended (declined)");
    QTest::newRow("in missed") << In() << ringing << QStringLiteral("ended") << none << false
                               << QStringLiteral("missed call from p-alice");
    QTest::newRow("in ended after accept") << In() << accepted << QStringLiteral("ended") << none << false
                                           << QStringLiteral("call from p-alice ended");
    QTest::newRow("in ended unseen") << In() << none << QStringLiteral("ended") << none << false
                                     << QStringLiteral("call from p-alice ended");
    QTest::newRow("in answered elsewhere") << In() << ringing << QStringLiteral("ended")
                                           << QStringLiteral("answered_elsewhere") << false
                                           << QStringLiteral("call from p-alice answered on another device");
    QTest::newRow("in failed") << In() << ringing << QStringLiteral("failed") << QStringLiteral("streamer_spawn")
                               << false << QStringLiteral("call from p-alice failed: streamer_spawn");
    QTest::newRow("out offered") << Out() << none << offered << none << true << none;
    QTest::newRow("out accepted") << Out() << offered << accepted << none << true
                                  << QStringLiteral("connected — p-alice answered");
    QTest::newRow("out rejected") << Out() << offered << QStringLiteral("rejected") << none << false
                                  << QStringLiteral("p-alice declined: declined");
    QTest::newRow("out rejected reason") << Out() << offered << QStringLiteral("rejected")
                                         << QStringLiteral("user_declined") << false
                                         << QStringLiteral("p-alice declined: user_declined");
    QTest::newRow("out ended") << Out() << accepted << QStringLiteral("ended") << none << false
                               << QStringLiteral("call with p-alice ended");
    QTest::newRow("out no answer") << Out() << offered << QStringLiteral("failed") << QStringLiteral("no_answer")
                                   << false << QStringLiteral("no answer from p-alice");
    QTest::newRow("out failed") << Out() << offered << QStringLiteral("failed") << QStringLiteral("build_failed")
                                << false << QStringLiteral("outgoing call to p-alice failed: build_failed");
}

void CallsTest::ReducerTable() {
    QFETCH(QString, direction);
    QFETCH(QString, prior);
    QFETCH(QString, status);
    QFETCH(QString, reason);
    QFETCH(bool, live);
    QFETCH(QString, words);
    Rig rig;
    rig.Messenger();
    CallOf call = AliceIn(prior);
    call.direction = direction;
    if (!prior.isEmpty()) {
        rig.Push(call);
    }
    const std::uint64_t count = rig.store.calls.statusCount;
    call.status = status;
    call.failReason = reason;
    rig.Push(call);
    QCOMPARE(rig.store.calls.live.contains(CallA()), live);
    QCOMPARE(rig.store.calls.terminal.contains(CallA()), !live);
    if (live) {
        QCOMPARE(rig.store.calls.live.value(CallA()).status, status);
    }
    if (words.isEmpty()) {
        QCOMPARE(rig.store.calls.statusCount, count);
    } else {
        QCOMPARE(rig.store.calls.statusCount, count + 1);
        QCOMPARE(rig.store.calls.statusWords, words);
    }
}

void CallsTest::CallStartedAfterItsPushKeepsTheRow() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    const QString id = rig.LastId(wire::kStartCall);
    QVERIFY(!id.isEmpty());
    CallOf call = AliceIn(QStringLiteral("offered"));
    call.direction = Out();
    rig.Push(call);
    call.status = QStringLiteral("accepted");
    rig.Push(call);
    call.status = QStringLiteral("offered");
    rig.Frame(wire::kCallStarted, id, {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("call"), CallJson(call)}});
    QCOMPARE(rig.store.calls.live.value(CallA()).status, QStringLiteral("accepted"));
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsTest::CallStartedBeforeItsPushMakesTheRow() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    CallOf call = AliceIn(QStringLiteral("offered"));
    call.direction = Out();
    rig.Frame(wire::kCallStarted, rig.LastId(wire::kStartCall),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("call"), CallJson(call)}});
    QCOMPARE(rig.store.calls.live.value(CallA()).status, QStringLiteral("offered"));
    QCOMPARE(rig.store.calls.live.value(CallA()).chatId, Alice());
}

void CallsTest::CallStartedForAnEndedCallMakesNoRow() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    CallOf call = AliceIn(QStringLiteral("failed"));
    call.direction = Out();
    rig.Push(call);
    call.status = QStringLiteral("offered");
    rig.Frame(wire::kCallStarted, rig.LastId(wire::kStartCall),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("call"), CallJson(call)}});
    QVERIFY(rig.store.calls.live.isEmpty());
}

void CallsTest::PushForAnEndedCallIsDropped() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ended")));
    rig.Push(AliceIn(QStringLiteral("ringing")));
    QVERIFY(rig.store.calls.live.isEmpty());
}

void CallsTest::RepeatTerminalPushIsDropped() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    rig.Push(AliceIn(QStringLiteral("ended")));
    const em::CallsPart before = rig.store.calls;
    rig.Push(AliceIn(QStringLiteral("ended")));
    QVERIFY(rig.store.calls == before);
}

void CallsTest::ErrorCodesGiveWords_data() {
    QTest::addColumn<QString>("action");
    QTest::addColumn<QString>("code");
    QTest::addColumn<QString>("words");
    QTest::addColumn<bool>("kept");
    const QString start = QStringLiteral("start");
    const QString answer = Word(person::kAnswer);
    const QString decline = Word(person::kDecline);
    const QString hangUp = Word(person::kHangUp);
    QTest::newRow("start bad_request") << start << QStringLiteral("bad_request") << Word(calls::kWordsNoStart) << true;
    QTest::newRow("start not_ready") << start << QStringLiteral("not_ready") << Word(calls::kWordsNotReady) << true;
    QTest::newRow("start backend_send") << start << QStringLiteral("backend_send") << Word(calls::kWordsNoStart)
                                        << true;
    QTest::newRow("accept not_ready") << answer << QStringLiteral("not_ready") << Word(calls::kWordsNotReady) << true;
    QTest::newRow("accept invalid_offer") << answer << QStringLiteral("invalid_offer") << Word(calls::kWordsNoAnswer)
                                          << true;
    QTest::newRow("accept unknown_call") << answer << QStringLiteral("unknown_call") << Word(calls::kWordsEnded)
                                         << false;
    QTest::newRow("accept illegal_state") << answer << QStringLiteral("illegal_state") << Word(calls::kWordsEnded)
                                          << true;
    QTest::newRow("reject illegal_state") << decline << QStringLiteral("illegal_state") << Word(calls::kWordsEnded)
                                          << true;
    QTest::newRow("end illegal_state") << hangUp << QStringLiteral("illegal_state") << Word(calls::kWordsEnded)
                                       << false;
    QTest::newRow("reject internal") << decline << QStringLiteral("internal") << Word(calls::kWordsNoDecline) << true;
    QTest::newRow("end backend_send") << hangUp << QStringLiteral("backend_send") << Word(calls::kWordsNoEnd) << true;
    QTest::newRow("end unknown_call") << hangUp << QStringLiteral("unknown_call") << Word(calls::kWordsEnded) << false;
}

void CallsTest::ErrorCodesGiveWords() {
    QFETCH(QString, action);
    QFETCH(QString, code);
    QFETCH(QString, words);
    QFETCH(bool, kept);
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    QString id;
    if (action == QStringLiteral("start")) {
        rig.Person(person::kCall, {{QStringLiteral("chat_id"), Bob()}});
        id = rig.LastId(wire::kStartCall);
    } else {
        const QByteArray name = action.toUtf8();
        rig.Person(std::string_view(name.constData(), static_cast<std::size_t>(name.size())),
                   {{QStringLiteral("call_id"), CallA()}});
        id = rig.LastId(wire::kRespondCall);
    }
    QVERIFY(!id.isEmpty());
    rig.Refuse(id, code);
    QCOMPARE(rig.store.calls.error.words, words);
    QCOMPARE(rig.store.calls.error.count, std::uint64_t{1});
    QCOMPARE(rig.store.calls.live.contains(CallA()), kept);
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsTest::ErrorAfterTheCallEndedGivesWordsOnly() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    rig.Push(AliceIn(QStringLiteral("ended")));
    rig.Refuse(rig.LastId(wire::kRespondCall), QStringLiteral("internal"));
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsNoAnswer));
    QVERIFY(rig.store.calls.live.isEmpty());
}

void CallsTest::StartSendsTheModalities() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Bob()}, {QStringLiteral("video"), true}});
    const QList<QJsonObject> out = rig.OutOf(wire::kStartCall);
    QCOMPARE(out.size(), 2);
    const QJsonObject audio = out.at(0).value(QStringLiteral("payload")).toObject();
    QCOMPARE(audio.value(QStringLiteral("chat_id")).toString(), Alice());
    QCOMPARE(audio.value(QStringLiteral("modalities")).toArray(), (QJsonArray{QStringLiteral("audio")}));
    const QJsonObject video = out.at(1).value(QStringLiteral("payload")).toObject();
    QCOMPARE(video.value(QStringLiteral("modalities")).toArray(),
             (QJsonArray{QStringLiteral("audio"), QStringLiteral("video")}));
}

void CallsTest::StartRefusedWhileTheChatHasACall() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(rig.OutOf(wire::kStartCall).isEmpty());
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsBusyChat));
    QCOMPARE(rig.store.calls.error.chatId, Alice());
}

void CallsTest::StartRefusedForARetiredPeer() {
    Rig rig;
    rig.Messenger();
    em::PeerEntry bob;
    bob.id = BobPeer();
    bob.chatId = Bob();
    bob.retiredAt = kRetiredAt;
    rig.store.contacts.rows.append(bob);
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Bob()}});
    QVERIFY(rig.OutOf(wire::kStartCall).isEmpty());
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsRetired));
}

void CallsTest::RespondSendsTheWireShapes() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    CallOf bob = AliceIn(QStringLiteral("ringing"));
    bob.callId = CallB();
    bob.chatId = Bob();
    rig.Push(bob);
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    rig.Person(person::kDecline, {{QStringLiteral("call_id"), CallB()}});
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    const QList<QJsonObject> out = rig.OutOf(wire::kRespondCall);
    QCOMPARE(out.size(), 3);
    const QStringList actions{Word(calls::kActionAccept), Word(calls::kActionReject), Word(calls::kActionEnd)};
    const QStringList ids{CallA(), CallB(), CallA()};
    for (qsizetype i = 0; i < out.size(); ++i) {
        const QJsonObject payload = out.at(i).value(QStringLiteral("payload")).toObject();
        QCOMPARE(payload.value(QStringLiteral("call_id")).toString(), ids.at(i));
        QCOMPARE(payload.value(QStringLiteral("action")).toString(), actions.at(i));
        QVERIFY(!payload.contains(QStringLiteral("reason")));
    }
}

void CallsTest::RespondOnACallNotLiveSendsNothing() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    QVERIFY(rig.OutOf(wire::kRespondCall).isEmpty());
}

void CallsTest::SecondHangUpIsSkipped() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    rig.System(system_events::kLidClosed);
    QCOMPARE(rig.Ends(), QStringList{CallA()});
}

void CallsTest::LockFromTheMessengerEndsFirst_data() {
    QTest::addColumn<bool>("isPerson");
    QTest::addColumn<QString>("event");
    QTest::addColumn<QString>("verb");
    QTest::addColumn<int>("locksOut");
    const QString idle = Word(keeper::kIdle);
    for (std::string_view event : {system_events::kIdleTimer, system_events::kScreensaver, system_events::kScreenLock,
                                   system_events::kLidClosed, system_events::kSessionEnding, system_events::kSuspend,
                                   system_events::kCloseWindow}) {
        QTest::newRow(Word(event).toUtf8().constData()) << false << Word(event) << idle << 1;
    }
    QTest::newRow("file_quit") << true << Word(person::kFileQuit) << Word(keeper::kLock) << 1;
    QTest::newRow("reset_tor") << true << Word(person::kResetTor) << Word(keeper::kResetTor) << 0;
}

void CallsTest::LockFromTheMessengerEndsFirst() {
    QFETCH(bool, isPerson);
    QFETCH(QString, event);
    QFETCH(QString, verb);
    QFETCH(int, locksOut);
    Rig rig;
    rig.InCall();
    const QByteArray name = event.toUtf8();
    const std::string_view view(name.constData(), static_cast<std::size_t>(name.size()));
    if (isPerson) {
        rig.Person(view);
    } else {
        rig.System(view);
    }
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QVERIFY(rig.Verbs().isEmpty());
    QCOMPARE(rig.store.calls.held.verb, verb);
    QCOMPARE(rig.store.lock.locksOut, locksOut);
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{verb});
    QVERIFY(rig.store.calls.held.verb.isEmpty());
    QCOMPARE(rig.store.lock.locksOut, locksOut);
    rig.KeeperOk(rig.LastKeeperId());
    QCOMPARE(rig.store.lock.locksOut, 0);
}

void CallsTest::HoldReleasesOnTheTimer() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    QVERIFY(rig.Verbs().isEmpty());
    rig.HoldTimer(rig.store.calls.held.serial);
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
}

void CallsTest::OldSerialTimerDoesNothing() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    const std::uint64_t first = rig.store.calls.held.serial;
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs().size(), 1);
    rig.HoldTimer(first);
    QCOMPARE(rig.Verbs().size(), 1);
    rig.KeeperOk(rig.LastKeeperId());
    rig.store.lock.screen = em::screens::Screen::Messenger;
    CallOf call = AliceIn(QStringLiteral("accepted"));
    call.callId = CallB();
    rig.Push(call);
    rig.System(system_events::kIdleTimer);
    QVERIFY(rig.store.calls.held.serial != first);
    rig.HoldTimer(first);
    QCOMPARE(rig.Verbs().size(), 1);
    QVERIFY(!rig.store.calls.held.verb.isEmpty());
}

void CallsTest::BehindTheCoverNoEnd() {
    Rig rig;
    rig.InCall();
    rig.store.lock.screen = em::screens::Screen::Cover;
    rig.System(system_events::kIdleTimer);
    QVERIFY(rig.Ends().isEmpty());
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
    QVERIFY(rig.store.calls.held.verb.isEmpty());
}

void CallsTest::PanicIsNotHeld() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kTripleEscape);
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kPanic)});
    QVERIFY(rig.store.calls.held.verb.isEmpty());
    QVERIFY(rig.store.calls.held.waits.isEmpty());
    QCOMPARE(rig.store.lock.locksOut, 1);
}

void CallsTest::PanicDuringAHoldSendsOnlyPanic() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    const std::uint64_t serial = rig.store.calls.held.serial;
    rig.System(system_events::kTripleEscape);
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kPanic)});
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.Responded(rig.OutOf(wire::kRespondCall).last().value(QStringLiteral("id")).toString());
    rig.HoldTimer(serial);
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kPanic)});
    rig.KeeperOk(rig.LastKeeperId());
    QCOMPARE(rig.store.lock.locksOut, 0);

    Rig reset;
    reset.InCall();
    reset.Person(person::kResetTor);
    QCOMPARE(reset.store.lock.locksOut, 0);
    reset.System(system_events::kTripleEscape);
    QCOMPARE(reset.Verbs(), QStringList{Word(keeper::kPanic)});
    QCOMPARE(reset.store.lock.locksOut, 1);
}

void CallsTest::QuitWaitsForTheHeldLock() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kFileQuit);
    QVERIFY(rig.store.lock.quitting);
    QVERIFY(rig.Verbs().isEmpty());
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.HoldTimer(rig.store.calls.held.serial);
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kLock)});
    QCOMPARE(rig.store.lock.locksOut, 1);
}

void CallsTest::SuspendWaitsForTheHeldLock() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kSuspend);
    QVERIFY(rig.Verbs().isEmpty());
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.Responded(rig.LastId(wire::kRespondCall));
    rig.KeeperOk(rig.LastKeeperId());
    QCOMPARE(rig.store.lock.locksOut, 0);
}

void CallsTest::ResetTorEndsTheCallFirst() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kResetTor);
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QVERIFY(rig.Verbs().isEmpty());
    QVERIFY(rig.store.status.resetId.isEmpty());
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kResetTor)});
    QCOMPARE(rig.store.status.resetId, rig.LastKeeperId());
}

void CallsTest::StartOutHoldsUntilCallStarted() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    const QString start = rig.LastId(wire::kStartCall);
    rig.System(system_events::kIdleTimer);
    QVERIFY(rig.Ends().isEmpty());
    QVERIFY(rig.Verbs().isEmpty());
    CallOf call = AliceIn(QStringLiteral("offered"));
    call.direction = Out();
    rig.Push(call);
    rig.Frame(wire::kCallStarted, start, {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("call"), CallJson(call)}});
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QVERIFY(rig.Verbs().isEmpty());
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
}

void CallsTest::RingDuringTheHoldGetsNoEnd() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    CallOf ring = AliceIn(QStringLiteral("ringing"));
    ring.callId = CallB();
    ring.chatId = Bob();
    rig.Push(ring);
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
}

void CallsTest::StrongerSecondLockReplacesTheHeldVerb() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    rig.Person(person::kFileQuit);
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    QCOMPARE(rig.store.calls.held.verb, Word(keeper::kLock));
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kLock)});
    QCOMPARE(rig.store.lock.locksOut, 1);
}

void CallsTest::WeakerSecondLockIsNotSent() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kFileQuit);
    rig.System(system_events::kIdleTimer);
    QCOMPARE(rig.store.calls.held.verb, Word(keeper::kLock));
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kLock)});
    QCOMPARE(rig.store.lock.locksOut, 1);
}

void CallsTest::NotConnectedTheVerbGoesAtOnce() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kHaomaConnectionLost);
    rig.System(system_events::kIdleTimer);
    QVERIFY(rig.Ends().isEmpty());
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
    QCOMPARE(rig.store.lock.locksOut, 1);
}

void CallsTest::SafeLockDuringTheHoldReleasesAndDrops() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kIdle)});
    QVERIFY(rig.store.calls.live.isEmpty());
    QVERIFY(rig.store.calls.held.verb.isEmpty());
    QCOMPARE(rig.store.lock.locksOut, 1);
}

void CallsTest::KeeperGoneDropsThePart() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kIdleTimer);
    QVERIFY(!rig.store.calls.held.verb.isEmpty());
    rig.System(system_events::kKeeperGone);
    QVERIFY(rig.store.calls.live.isEmpty());
    QVERIFY(rig.store.calls.held.verb.isEmpty());
    QVERIFY(rig.Verbs().isEmpty());
    QCOMPARE(rig.store.lock.locksOut, 0);
}

void CallsTest::HeldResetTorUpgradedToALock() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kResetTor);
    QCOMPARE(rig.store.lock.locksOut, 0);
    rig.Person(person::kFileQuit);
    QCOMPARE(rig.store.calls.held.verb, Word(keeper::kLock));
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.Responded(rig.LastId(wire::kRespondCall));
    QCOMPARE(rig.Verbs(), QStringList{Word(keeper::kLock)});
    QCOMPARE(rig.store.lock.locksOut, 1);
    rig.KeeperOk(rig.LastKeeperId());
    QCOMPARE(rig.store.lock.locksOut, 0);
}

void CallsTest::ReconnectSendsNothing() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Bob()}});
    rig.outbox.haoma.clear();
    rig.System(system_events::kHaomaConnectionLost);
    rig.System(system_events::kHaomaConnectionMade);
    QVERIFY(rig.OutOf(wire::kRespondCall).isEmpty());
    QVERIFY(rig.OutOf(wire::kStartCall).isEmpty());
    QVERIFY(rig.store.calls.live.contains(CallA()));
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsTest::HangUpAnsweredUnknownCallDropsTheRow() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kHaomaConnectionLost);
    rig.System(system_events::kHaomaConnectionMade);
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    rig.Refuse(rig.LastId(wire::kRespondCall), QStringLiteral("unknown_call"));
    QVERIFY(rig.store.calls.live.isEmpty());
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsEnded));
}

void CallsTest::DoubleAnswerKeepsTheAcceptedRow() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    QCOMPARE(rig.OutOf(wire::kRespondCall).size(), 1);
    rig.Push(AliceIn(QStringLiteral("accepted")));
    rig.Responded(rig.LastId(wire::kRespondCall));
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    QCOMPARE(rig.OutOf(wire::kRespondCall).size(), 1);
    QCOMPARE(rig.store.calls.live.value(CallA()).status, QStringLiteral("accepted"));
}

void CallsTest::AnswerThenDeclineSendsNoReject() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    rig.Person(person::kAnswer, {{QStringLiteral("call_id"), CallA()}});
    rig.Person(person::kDecline, {{QStringLiteral("call_id"), CallA()}});
    rig.Push(AliceIn(QStringLiteral("accepted")));
    rig.Responded(rig.LastId(wire::kRespondCall));
    rig.Person(person::kDecline, {{QStringLiteral("call_id"), CallA()}});
    QCOMPARE(rig.OutOf(wire::kRespondCall).size(), 1);
    CallOf out = AliceIn(QStringLiteral("offered"));
    out.callId = CallB();
    out.chatId = Bob();
    out.direction = Out();
    rig.Push(out);
    rig.Person(person::kDecline, {{QStringLiteral("call_id"), CallB()}});
    QCOMPARE(rig.OutOf(wire::kRespondCall).size(), 1);
}

void CallsTest::EndLostAtAConnectionDropGoesAgain() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    rig.System(system_events::kHaomaConnectionLost);
    rig.System(system_events::kHaomaConnectionMade);
    QCOMPARE(rig.Ends(), QStringList{CallA()});
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    QCOMPARE(rig.Ends(), (QStringList{CallA(), CallA()}));
}

void CallsTest::EndRefusedGoesAgain() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    rig.Refuse(rig.LastId(wire::kRespondCall), QStringLiteral("backend_send"));
    rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
    QCOMPARE(rig.Ends(), (QStringList{CallA(), CallA()}));
}

void CallsTest::DoubleCallSendsOneStart() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    QCOMPARE(rig.OutOf(wire::kStartCall).size(), 1);
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsBusyChat));
}

void CallsTest::ResetTorWhileAResetIsOutEndsNothing() {
    Rig rig;
    rig.InCall();
    rig.store.status.resetId = QStringLiteral("k-9");
    rig.Person(person::kResetTor);
    QVERIFY(rig.Ends().isEmpty());
    QVERIFY(rig.Verbs().isEmpty());
    QVERIFY(rig.store.calls.held.verb.isEmpty());
}

}  

QTEST_GUILESS_MAIN(calls_rig::CallsTest)
#include "calls_test.moc"
