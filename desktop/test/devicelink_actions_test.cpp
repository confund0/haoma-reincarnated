
#include "test/devicelink_rig.h"

namespace devicelink_rig {
namespace {

namespace person = em::person_actions;
using em::LinkedActionKind;

QString OtherPin() { return QStringLiteral("4321"); }

const em::LinkedAction& Action(const Rig& r) { return r.store.linkedDevices.action; }

void Linked(Rig& r, bool guardSet = true, bool saltHeld = true) {
    r.Connect();
    r.Act(person::kOpenLinkedDevices);
    r.Reply(wire::kDeviceLinksList, wire::kDeviceLinksListed, DevicesListed(Bob(), kLinkedAt));
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(guardSet, Bob(), saltHeld));
    r.outbox.haoma.clear();
}

QJsonObject GuardWaiting(const QString& peerId, qint64 deadline) {
    QJsonObject guard = GuardListed(true);
    guard.insert(QStringLiteral("waiting"), QJsonObject{{QStringLiteral("peer_id"), peerId},
                                                        {QStringLiteral("deadline"), deadline},
                                                        {QStringLiteral("started_at"), kLinkedAt}});
    return guard;
}

QJsonObject Unlinked(bool unlinked, bool sent = false, bool receipted = false, const QString& reason = {}) {
    QJsonObject body{{QStringLiteral("unlinked"), unlinked}};
    if (sent) {
        body.insert(QStringLiteral("sent"), true);
    }
    if (receipted) {
        body.insert(QStringLiteral("receipted"), true);
    }
    if (!reason.isEmpty()) {
        body.insert(QStringLiteral("reason"), reason);
    }
    return body;
}

void Verify(Rig& r, const QString& pin = OtherPin()) {
    r.Act(person::kVerifyDestroyPin, {{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("pin"), pin}});
}

void UnlinkBob(Rig& r) { r.Act(person::kUnlink, {{QStringLiteral("peer_id"), Bob()}}); }

void DestroyBob(Rig& r, const QString& pin = OtherPin()) {
    r.Act(person::kDestroy, {{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("pin"), pin}});
}

void Ended(const Rig& r, LinkedActionKind kind, const char* words) {
    QCOMPARE(Action(r).kind, LinkedActionKind::None);
    QCOMPARE(Action(r).noteKind, kind);
    QCOMPARE(Action(r).note, QString::fromUtf8(words));
    QCOMPARE(Action(r).peerId, Bob());
    QVERIFY(Action(r).pin.isEmpty());
    QVERIFY(!Action(r).want);
}

}  

void DeviceLinkTest::WaitingWinsAboveARun() {
    Rig r;
    Linked(r);
    QCOMPARE(dl::ViewOf(r.store.linkedDevices), dl::View::Linked);
    r.Act(person::kSetDestroyPin);
    QCOMPARE(dl::ViewOf(r.store.linkedDevices), dl::View::Run);
    r.Act(person::kOpenLinkedDevices);
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardWaiting(Bob(), kHourLater));
    QCOMPARE(dl::ViewOf(r.store.linkedDevices), dl::View::Waiting);
    QVERIFY(r.store.linkedDevices.guard.has_value());
    const em::DestroyGuard guard = r.store.linkedDevices.guard.value_or(em::DestroyGuard{});
    QVERIFY(guard.waiting.has_value());
    const em::DestroyWaiting waiting = guard.waiting.value_or(em::DestroyWaiting{});
    QCOMPARE(waiting.peerId, Bob());
    QCOMPARE(waiting.deadline, kHourLater);
    QCOMPARE(waiting.startedAt, kLinkedAt);
    r.Act(person::kOpenLinkedDevices);
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, Bob(), true));
    QCOMPARE(dl::ViewOf(r.store.linkedDevices), dl::View::Run);
}

