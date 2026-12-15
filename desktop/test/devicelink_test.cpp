
#include "test/devicelink_rig.h"

namespace devicelink_rig {

void DeviceLinkTest::EachCheckRefusesAndKeepsCollecting() {
    Rig r;
    r.Connect();
    r.Pins(QStringLiteral("12"), QStringLiteral("5678"));
    r.Invite();
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kPinFourDigits));
    QCOMPARE(r.Run().phase, LinkPhase::Collecting);
    r.CancelLink();

    r.Pins(QStringLiteral("1234"), QStringLiteral("1234"));
    r.Invite();
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kPinMustDiffer));
    r.CancelLink();

    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Words(QStringLiteral("acid bolt"));
    r.Join();
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kWordsNeeded));
    r.CancelLink();

    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Words(QStringLiteral("acid bolt cleat dent fable gown xylophonezz"));
    r.Join();
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kJoinWordsWrong));
    QCOMPARE(r.Run().phase, LinkPhase::Collecting);
    QCOMPARE(r.Sent(wire::kDeviceLinkAccept), 0);
}

void DeviceLinkTest::NoDaemonRefusesTheButton() {
    Rig r;
    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Invite();
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kNoDaemon));
    QCOMPARE(r.Sent(wire::kDeviceLinkOffer), 0);
}

void DeviceLinkTest::OfferFailedPushEndsTheRun() {
    Rig r;
    StartInvite(r);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.Push(wire::kDeviceLinkFailed, Failed(Handle(), QStringLiteral("bundle_missing")));
    QVERIFY(r.Run().failed);
    QVERIFY(LogContains(r.Run(), QStringLiteral("never sent")));
}

void DeviceLinkTest::InvitePathLinksAndBothPinsCheckOut() {
    Rig r;
    StartInvite(r);
    QCOMPARE(r.Sent(wire::kDeviceLinkOffer), 1);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    QCOMPARE(r.Run().handleId, Handle());
    r.Push(wire::kDeviceLinkProbe, Probe(Handle(), false));
    QVERIFY(r.Run().log.last().text.contains(QStringLiteral("attempt 1")));
    QVERIFY(!r.Run().wordsReleased);
    r.Push(wire::kDeviceLinkProbe, Probe(Handle(), true));
    QVERIFY(r.Run().wordsReleased);
    r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    QCOMPARE(r.Run().peerId, Bob());
    QCOMPARE(r.Sent(wire::kSetDestroyPIN), 1);
    RunGuardToVerified(r, Bob());
    QCOMPARE(r.Run().phase, LinkPhase::Done);
    QVERIFY(!r.Run().failed);
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kCeremonyDone));
    QCOMPARE(r.Run().log.last().outcome, LinkOutcome::Done);
}

void DeviceLinkTest::JoinPathLinksAndBothPinsCheckOut() {
    Rig r;
    StartJoin(r);
    QCOMPARE(r.Sent(wire::kDeviceLinkAccept), 1);
    QVERIFY(r.Run().dialStartedMs != 0);
    r.Reply(wire::kDeviceLinkAccept, wire::kDeviceLinkAccepted, Accepted(Bob(), QStringLiteral("fp-both"), true));
    QCOMPARE(r.Run().peerId, Bob());
    QCOMPARE(r.Run().dialStartedMs, static_cast<qint64>(0));
    QVERIFY(LogContains(r.Run(), QStringLiteral("local leftovers")));
    QCOMPARE(r.Sent(wire::kSetDestroyPIN), 1);
    RunGuardToVerified(r, Bob());
    QCOMPARE(r.Run().phase, LinkPhase::Done);
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kCeremonyDone));
}

void DeviceLinkTest::CompletionAsPushAndAgainClaimsOnce() {
    Rig r;
    StartInvite(r);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    QCOMPARE(r.Sent(wire::kSetDestroyPIN), 1);
    QVERIFY(r.Run().guardStepsStarted);
    r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    QCOMPARE(r.Sent(wire::kSetDestroyPIN), 1);
}

