
#include <QtTest/QtTest>

#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "src/core/ring.h"
#include "test/calls_rig.h"

namespace calls_rig {

namespace ring = haoma::desktop::ring;

namespace {

QJsonObject CallIdArgs(const QString& callId) { return {{QStringLiteral("call_id"), callId}}; }

ring::Plan PlanOf(const ring::Decision& decision) { return decision.plan.value_or(ring::Plan{}); }

void Loose(Rig& rig) {
    rig.store.settings.vaultFieldsRead = true;
    rig.store.settings.vaultFields = {{QStringLiteral("notify_shell_enabled"), true},
                                      {QStringLiteral("notifications_on_lock"), true},
                                      {QStringLiteral("notify_show_sender"), true},
                                      {QStringLiteral("notify_disguise_enabled"), false},
                                      {QStringLiteral("notify_noisy"), true}};
}

void Set(Rig& rig, const char* key, bool value) {
    rig.store.settings.vaultFields.insert(QLatin1StringView(key), value);
}

void Ringing(Rig& rig) {
    rig.Messenger();
    Loose(rig);
    haoma::desktop::PeerEntry alice;
    alice.id = AlicePeer();
    alice.label = QStringLiteral("Alice <b>&");
    rig.store.contacts.rows.append(alice);
    rig.Push(AliceIn(QStringLiteral("ringing")));
}

}  

class RingTest : public QObject {
    Q_OBJECT

   private slots:
    void NothingRingsWithoutARingingCall();
    void LooseSettingsRingWithTheName();
    void SkipReasons_data();
    void SkipReasons();
    void OtherChatMutedRings();
    void SoftLockedRingsWithNoButtons();
    void QuietWithoutNoisy();
    void SenderHidden();
    void VideoCall();
    void DuringAnAcceptedCallDeclineOnlyAndOnce();
    void NewestRingingCallWins();
    void SilenceStopsTheRing();
    void SilenceOfACallNotRingingIsDropped();
    void TheEndDropsTheSilence();
    void ToneIsTwoNotesThenQuiet();
};

void RingTest::NothingRingsWithoutARingingCall() {
    Rig rig;
    rig.Messenger();
    Loose(rig);
    QVERIFY(ring::Decide(rig.store).callId.isEmpty());
    rig.Push(AliceIn(QStringLiteral("accepted")));
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.callId.isEmpty());
    QVERIFY(!decision.plan);
}

void RingTest::LooseSettingsRingWithTheName() {
    Rig rig;
    Ringing(rig);
    const ring::Decision decision = ring::Decide(rig.store);
    QCOMPARE(decision.callId, CallA());
    QVERIFY(decision.skip == nullptr);
    QVERIFY(decision.plan);
    QCOMPARE(PlanOf(decision).callId, CallA());
    QCOMPARE(PlanOf(decision).label, QStringLiteral("Alice <b>&"));
    QVERIFY(!PlanOf(decision).video);
    QVERIFY(PlanOf(decision).buttons);
    QVERIFY(!PlanOf(decision).declineOnly);
    QVERIFY(PlanOf(decision).loop);
}

void RingTest::SkipReasons_data() {
    QTest::addColumn<QStringList>("changes");
    QTest::addColumn<QString>("reason");
    const QStringList all{QStringLiteral("unread"), QStringLiteral("off"), QStringLiteral("locked"),
                          QStringLiteral("muted"), QStringLiteral("disguised")};
    QTest::newRow("settings not read") << all << QStringLiteral("no-settings");
    QTest::newRow("notifications off") << all.mid(1) << QStringLiteral("notifications-off");
    QTest::newRow("soft-locked") << all.mid(2) << QStringLiteral("soft-locked+notifications_on_lock=false");
    QTest::newRow("chat muted") << all.mid(3) << QStringLiteral("chat-muted");
    QTest::newRow("disguised") << all.mid(4) << QStringLiteral("disguised");
}

void RingTest::SkipReasons() {
    QFETCH(QStringList, changes);
    QFETCH(QString, reason);
    Rig rig;
    Ringing(rig);
    for (const QString& change : std::as_const(changes)) {
        if (change == QLatin1StringView("unread")) {
            rig.store.settings.vaultFieldsRead = false;
        } else if (change == QLatin1StringView("off")) {
            Set(rig, "notify_shell_enabled", false);
        } else if (change == QLatin1StringView("locked")) {
            rig.store.lock.mode = Word(keeper::kModeSoftLock);
            Set(rig, "notifications_on_lock", false);
        } else if (change == QLatin1StringView("muted")) {
            rig.store.chats.rows.first().notificationsMuted = true;
        } else {
            Set(rig, "notify_disguise_enabled", true);
        }
    }
    const ring::Decision decision = ring::Decide(rig.store);
    QCOMPARE(decision.callId, CallA());
    QVERIFY(!decision.plan);
    QCOMPARE(QString::fromLatin1(decision.skip), reason);
}