void DeviceLinkTest::VerifyEveryEnding() {
    struct Case {
        QJsonObject body;
        const char* words;
    };
    const QList<Case> cases{
        {.body = Verified(true, true), .words = dl::kVerifyAccepted},
        {.body = Verified(true, false), .words = dl::kVerifyRefused},
        {.body = Verified(false, false), .words = dl::kVerifyNoAnswer},
        {.body = Verified(false, false, QStringLiteral("answer_did_not_check_out")), .words = dl::kVerifyAnswerBad},
        {.body = Verified(false, false, QStringLiteral("no_salt_for_sibling")), .words = dl::kVerifyNoDetails},
        {.body = Verified(false, false, QStringLiteral("not_my_device")), .words = dl::kVerifyNotMyDevice},
        {.body = Verified(false, false, QStringLiteral("bad_pin_shape")), .words = dl::kPinFourDigits},
        {.body = Verified(true, true, QStringLiteral("something_new")), .words = dl::kVerifyNotSent},
    };
    for (const Case& c : cases) {
        Rig r;
        Linked(r);
        Verify(r, QStringLiteral(" 4321 "));
        QCOMPARE(r.Sent(wire::kVerifyDestroyPIN), 1);
        const QJsonObject sent = r.outbox.Of(wire::kVerifyDestroyPIN).first().value(QStringLiteral("payload")).toObject();
        QCOMPARE(sent.value(QStringLiteral("peer_id")).toString(), Bob());
        QCOMPARE(sent.value(QStringLiteral("pin")).toString(), OtherPin());
        QCOMPARE(Action(r).kind, LinkedActionKind::Verify);
        QVERIFY2(Action(r).pin.isEmpty(), "the PIN stays after its request went");
        QVERIFY(dl::TimerWanted(r.store));
        r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, c.body);
        Ended(r, LinkedActionKind::Verify, c.words);
        QCOMPARE(r.outbox.haoma.size(), 1);
        QVERIFY(!r.store.linkedDevices.run.has_value());
    }
    for (const auto& [code, words] : {std::pair{"no_answer", dl::kVerifyDaemonNoAnswer},
                                      std::pair{"internal", dl::kVerifyNotSent}}) {
        Rig r;
        Linked(r);
        Verify(r);
        r.Refuse(wire::kVerifyDestroyPIN, QString::fromUtf8(code));
        Ended(r, LinkedActionKind::Verify, words);
    }
}