void DeviceLinkTest::JoinRefusedRetriesLaterOrFails() {
    {
        Rig r;
        StartJoin(r);
        r.Refuse(wire::kDeviceLinkAccept, QStringLiteral("join_words_invalid"));
        QCOMPARE(r.Run().phase, LinkPhase::Collecting);
        QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kJoinWordsWrong));
        QVERIFY(!r.Run().log.last().torSlow);
    }
    {
        Rig r;
        StartJoin(r);
        r.Refuse(wire::kDeviceLinkAccept, QStringLiteral("onion_accept_failed"));
        QCOMPARE(r.Run().phase, LinkPhase::Collecting);
        QVERIFY(r.Run().log.last().torSlow);
    }
    {
        Rig r;
        StartJoin(r);
        r.Refuse(wire::kDeviceLinkAccept, QStringLiteral("device_not_empty"));
        QCOMPARE(r.Run().phase, LinkPhase::Done);
        QVERIFY(r.Run().failed);
        QVERIFY(LogContains(r.Run(), QStringLiteral("cannot join another device")));
    }
}

void DeviceLinkTest::JoinNoAnswerByTimeoutAndByLostConnection() {
    {
        Rig r;
        StartJoin(r);
        const qint64 sent = r.Run().ask.sentMs;
        r.TickAt(sent + dl::kJoinTimeoutMs - 1);
        QCOMPARE(r.Run().phase, LinkPhase::Working);
        r.TickAt(sent + dl::kJoinTimeoutMs);
        QCOMPARE(r.Run().phase, LinkPhase::Done);
        QVERIFY(r.Run().failed);
        QVERIFY(LogContains(r.Run(), QStringLiteral("The link may have gone through.")));
    }
    {
        Rig r;
        StartJoin(r);
        r.System(em::system_events::kHaomaConnectionLost);
        QCOMPARE(r.Run().phase, LinkPhase::Done);
        QVERIFY(r.Run().failed);
    }
}

void DeviceLinkTest::EveryVerifyEnding() {
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, Bob(), true));
        r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, Verified(false, false, QStringLiteral("not_my_device")));
        QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kVerifyNotMyDevice));
        QVERIFY(r.Run().failed);
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, Bob(), true));
        r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, Verified(false, false));
        QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kLinkedVerifyLater));
        QVERIFY(!r.Run().failed);
        QCOMPARE(r.Run().phase, LinkPhase::Done);
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, Bob(), true));
        r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, Verified(true, false));
        QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kVerifyRefused));
        QVERIFY(r.Run().failed);
    }
}

void DeviceLinkTest::PinRefusedThenRetryPin() {
    Rig r;
    StartInvite(r);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(false));
    QVERIFY(r.Run().failed);
    QVERIFY(r.Run().retryable);
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kGuardNotTaken));
    r.RetryPin();
    QCOMPARE(r.Run().phase, LinkPhase::Working);
    QVERIFY(!r.Run().retryable);
    QCOMPARE(r.Sent(wire::kSetDestroyPIN), 2);
}

void DeviceLinkTest::SaltWaitRunsOutWantsOneSync() {
    Rig r;
    StartInvite(r);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    const qsizetype readsBefore = r.Sent(wire::kGetDestroyPIN);
    r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
    const qint64 saltSince = r.Run().saltSinceMs;
    QCOMPARE(r.Sent(wire::kGetDestroyPIN), readsBefore + 1);
    QVERIFY(r.Run().ask.sentMs >= saltSince);
    r.TickAt(r.Run().ask.sentMs + dl::kRequestTimeoutMs);
    QCOMPARE(r.Run().phase, LinkPhase::Done);
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kGuardNoDetails));
    QCOMPARE(r.Sent(wire::kDeviceSync), 1);

    Rig r2;
    StartInvite(r2);
    r2.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r2.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    r2.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
    r2.store.linkedDevices.sync.id = QStringLiteral("h-already-out");
    r2.TickAt(r2.Run().ask.sentMs + dl::kRequestTimeoutMs);
    QCOMPARE(r2.Run().phase, LinkPhase::Done);
    QCOMPARE(r2.Sent(wire::kDeviceSync), 0);
}