void RingTest::OtherChatMutedRings() {
    Rig rig;
    Ringing(rig);
    rig.store.chats.rows.last().notificationsMuted = true;
    QCOMPARE(rig.store.chats.rows.last().chatId, Bob());
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.plan);
    QVERIFY(decision.skip == nullptr);
}

void RingTest::SoftLockedRingsWithNoButtons() {
    Rig rig;
    Ringing(rig);
    rig.store.lock.mode = Word(keeper::kModeSoftLock);
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.plan);
    QVERIFY(!PlanOf(decision).buttons);
    QVERIFY(PlanOf(decision).loop);
}

void RingTest::QuietWithoutNoisy() {
    Rig rig;
    Ringing(rig);
    Set(rig, "notify_noisy", false);
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.plan);
    QVERIFY(!PlanOf(decision).loop);
}

void RingTest::SenderHidden() {
    Rig rig;
    Ringing(rig);
    Set(rig, "notify_show_sender", false);
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.plan);
    QVERIFY(PlanOf(decision).label.isEmpty());
}

void RingTest::VideoCall() {
    Rig rig;
    Ringing(rig);
    rig.store.calls.live[CallA()].modalities.append(QStringLiteral("video"));
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.plan);
    QVERIFY(PlanOf(decision).video);
}

void RingTest::DuringAnAcceptedCallDeclineOnlyAndOnce() {
    Rig rig;
    Ringing(rig);
    rig.Push({.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .direction = Out(),
              .status = QStringLiteral("accepted"), .failReason = {}});
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.plan);
    QCOMPARE(PlanOf(decision).callId, CallA());
    QVERIFY(PlanOf(decision).declineOnly);
    QVERIFY(!PlanOf(decision).loop);
}

void RingTest::NewestRingingCallWins() {
    Rig rig;
    Ringing(rig);
    rig.Push({.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .direction = In(),
              .status = QStringLiteral("ringing"), .failReason = {}});
    rig.store.calls.live[CallB()].startedAt = rig.store.calls.live[CallA()].startedAt + 1;
    QCOMPARE(ring::Decide(rig.store).callId, CallB());
    rig.Person(person::kSilence, CallIdArgs(CallB()));
    QCOMPARE(ring::Decide(rig.store).callId, CallA());
}

void RingTest::SilenceStopsTheRing() {
    Rig rig;
    Ringing(rig);
    rig.outbox.haoma.clear();
    rig.Person(person::kSilence, CallIdArgs(CallA()));
    QVERIFY(rig.store.calls.silenced.contains(CallA()));
    QVERIFY(rig.outbox.haoma.isEmpty());
    QCOMPARE(rig.store.calls.live.value(CallA()).status, QStringLiteral("ringing"));
    const ring::Decision decision = ring::Decide(rig.store);
    QVERIFY(decision.callId.isEmpty());
    QVERIFY(!decision.plan);
}

void RingTest::SilenceOfACallNotRingingIsDropped() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kSilence, CallIdArgs(CallA()));
    QVERIFY(rig.store.calls.silenced.isEmpty());
    rig.Person(person::kSilence, CallIdArgs(CallB()));
    QVERIFY(rig.store.calls.silenced.isEmpty());
}

void RingTest::TheEndDropsTheSilence() {
    Rig rig;
    Ringing(rig);
    rig.Person(person::kSilence, CallIdArgs(CallA()));
    rig.Push(AliceIn(QStringLiteral("ended")));
    QVERIFY(rig.store.calls.silenced.isEmpty());
}

void RingTest::ToneIsTwoNotesThenQuiet() {
    constexpr int kRate = 48000;
    const std::vector<std::int16_t> tone = ring::Tone(kRate);
    QCOMPARE(tone.size(), static_cast<std::size_t>(2 * kRate));
    const auto note = static_cast<std::size_t>(kRate * 4 / 10);
    QCOMPARE(tone.front(), std::int16_t{0});
    QVERIFY(std::abs(tone[note - 1]) < 100);
    QVERIFY(std::abs(tone[note]) < 100);
    const auto peak = [&](std::size_t from, std::size_t to) {
        int most = 0;
        for (std::size_t i = from; i < to; ++i) {
            most = std::max(most, std::abs(static_cast<int>(tone[i])));
        }
        return most;
    };
    QVERIFY(peak(0, note) > 8000 && peak(0, note) <= 8192);
    QVERIFY(peak(note, 2 * note) > 8000 && peak(note, 2 * note) <= 8192);
    QCOMPARE(peak(2 * note, tone.size()), 0);
}

}  

QTEST_GUILESS_MAIN(calls_rig::RingTest)
#include "ring_test.moc"