void DeviceLinkTest::UnlinkAndDestroyEveryEnding() {
    Rig r;
    Linked(r);
    UnlinkBob(r);
    const QJsonObject unlink = r.outbox.Of(wire::kUnlinkDevice).first().value(QStringLiteral("payload")).toObject();
    QCOMPARE(unlink.value(QStringLiteral("peer_id")).toString(), Bob());
    QVERIFY2(!unlink.contains(QStringLiteral("pin")), "an unlink carries no PIN");
    const QString unlinkId = r.outbox.LastId(wire::kUnlinkDevice);
    r.outbox.haoma.clear();
    r.ReplyId(unlinkId, wire::kDeviceUnlinked, Unlinked(true));
    Ended(r, LinkedActionKind::Unlink, dl::kUnlinkDone);
    QCOMPARE(r.Sent(wire::kDeviceLinksList), 1);
    QCOMPARE(r.Sent(wire::kGetDestroyPIN), 1);

    QCOMPARE(dl::NoteAfterTheCard(r.store.linkedDevices), QString::fromUtf8(dl::kUnlinkDone));

    struct Case {
        QJsonObject body;
        const char* words;
        bool cardGone;
    };
    const QList<Case> cases{
        {.body = Unlinked(true, true, true), .words = dl::kDestroyAnswered, .cardGone = true},
        {.body = Unlinked(true, true), .words = dl::kDestroySentNoAnswer, .cardGone = true},
        {.body = Unlinked(true), .words = dl::kDestroyNotReached, .cardGone = true},
        {.body = Unlinked(false, false, false, QStringLiteral("wrong_destroy_pin")),
         .words = dl::kDestroyWrongPin,
         .cardGone = false},
        {.body = Unlinked(false, false, false, QStringLiteral("no_salt_for_sibling")),
         .words = dl::kDestroyNoDetails,
         .cardGone = false},
        {.body = Unlinked(false, false, false, QStringLiteral("not_my_device")),
         .words = dl::kUnlinkNotMyDevice,
         .cardGone = false},
        {.body = Unlinked(false, false, false, QStringLiteral("bad_pin_shape")),
         .words = dl::kPinFourDigits,
         .cardGone = false},
        {.body = Unlinked(false), .words = dl::kUnlinkNotDone, .cardGone = false},
    };
    for (const Case& c : cases) {
        Rig d;
        Linked(d);
        DestroyBob(d);
        const QJsonObject sent = d.outbox.Of(wire::kUnlinkDevice).first().value(QStringLiteral("payload")).toObject();
        QCOMPARE(sent.value(QStringLiteral("pin")).toString(), OtherPin());
        const QString id = d.outbox.LastId(wire::kUnlinkDevice);
        d.outbox.haoma.clear();
        d.ReplyId(id, wire::kDeviceUnlinked, c.body);
        Ended(d, LinkedActionKind::Destroy, c.words);
        QCOMPARE(Action(d).cardGone, c.cardGone);
        QCOMPARE(dl::NoteAfterTheCard(d.store.linkedDevices).isEmpty(), !c.cardGone);
        QCOMPARE(d.Sent(wire::kDeviceLinksList), 1);
        QCOMPARE(d.Sent(wire::kGetDestroyPIN), 1);
    }
    for (const bool destroy : {false, true}) {
        Rig e;
        Linked(e);
        destroy ? DestroyBob(e) : UnlinkBob(e);
        e.Refuse(wire::kUnlinkDevice, QStringLiteral("no_answer"));
        Ended(e, destroy ? LinkedActionKind::Destroy : LinkedActionKind::Unlink,
              destroy ? dl::kDestroyDaemonNoAnswer : dl::kUnlinkDaemonNoAnswer);
        Rig f;
        Linked(f);
        destroy ? DestroyBob(f) : UnlinkBob(f);
        f.Refuse(wire::kUnlinkDevice, QStringLiteral("internal"));
        Ended(f, destroy ? LinkedActionKind::Destroy : LinkedActionKind::Unlink, dl::kUnlinkNotDone);
    }
}

void DeviceLinkTest::PinShapeAndADestroyNeverWithoutItsPin() {
    for (const QString& pin : {QStringLiteral("12"), QStringLiteral("abcd"), QStringLiteral("12345"), QString()}) {
        Rig r;
        Linked(r);
        Verify(r, pin);
        Ended(r, LinkedActionKind::Verify, dl::kPinFourDigits);
        DestroyBob(r, pin);
        Ended(r, LinkedActionKind::Destroy, dl::kPinFourDigits);
        QVERIFY(r.outbox.haoma.isEmpty());
    }
    Rig r;
    Linked(r);
    em::LinkedAction& action = r.store.linkedDevices.action;
    action.kind = LinkedActionKind::Destroy;
    action.peerId = Bob();
    action.want = true;
    QVERIFY(!dl::UnlinkRequest(r.store).has_value());
    action.pin = OtherPin();
    QVERIFY(dl::UnlinkRequest(r.store).has_value());
}

void DeviceLinkTest::OneActionAtATime() {
    Rig r;
    Linked(r);
    Verify(r);
    UnlinkBob(r);
    DestroyBob(r);
    Verify(r);
    QCOMPARE(r.outbox.haoma.size(), 1);
    QCOMPARE(Action(r).kind, LinkedActionKind::Verify);
    r.Act(person::kSetDestroyPin);
    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Act(person::kLinkInvite);
    QVERIFY2(!r.store.linkedDevices.run.has_value(), "a run started while an action was out");
    r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, Verified(true, true));
    UnlinkBob(r);
    QCOMPARE(r.Sent(wire::kUnlinkDevice), 1);

    Rig run;
    Linked(run);
    run.Act(person::kSetDestroyPin);
    QVERIFY(run.store.linkedDevices.run.has_value());
    Verify(run);
    UnlinkBob(run);
    QVERIFY(run.outbox.haoma.isEmpty());
    QCOMPARE(Action(run).kind, LinkedActionKind::None);

    Rig other;
    Linked(other);
    other.Act(person::kUnlink, {{QStringLiteral("peer_id"), QStringLiteral("peer-not-mine")}});
    QVERIFY(other.outbox.haoma.isEmpty());
    QVERIFY(Action(other).note.isEmpty());
}