void DeviceLinkTest::CloseReadOkThenFailedOkThenTwiceFailed() {
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        RunGuardToVerified(r, Bob());
        const qsizetype readsBefore = r.Sent(wire::kDeviceLinksList);
        r.CloseLink();
        QCOMPARE(r.Sent(wire::kDeviceLinksList), readsBefore + 1);
        r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed(Bob(), kLinkedAt));
        QVERIFY(!r.store.linkedDevices.run.has_value());
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        RunGuardToVerified(r, Bob());
        const qsizetype readsBefore = r.Sent(wire::kDeviceLinksList);
        r.CloseLink();
        r.Refuse(wire::kDeviceLinksList, QStringLiteral("no_answer"));
        QVERIFY(r.store.linkedDevices.run.has_value());
        QCOMPARE(r.Run().closing, true);
        r.TickAt(r.Run().nextReadMs);
        QCOMPARE(r.Sent(wire::kDeviceLinksList), readsBefore + 2);
        r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed(Bob(), kLinkedAt));
        QVERIFY(!r.store.linkedDevices.run.has_value());
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        RunGuardToVerified(r, Bob());
        r.CloseLink();
        r.Refuse(wire::kDeviceLinksList, QStringLiteral("no_answer"));
        r.TickAt(r.Run().nextReadMs);
        r.Refuse(wire::kDeviceLinksList, QStringLiteral("no_answer"));
        QVERIFY(r.store.linkedDevices.run.has_value());
        QCOMPARE(r.Run().closing, false);
        QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kLinkedDevicesNotRead));
        r.CloseLink();
        QCOMPARE(r.Run().closing, true);
    }
}

void DeviceLinkTest::CancelWithAndWithoutAHandle() {
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.CancelLink();
        QVERIFY(!r.store.linkedDevices.run.has_value());
        QVERIFY(r.store.linkedDevices.cancelWant.isEmpty());
        QCOMPARE(r.Sent(wire::kDeviceLinkCancel), 1);
        QCOMPARE(r.outbox.Of(wire::kDeviceLinkCancel)
                     .first()
                     .value(QStringLiteral("payload"))
                     .toObject()
                     .value(QStringLiteral("handle_id"))
                     .toString(),
                 Handle());
    }
    {
        Rig r;
        StartInvite(r);
        r.CancelLink();
        QVERIFY(!r.store.linkedDevices.run.has_value());
        QVERIFY(r.store.linkedDevices.cancelWant.isEmpty());
        QCOMPARE(r.Sent(wire::kDeviceLinkCancel), 0);
    }
}

void DeviceLinkTest::OldAnswerIsDroppedAlsoAfterANewRun() {
    Rig r;
    StartInvite(r);
    const QString oldId = r.outbox.LastId(wire::kDeviceLinkOffer);
    r.Refuse(wire::kDeviceLinkOffer, QStringLiteral("bundle_missing"));
    QVERIFY(r.Run().failed);
    const em::Store before = r.store;
    r.ReplyId(oldId, wire::kDeviceLinkStarted, Started(Handle()));
    QVERIFY(r.store == before);

    Rig s;
    StartInvite(s);
    s.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    s.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    s.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
    const QString lateRead = s.outbox.LastId(wire::kGetDestroyPIN);
    QCOMPARE(s.Run().ask.id, lateRead);
    const qint64 timedOut = s.Run().ask.sentMs + dl::kRequestTimeoutMs;
    std::optional<em::LinkRun>& wait = s.store.linkedDevices.run;
    QVERIFY(wait.has_value());
    if (wait) {
        wait->saltSinceMs = timedOut - kSecondMs;
    }
    s.TickAt(timedOut);
    QCOMPARE(s.Run().phase, LinkPhase::Working);
    s.TickAt(s.Run().nextReadMs);
    QVERIFY(s.Run().ask.id != lateRead);
    QVERIFY(s.dispatcher.IsPending(lateRead));
    const em::LinkRun beforeLate = s.Run();
    s.ReplyId(lateRead, wire::kDestroyPINListed, GuardListed(true, Bob(), true));
    QVERIFY(s.Run() == beforeLate);
    QCOMPARE(s.Sent(wire::kVerifyDestroyPIN), 0);
}