void DeviceLinkTest::NoDaemonRefusesAnAction() {
    Rig r;
    Linked(r);
    r.System(em::system_events::kHaomaConnectionLost);
    r.outbox.haoma.clear();
    UnlinkBob(r);
    Ended(r, LinkedActionKind::Unlink, dl::kNoDaemon);
    QVERIFY(r.outbox.haoma.isEmpty());
}

void DeviceLinkTest::StopWaitingOnlyWhileWaiting() {
    Rig r;
    Linked(r);
    r.Act(person::kStopWaiting);
    QVERIFY(r.outbox.haoma.isEmpty());
    r.Act(person::kOpenLinkedDevices);
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardWaiting(Bob(), kHourLater));
    r.outbox.haoma.clear();
    r.Act(person::kStopWaiting);
    QCOMPARE(r.Sent(wire::kStopDestroyWaiting), 1);
    QVERIFY(r.outbox.Of(wire::kStopDestroyWaiting).first().value(QStringLiteral("payload")).toObject().isEmpty());
    QCOMPARE(Action(r).kind, LinkedActionKind::StopWaiting);
    const QString id = r.outbox.LastId(wire::kStopDestroyWaiting);
    r.outbox.haoma.clear();
    r.ReplyId(id, wire::kDestroyWaitingStopped, {});
    Ended(r, LinkedActionKind::StopWaiting, dl::kStopWaitingDone);
    QCOMPARE(r.Sent(wire::kDeviceLinksList), 1);
    QCOMPARE(r.Sent(wire::kGetDestroyPIN), 1);

    Rig refused;
    Linked(refused);
    refused.Act(person::kOpenLinkedDevices);
    refused.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardWaiting(Bob(), kHourLater));
    refused.Act(person::kStopWaiting);
    refused.Refuse(wire::kStopDestroyWaiting, QStringLiteral("internal"));
    Ended(refused, LinkedActionKind::StopWaiting, dl::kStopWaitingFailed);
    QVERIFY(dl::NoteAfterTheCard(refused.store.linkedDevices).isEmpty());

    Rig beside;
    beside.Connect();
    beside.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    beside.Invite();
    QVERIFY(beside.store.linkedDevices.run.has_value());
    beside.Act(person::kOpenLinkedDevices);
    beside.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardWaiting(Bob(), kHourLater));
    QCOMPARE(dl::ViewOf(beside.store.linkedDevices), dl::View::Waiting);
    beside.Act(person::kStopWaiting);
    QCOMPARE(beside.Sent(wire::kStopDestroyWaiting), 1);
    beside.Reply(wire::kStopDestroyWaiting, wire::kDestroyWaitingStopped, {});
    QCOMPARE(Action(beside).note, QString::fromUtf8(dl::kStopWaitingDone));
    QVERIFY(beside.store.linkedDevices.run.has_value());
}

void DeviceLinkTest::EachActionTimesOut() {
    struct Case {
        LinkedActionKind kind;
        qint64 timeoutMs;
        const char* words;
    };
    const QList<Case> cases{
        {.kind = LinkedActionKind::Verify, .timeoutMs = dl::kVerifyTimeoutMs, .words = dl::kVerifyDaemonNoAnswer},
        {.kind = LinkedActionKind::Unlink, .timeoutMs = dl::kDestroyTimeoutMs, .words = dl::kUnlinkDaemonNoAnswer},
        {.kind = LinkedActionKind::Destroy, .timeoutMs = dl::kDestroyTimeoutMs, .words = dl::kDestroyDaemonNoAnswer},
        {.kind = LinkedActionKind::StopWaiting, .timeoutMs = dl::kRequestTimeoutMs, .words = dl::kStopWaitingFailed},
    };
    for (const Case& c : cases) {
        Rig r;
        Linked(r);
        switch (c.kind) {
            case LinkedActionKind::Verify:
                Verify(r);
                break;
            case LinkedActionKind::Unlink:
                UnlinkBob(r);
                break;
            case LinkedActionKind::Destroy:
                DestroyBob(r);
                break;
            case LinkedActionKind::StopWaiting:
                r.Act(person::kOpenLinkedDevices);
                r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardWaiting(Bob(), kHourLater));
                r.Act(person::kStopWaiting);
                break;
            case LinkedActionKind::None:
                break;
        }
        const qint64 sentAt = Action(r).ask.sentAt;
        QVERIFY(sentAt > 0);
        r.TickAt(sentAt + c.timeoutMs - 1);
        QCOMPARE(Action(r).kind, c.kind);
        r.TickAt(sentAt + c.timeoutMs);
        Ended(r, c.kind, c.words);
        QVERIFY(!dl::TimerWanted(r.store));
    }
}

void DeviceLinkTest::LostConnectionAndOldAnswers() {
    Rig r;
    Linked(r);
    DestroyBob(r);
    const QString old = r.outbox.LastId(wire::kUnlinkDevice);
    r.System(em::system_events::kHaomaConnectionLost);
    Ended(r, LinkedActionKind::Destroy, dl::kDestroyDaemonNoAnswer);
    r.ReplyId(old, wire::kDeviceUnlinked, Unlinked(true, true, true));
    Ended(r, LinkedActionKind::Destroy, dl::kDestroyDaemonNoAnswer);

    Rig s;
    Linked(s);
    Verify(s);
    const QString first = s.outbox.LastId(wire::kVerifyDestroyPIN);
    s.TickAt(Action(s).ask.sentAt + dl::kVerifyTimeoutMs);
    Ended(s, LinkedActionKind::Verify, dl::kVerifyDaemonNoAnswer);
    Verify(s);
    const QString second = s.outbox.LastId(wire::kVerifyDestroyPIN);
    QVERIFY(second != first);
    s.ReplyId(first, wire::kDestroyPINVerified, Verified(true, false));
    QCOMPARE(Action(s).kind, LinkedActionKind::Verify);
    QCOMPARE(Action(s).ask.id, second);
    s.ReplyId(second, wire::kDestroyPINVerified, Verified(true, true));
    Ended(s, LinkedActionKind::Verify, dl::kVerifyAccepted);
}

void DeviceLinkTest::LocksAndTheAction() {
    Rig r;
    Linked(r);
    DestroyBob(r);
    r.Mode(keeper::kModeSoftLock);
    QCOMPARE(Action(r).kind, LinkedActionKind::Destroy);
    r.Reply(wire::kUnlinkDevice, wire::kDeviceUnlinked, Unlinked(true, true));
    Ended(r, LinkedActionKind::Destroy, dl::kDestroySentNoAnswer);

    Rig w;
    Linked(w);
    em::LinkedAction& action = w.store.linkedDevices.action;
    action.kind = LinkedActionKind::Destroy;
    action.peerId = Bob();
    action.pin = OtherPin();
    action.want = true;
    w.Mode(keeper::kModeSoftLock);
    QCOMPARE(Action(w).kind, LinkedActionKind::None);
    QVERIFY(Action(w).pin.isEmpty());
    QVERIFY(!Action(w).want);
    QVERIFY(!w.outbox.Of(wire::kUnlinkDevice).size());

    Rig h;
    Linked(h);
    Verify(h);
    h.Mode(keeper::kModeHardLock);
    QVERIFY(Action(h) == em::LinkedAction{});
}