void DeviceLinkTest::ReconcileFourCases() {
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
        r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
        r.System(em::system_events::kHaomaConnectionLost);
        r.Connect();
        QVERIFY(r.Run().reconcile);
        r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed(Bob(), kLinkedAt));
        const qsizetype checksBefore = r.Sent(wire::kVerifyDestroyPIN);
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, Bob(), false));
        QCOMPARE(r.Run().ask.step, LinkStep::Check);
        QCOMPARE(r.Sent(wire::kVerifyDestroyPIN), checksBefore + 1);
        QVERIFY(LogContains(r.Run(), QString::fromUtf8(dl::kLinkedWhileAway)));
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
        r.System(em::system_events::kHaomaConnectionLost);
        r.Connect();
        r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed(Bob(), kLinkedAt));
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(false));
        QCOMPARE(r.Run().peerId, Bob());
        QVERIFY(r.Run().guardStepsStarted);
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle(),  1));
        r.System(em::system_events::kHaomaConnectionLost);
        r.Connect();
        r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed());
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(false));
        QVERIFY(r.Run().failed);
        QVERIFY(LogContains(r.Run(), QString::fromUtf8(dl::kNothingLinked)));
    }
    {
        Rig r;
        StartInvite(r);
        r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle(), kHourLater));
        r.System(em::system_events::kHaomaConnectionLost);
        r.Connect();
        r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed());
        r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(false));
        QVERIFY(!r.Run().failed);
        QCOMPARE(r.Run().phase, LinkPhase::Working);
        QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kReconnected));
    }
}

void DeviceLinkTest::SoftLockDropsTypedSecrets() {
    Rig r;
    StartJoin(r);
    r.Mode(keeper::kModeSoftLock);
    QCOMPARE(r.Run().phase, LinkPhase::Working);
    QVERIFY(r.Run().myPin.isEmpty());
    QVERIFY(r.Run().otherPin.isEmpty());
    QVERIFY(r.Run().wordsInput.isEmpty());
    QVERIFY(r.Run().words.isEmpty());

    Rig r2;
    r2.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r2.Words(SevenWords());
    r2.Mode(keeper::kModeSoftLock);
    QVERIFY(!r2.store.linkedDevices.run.has_value());
    QVERIFY(r2.store.linkedDevices.draft == em::LinkDraft{});
    Rig r3;
    r3.Pins(QStringLiteral("12"), QStringLiteral("5678"));
    r3.Connect();
    r3.Invite();
    QCOMPARE(r3.Run().phase, LinkPhase::Collecting);
    r3.Mode(keeper::kModeSoftLock);
    QVERIFY(!r3.store.linkedDevices.run.has_value());
}

void DeviceLinkTest::LockThatStopsHaomaDropsEverything() {
    Rig r;
    StartJoin(r);
    r.store.linkedDevices.devices = QList<em::LinkedDevice>{{.peerId = Bob(), .linkedAt = 1}};
    r.store.linkedDevices.guard = em::DestroyGuard{.set = true, .saltHeld = {}, .waiting = {}};
    r.Mode(keeper::kModeHardLock);
    QVERIFY(!r.store.linkedDevices.run.has_value());
    QVERIFY(!r.store.linkedDevices.devices.has_value());
    QVERIFY(!r.store.linkedDevices.guard.has_value());
}