void DeviceLinkTest::GuardOnlyRunSetsThePin() {
    Rig r;
    Linked(r,  false,  false);
    QVERIFY(dl::GuardOnlyOffered(r.store.linkedDevices));
    r.Act(person::kSetDestroyPin);
    QCOMPARE(r.Run().mode, LinkMode::GuardOnly);
    QCOMPARE(r.Run().phase, LinkPhase::Collecting);
    QVERIFY(r.Run().myPin.isEmpty());
    QVERIFY(r.outbox.haoma.isEmpty());
    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Act(person::kLinkProceed);
    QCOMPARE(r.Run().peerId, Bob());
    QCOMPARE(r.Sent(wire::kSetDestroyPIN), 1);
    QCOMPARE(r.outbox.Of(wire::kSetDestroyPIN).first().value(QStringLiteral("payload")).toObject().value(
                 QStringLiteral("new")),
             QJsonValue(QStringLiteral("1234")));
    RunGuardToVerified(r, Bob());
    QCOMPARE(r.Run().phase, LinkPhase::Done);
    QCOMPARE(r.Run().log.last().text, QString::fromUtf8(dl::kCeremonyDone));

    Rig none;
    none.Connect();
    QVERIFY(!dl::GuardOnlyOffered(none.store.linkedDevices));
    none.Act(person::kSetDestroyPin);
    none.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    none.Act(person::kLinkProceed);
    QVERIFY(none.Run().failed);
    QCOMPARE(none.Run().log.last().text, QString::fromUtf8(dl::kNotLinked));
    QCOMPARE(none.Sent(wire::kSetDestroyPIN), 0);
}

void DeviceLinkTest::NoActionPinInTheLog() {
    const LogCapture capture;
    Rig r;
    Linked(r);
    Verify(r, QStringLiteral("9081"));
    r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, Verified(true, false));
    DestroyBob(r, QStringLiteral("7263"));
    r.Reply(wire::kUnlinkDevice, wire::kDeviceUnlinked, Unlinked(true, true, true));
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(QStringLiteral("9081")) && !line.contains(QStringLiteral("7263")),
                 qPrintable(line));
        QVERIFY2(!line.contains(Bob()), qPrintable(line));
    }
}

void DeviceLinkTest::ActionWords() {
    QCOMPARE(dl::BusyLine(LinkedActionKind::Verify), QStringLiteral("Verify destroy PIN: waiting for the answer."));
    QCOMPARE(dl::ActionLabel(LinkedActionKind::Unlink), QStringLiteral("Unlink"));
    QCOMPARE(dl::ActionLabel(LinkedActionKind::Destroy), QStringLiteral("Destroy"));
    QCOMPARE(dl::ActionLabel(LinkedActionKind::StopWaiting), QStringLiteral("Stop waiting"));
    QVERIFY(dl::UnlinkConfirmText(Bob()).startsWith(QStringLiteral("Unlink peer-bob?\n\n")));
    QVERIFY(dl::DestroyConfirmText(Bob()).startsWith(QStringLiteral("Destroy peer-bob?\n\n")));
    QVERIFY(dl::DestroyConfirmText(Bob()).endsWith(QStringLiteral("a wrong PIN changes nothing.")));
    constexpr qint64 kAt = 1000;
    QCOMPARE(dl::DestroyWaitRemaining(kAt, kAt), QStringLiteral("00:00"));
    QCOMPARE(dl::DestroyWaitRemaining(kAt - 5, kAt), QStringLiteral("00:00"));
    QCOMPARE(dl::DestroyWaitRemaining(kAt + 40, kAt), QStringLiteral("00:01"));
    QCOMPARE(dl::DestroyWaitRemaining(kAt + 60, kAt), QStringLiteral("00:01"));
    QCOMPARE(dl::DestroyWaitRemaining(kAt + 61, kAt), QStringLiteral("00:02"));
    QCOMPARE(dl::DestroyWaitRemaining(kAt + 3601, kAt), QStringLiteral("01:01"));
    QCOMPARE(dl::DestroyWaitRemaining(kAt + (qint64{6} * 3600), kAt), QStringLiteral("06:00"));
    QVERIFY(dl::DestroyWaitText(QStringLiteral("05:59"))
                .startsWith(QStringLiteral("Holding this device's address another 05:59 so that device")));
}

}  