void DeviceLinkTest::LockDuringTheSaltWaitEndsUnchecked() {
    Rig r;
    StartInvite(r);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.Push(wire::kDeviceLinkCompleted, Completed(Handle(), Bob()));
    r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
    r.Mode(keeper::kModeSoftLock);
    QVERIFY(r.Run().otherPin.isEmpty());
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, Bob(), true));
    QCOMPARE(r.Sent(wire::kVerifyDestroyPIN), 0);
    QCOMPARE(r.Run().phase, LinkPhase::Done);
    QVERIFY(!r.Run().failed);
    QVERIFY(LogContains(r.Run(), QString::fromUtf8(dl::kPinsNotCollected)));
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kLinkedVerifyLater));
}

void DeviceLinkTest::NoPinNoWordAndNoKeyInTheLog() {
    const LogCapture capture;
    Rig r;
    r.Connect();
    const QString mine = QStringLiteral("2468");
    const QString other = QStringLiteral("1357");
    for (qsizetype i = 1; i <= mine.size(); ++i) {
        r.Pins(mine.left(i), QString());
    }
    for (qsizetype i = 1; i <= other.size(); ++i) {
        r.Pins(mine, other.left(i));
    }
    QString typed;
    for (const QChar c : SevenWords()) {
        typed.append(c);
        r.Words(typed);
    }
    r.Join();
    r.Reply(wire::kDeviceLinkAccept, wire::kDeviceLinkAccepted, Accepted(Bob(), QStringLiteral("fp-both")));
    RunGuardToVerified(r, Bob());
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kCeremonyDone));
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(Word(em::person_actions::kLinkPins)), qPrintable(line));
        QVERIFY2(!line.contains(Word(em::person_actions::kLinkWords)), qPrintable(line));
        QVERIFY2(!line.contains(mine) && !line.contains(other), qPrintable(line));
        QVERIFY2(!line.contains(Bob()) && !line.contains(QStringLiteral("fp-both")), qPrintable(line));
        for (const QString& word : SevenWords().split(QLatin1Char(' '))) {
            const QRegularExpression whole(QStringLiteral("\\b%1\\b").arg(word),
                                           QRegularExpression::CaseInsensitiveOption);
            QVERIFY2(!whole.match(line).hasMatch(), qPrintable(line));
        }
    }
}

void DeviceLinkTest::CancelledOfferIsWithdrawnAndItsPushesDropped() {
    Rig r;
    StartInvite(r);
    const QString lateId = r.outbox.LastId(wire::kDeviceLinkOffer);
    r.CancelLink();
    QVERIFY(r.store.linkedDevices.orphanOfferIds.contains(lateId));
    QCOMPARE(r.Sent(wire::kDeviceLinkCancel), 0);
    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Invite();
    const QString old = QStringLiteral("h-old-offer");
    r.ReplyId(lateId, wire::kDeviceLinkStarted, Started(old));
    QCOMPARE(r.Sent(wire::kDeviceLinkCancel), 1);
    QCOMPARE(r.outbox.Of(wire::kDeviceLinkCancel)
                 .last()
                 .value(QStringLiteral("payload"))
                 .toObject()
                 .value(QStringLiteral("handle_id"))
                 .toString(),
             old);
    QVERIFY(r.store.linkedDevices.orphanOfferIds.isEmpty());
    QVERIFY(r.Run().handleId.isEmpty());
    r.Push(wire::kDeviceLinkProbe, Probe(old, true));
    QVERIFY(!r.Run().wordsReleased);
    r.Push(wire::kDeviceLinkFailed, Failed(old, QStringLiteral("expired")));
    QCOMPARE(r.Run().phase, LinkPhase::Working);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.Push(wire::kDeviceLinkProbe, Probe(Handle(), true));
    QVERIFY(r.Run().wordsReleased);
}

void DeviceLinkTest::RefusedReconnectReadStillReconciles() {
    Rig r;
    StartInvite(r);
    r.Reply(wire::kDeviceLinkOffer, wire::kDeviceLinkStarted, Started(Handle()));
    r.System(em::system_events::kHaomaConnectionLost);
    r.Connect();
    QVERIFY(r.Run().reconcile);
    r.Refuse(wire::kDeviceLinksList, QStringLiteral("store_read_failed"));
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(false));
    QVERIFY(!r.Run().reconcile);
    QCOMPARE(r.Run().phase, LinkPhase::Working);
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kReconnected));
}

void DeviceLinkTest::ExplainFailureBranches() {
    QCOMPARE(dl::ExplainFailure(QString()).headline, QString::fromUtf8(dl::kFailureFallback));
    QVERIFY(dl::ExplainFailure(QString()).guidance.isEmpty());
    QVERIFY(dl::ExplainFailure(QStringLiteral("no_answer")).guidance.first().contains(dl::kWipePath));
    QVERIFY(dl::ExplainFailure(QStringLiteral("device_has_contact")).headline.contains(QStringLiteral("cannot join")));
    QVERIFY(dl::ExplainFailure(QStringLiteral("peer_check_failed")).headline.contains(QStringLiteral("clean slate")));
    QVERIFY(dl::ExplainFailure(QStringLiteral("bundle_missing")).headline.contains(QStringLiteral("never sent")));
    QCOMPARE(dl::ExplainFailure(QStringLiteral("offer-expired")).headline, QString::fromUtf8(dl::kOfferRanOut));
    QVERIFY(dl::ExplainFailure(QStringLiteral("cancelled")).headline.contains(QStringLiteral("withdrawn")));
    QVERIFY(dl::ExplainFailure(QStringLiteral("already_linked")).headline.contains(QStringLiteral("only have one")));
    QVERIFY(dl::ExplainFailure(QStringLiteral("bad_word")).headline.contains(QStringLiteral("did not open")));
    QVERIFY(dl::ExplainFailure(QStringLiteral("dial_unreachable")).headline.contains(QStringLiteral("could not reach")));
    const dl::FailureText unknown = dl::ExplainFailure(QStringLiteral("Mystery-Code"));
    QCOMPARE(unknown.headline, QString::fromUtf8(dl::kFailureFallback));
    QCOMPARE(unknown.guidance, QStringList{QStringLiteral("mystery_code")});
}

void DeviceLinkTest::LogRowsSpinner() {
    em::LinkRun run;
    run.busy = true;
    run.log = {{.text = QStringLiteral("a"), .outcome = LinkOutcome::Done},
               {.text = QStringLiteral("b"), .aside = true},
               {.text = QStringLiteral("c"), .outcome = LinkOutcome::None}};
    const QList<dl::LogRow> rows = dl::LogRows(run);
    QCOMPARE(rows.size(), 3);
    QCOMPARE(rows[0].mark, QString::fromUtf8(dl::kMarkDone));
    QVERIFY(!rows[0].spinner);
    QVERIFY(rows[1].aside);
    QVERIFY(!rows[1].spinner);
    QVERIFY(rows[2].spinner);
    run.busy = false;
    QVERIFY(!dl::LogRows(run)[2].spinner);
}

void DeviceLinkTest::PinNoteWord() {
    QCOMPARE(dl::PinNote(QStringLiteral("1234"), QStringLiteral("1234")), QString::fromUtf8(dl::kPinMustDiffer));
    QVERIFY(dl::PinNote(QStringLiteral("1234"), QStringLiteral("5678")).isEmpty());
    QVERIFY(dl::PinNote(QStringLiteral("12"), QStringLiteral("12")).isEmpty());
}

void DeviceLinkTest::JoinWaitLineWord() {
    QCOMPARE(dl::JoinWaitLine(kNowMs, kNowMs + 1), QStringLiteral("Waiting for Tor: 120 seconds left."));
    QCOMPARE(dl::JoinWaitLine(kNowMs, kNowMs + 119000), QStringLiteral("Waiting for Tor: 1 second left."));
    QCOMPARE(dl::JoinWaitLine(kNowMs, kNowMs + 120000), QString::fromUtf8(dl::kJoinWaitLinkNoAnswer));
}

}  

QTEST_GUILESS_MAIN(devicelink_rig::DeviceLinkTest)
#include "devicelink_test.moc"
