
#include <QtTest/QtTest>

#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QSet>
#include <QString>

#include <cstdint>
#include <optional>

#include "src/core/contacts.h"
#include "src/core/dispatcher_calls.h"
#include "test/calls_rig.h"

namespace calls_rig {
namespace {

using calls::Health;
using calls::Side;
using em::StreamSide;

constexpr qint64 kT0 = 1000000;
constexpr qint64 kWarnAgeMs = 2000;
constexpr qint64 kBadAgeMs = 5000;
constexpr qint64 kDeadEndMs = 10000;
constexpr double kJitterWarnMs = 80;
constexpr double kJitterBadMs = 200;
constexpr double kJitterStep = 0.5;
constexpr double kJitterSome = 12.5;
constexpr qint64 kFrames = 100;
constexpr qint64 kMoreFrames = 150;
constexpr qint64 kFewerFrames = 90;
constexpr qint64 kOtherFrames = 50;

constexpr std::uint64_t kNoError = 0;
constexpr qint64 kNone = 0;

QString Ringing() { return QStringLiteral("ringing"); }
QString Ended() { return QStringLiteral("ended"); }

struct SampleOf {
    QString side;
    qint64 framesIn = 0;
    qint64 framesOut = 0;
    qint64 atMs = 0;
};

QJsonObject StatsBody(const QString& callId, const SampleOf& sample) {
    return {{QStringLiteral("call_id"), callId},
            {QStringLiteral("side"), sample.side},
            {QStringLiteral("type"), QStringLiteral("stats")},
            {QStringLiteral("frames_in"), sample.framesIn},
            {QStringLiteral("frames_out"), sample.framesOut}};
}

QString LongCall() { return QStringLiteral("call-0123456789abcdef"); }

void SampleOfCall(em::Store& store, const QString& callId, const SampleOf& sample) {
    calls::TakeStreamEvent(store, {.body = StatsBody(callId, sample), .nowMs = sample.atMs});
}

void Sample(em::Store& store, const SampleOf& sample) { SampleOfCall(store, CallA(), sample); }

void BothSidesOf(em::Store& store, const QString& callId, qint64 atMs) {
    SampleOfCall(store, callId, {.side = QStringLiteral("mic"), .framesIn = 0, .framesOut = kFrames, .atMs = atMs});
    SampleOfCall(store, callId, {.side = QStringLiteral("spk"), .framesIn = kFrames, .framesOut = 0, .atMs = atMs});
}

void BothSides(em::Store& store, qint64 atMs) { BothSidesOf(store, CallA(), atMs); }

void InLongCall(Rig& rig) {
    rig.Messenger();
    CallOf call = AliceIn(QStringLiteral("accepted"));
    call.callId = LongCall();
    rig.Push(call);
    rig.outbox.haoma.clear();
}

struct SideOf {
    qint64 atMs = 0;
    qint64 frames = 0;
    qint64 prevFrames = 0;
    double jitterMs = 0;
};

StreamSide MicSide(const SideOf& side) {
    StreamSide made;
    made.lastSampleMs = side.atMs;
    made.framesOut = side.frames;
    made.prevFramesOut = side.prevFrames;
    made.hasPrev = true;
    return made;
}

StreamSide SpkSide(const SideOf& side) {
    StreamSide made;
    made.lastSampleMs = side.atMs;
    made.framesIn = side.frames;
    made.prevFramesIn = side.prevFrames;
    made.jitterMs = side.jitterMs;
    made.hasPrev = true;
    return made;
}

void Tick(Rig& rig, qint64 nowMs) { rig.System(system_events::kCallWatchTick, {{QStringLiteral("now"), nowMs}}); }

QJsonObject CallIdArgs(const QString& callId) { return {{QStringLiteral("call_id"), callId}}; }

QJsonObject PayloadOf(const QJsonObject& frame) { return frame.value(QStringLiteral("payload")).toObject(); }

struct LogLine {
    QtMsgType type = QtDebugMsg;
    QString text;
};

QList<LogLine>& CapturedLines() {
    static QList<LogLine> lines;
    return lines;
}

void CaptureLine(QtMsgType type, const QMessageLogContext&  , const QString& message) {
    CapturedLines().append({.type = type, .text = message});
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Start() {
        CapturedLines().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
        return qInstallMessageHandler(CaptureLine);
    }

    [[nodiscard]] static QStringList Lines(QtMsgType type, const QString& part) {
        QStringList found;
        for (const LogLine& line : CapturedLines()) {
            if (line.type == type && line.text.contains(part)) {
                found.append(line.text);
            }
        }
        return found;
    }

    QtMessageHandler previous = nullptr;
};

void FillCallA(Rig& rig) {
    rig.Person(person::kMute, CallIdArgs(CallA()));
    rig.Frame(wire::kCallControlled, rig.LastId(wire::kCallControl),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("action"), QStringLiteral("mute")}});
    BothSides(rig.store, kT0);
    Tick(rig, kT0 + kBadAgeMs + 1);
    rig.Frame(wire::kCallStreamEvent, {},
              {{QStringLiteral("call_id"), CallA()},
               {QStringLiteral("side"), QStringLiteral("spk")},
               {QStringLiteral("type"), QStringLiteral("warn")},
               {QStringLiteral("reason"), QStringLiteral("late")}});
    rig.store.calls.autoEnds.append(CallA());
    rig.outbox.haoma.clear();
}

bool CallAHasState(const em::CallsPart& part) {
    return part.muted.contains(CallA()) || part.streams.contains(CallA()) || part.deadSince.contains(CallA()) ||
           part.autoEnds.contains(CallA()) || part.warned.contains(CallA());
}

struct RowOf {
    QString callId;
    QString chatId;
    QString peerId;
    QString status;
    qint64 startedAt = 0;
    QString direction = QString();
};

void AddRow(em::CallsPart& part, const RowOf& row) {
    em::CallEntry entry;
    entry.callId = row.callId;
    entry.chatId = row.chatId;
    entry.peerId = row.peerId;
    entry.direction = row.direction;
    entry.status = row.status;
    entry.startedAt = row.startedAt;
    part.live.insert(row.callId, entry);
}

QString Accepted() { return QStringLiteral("accepted"); }

em::Store AwakeStore() {
    em::Store store;
    store.lock.screen = em::screens::Screen::Messenger;
    store.session.haomaConnected = true;
    AddRow(store.calls,
           {.callId = CallA(), .chatId = Alice(), .peerId = AlicePeer(), .status = Accepted(), .startedAt = kT0});
    StreamSide mic;
    mic.lastSampleMs = kT0;
    store.calls.streams[CallA()].mic = mic;
    return store;
}

}  

class CallsLiveTest : public QObject {
    Q_OBJECT

   private slots:
    void NextFirstSampleHasItsOwnPrev();
    void NextKeepsThePreviousCounts();
    void HealthOfMic();
    void HealthOfSpk();
    void WatchEntersAndClears();
    void WatchFiresOnceAfterTenSeconds();
    void WatchWaitsOutALostConnection();
    void AutoEndRefusedGivesNoWords();
    void AutoEndForACallNotLiveSendsNothing();
    void WatchPeerSilentWins();
    void WatchNeedsFramesInBeforePeerSilent();
    void WatchSkipsAnEndOut();
    void WatchSkipsACallNotAccepted();
    void WatchSkipsOneSideSeen();
    void TickAfterTheCallEndedDoesNothing();
    void EndOfAnEndedCallRefusedGivesNoWords();
    void EndOfALiveCallRefusedGivesWords();
    void MuteSendsTheInverse();
    void MuteOnACallNotAcceptedSendsNothing();
    void LateControlledIsDropped();
    void ControlRefusedWords_data();
    void ControlRefusedWords();
    void ControlRefusedUnknownCallDropsTheRow();
    void ControlRefusedForACallNotLiveGivesNoWords();
    void StatsOfOtherSidesAreDropped();
    void StatsMoveNoView();
    void WarnLogsOnceWithNoReason();
    void CameraOpenIsDebugOnly();
    void TerminalPushDropsTheCallState();
    void UnknownCallRefusalDropsTheCallState();
    void InCallPeersAcceptedOnly();
    void PeerCallsMarkOrder();
    void CallElsewhereSkipsTheOpenChat();
    void CallElsewhereTakesTheOldest();
    void KeepAwakeWantedNeedsEveryPart();
    void KeepAwakeWantedSampleAgeEdge();
    void KeepAwakeWantedAnyFreshCall();
    void CallElsewhereSkipsAnEmptyChat();
};

void CallsLiveTest::InCallPeersAcceptedOnly() {
    em::CallsPart part;
    QVERIFY(calls::InCallPeers(part).isEmpty());
    AddRow(part, {.callId = CallA(), .chatId = Alice(), .peerId = AlicePeer(), .status = Accepted(), .startedAt = kT0});
    AddRow(part, {.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .status = Ringing(), .startedAt = kT0});
    AddRow(part, {.callId = LongCall(), .chatId = Bob(), .peerId = QString(), .status = Accepted(), .startedAt = kT0});
    QCOMPARE(calls::InCallPeers(part), QSet<QString>{AlicePeer()});
}

void CallsLiveTest::PeerCallsMarkOrder() {
    using calls::CallMark;
    em::CallsPart part;
    QVERIFY(calls::PeerCalls(part).isEmpty());
    const QString in = QStringLiteral("in");
    const QString out = QStringLiteral("out");
    AddRow(part, {.callId = CallB(), .chatId = Alice(), .peerId = AlicePeer(), .status = Ringing(), .startedAt = kT0,
                  .direction = in});
    QCOMPARE(calls::PeerCalls(part).value(AlicePeer()), (calls::PeerCall{CallMark::RingingIn, CallB()}));
    AddRow(part, {.callId = CallA(), .chatId = Alice(), .peerId = AlicePeer(), .status = Ringing(),
                  .startedAt = kT0 + 2, .direction = out});
    QCOMPARE(calls::PeerCalls(part).value(AlicePeer()), (calls::PeerCall{CallMark::RingingIn, CallA()}));
    AddRow(part, {.callId = QStringLiteral("k-acc"), .chatId = Alice(), .peerId = AlicePeer(), .status = Accepted(),
                  .startedAt = kT0 + 1, .direction = out});
    QCOMPARE(calls::PeerCalls(part).value(AlicePeer()), (calls::PeerCall{CallMark::Accepted, CallA()}));
    em::CallsPart outOnly;
    AddRow(outOnly, {.callId = LongCall(), .chatId = Alice(), .peerId = AlicePeer(), .status = Ringing(),
                     .startedAt = kT0, .direction = out});
    QCOMPARE(calls::PeerCalls(outOnly).value(AlicePeer()), (calls::PeerCall{CallMark::RingingOut, LongCall()}));
    AddRow(part, {.callId = QStringLiteral("k-none"), .chatId = Bob(), .peerId = QString(), .status = Accepted(),
                  .startedAt = kT0, .direction = in});
    QCOMPARE(calls::PeerCalls(part).size(), 1);
}

void CallsLiveTest::CallElsewhereSkipsTheOpenChat() {
    em::CallsPart part;
    QCOMPARE(calls::CallElsewhere(part, Alice()), QString());
    AddRow(part, {.callId = CallA(), .chatId = Alice(), .peerId = AlicePeer(), .status = Accepted(), .startedAt = kT0});
    QCOMPARE(calls::CallElsewhere(part, Alice()), QString());
    QCOMPARE(calls::CallElsewhere(part, Bob()), Alice());
}

void CallsLiveTest::CallElsewhereTakesTheOldest() {
    em::CallsPart part;
    const QString carol = QStringLiteral("c-carol");
    AddRow(part, {.callId = CallA(), .chatId = Alice(), .peerId = AlicePeer(), .status = Ringing(), .startedAt = kT0});
    AddRow(part, {.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .status = Accepted(), .startedAt = kT0 - 1});
    QCOMPARE(calls::CallElsewhere(part, carol), Bob());
    QCOMPARE(calls::CallElsewhere(part, Bob()), Alice());
}

void CallsLiveTest::KeepAwakeWantedNeedsEveryPart() {
    QVERIFY(calls::KeepAwakeWanted(AwakeStore(), kT0));
    em::Store cover = AwakeStore();
    cover.lock.screen = em::screens::Screen::Cover;
    QVERIFY(!calls::KeepAwakeWanted(cover, kT0));
    em::Store lost = AwakeStore();
    lost.session.haomaConnected = false;
    QVERIFY(!calls::KeepAwakeWanted(lost, kT0));
    em::Store ringing = AwakeStore();
    ringing.calls.live[CallA()].status = Ringing();
    QVERIFY(!calls::KeepAwakeWanted(ringing, kT0));
    em::Store unsampled = AwakeStore();
    unsampled.calls.streams.clear();
    QVERIFY(!calls::KeepAwakeWanted(unsampled, kT0));
    em::Store spkOnly = AwakeStore();
    spkOnly.calls.streams[CallA()].spk = spkOnly.calls.streams[CallA()].mic;
    spkOnly.calls.streams[CallA()].mic.reset();
    QVERIFY(calls::KeepAwakeWanted(spkOnly, kT0));
}

void CallsLiveTest::KeepAwakeWantedSampleAgeEdge() {
    const em::Store store = AwakeStore();
    QVERIFY(calls::KeepAwakeWanted(store, kT0 + kBadAgeMs - 1));
    QVERIFY(!calls::KeepAwakeWanted(store, kT0 + kBadAgeMs));
    QVERIFY(!calls::KeepAwakeWanted(store, kT0 - 1));
}

void CallsLiveTest::KeepAwakeWantedAnyFreshCall() {
    em::Store store = AwakeStore();
    AddRow(store.calls,
           {.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .status = Accepted(), .startedAt = kT0});
    StreamSide mic;
    mic.lastSampleMs = kT0 + kBadAgeMs;
    store.calls.streams[CallB()].mic = mic;
    QVERIFY(calls::KeepAwakeWanted(store, kT0 + kBadAgeMs));
}

void CallsLiveTest::CallElsewhereSkipsAnEmptyChat() {
    em::CallsPart part;
    AddRow(part, {.callId = CallA(), .chatId = QString(), .peerId = AlicePeer(), .status = Accepted(), .startedAt = kT0});
    QCOMPARE(calls::CallElsewhere(part, Bob()), QString());
    AddRow(part, {.callId = CallB(), .chatId = Alice(), .peerId = AlicePeer(), .status = Accepted(), .startedAt = kT0 + 1});
    QCOMPARE(calls::CallElsewhere(part, Bob()), Alice());
}

void CallsLiveTest::NextFirstSampleHasItsOwnPrev() {
    const QJsonObject body{{QStringLiteral("frames_in"), kFrames},
                           {QStringLiteral("frames_out"), kOtherFrames},
                           {QStringLiteral("jitter_ms"), kJitterSome}};
    const StreamSide side = calls::Next(std::nullopt, body, kT0);
    QCOMPARE(side.lastSampleMs, kT0);
    QCOMPARE(side.framesIn, kFrames);
    QCOMPARE(side.prevFramesIn, kFrames);
    QCOMPARE(side.framesOut, kOtherFrames);
    QCOMPARE(side.prevFramesOut, kOtherFrames);
    QCOMPARE(side.jitterMs, kJitterSome);
    QVERIFY(!side.hasPrev);
    const StreamSide empty = calls::Next(std::nullopt, {}, kT0);
    QCOMPARE(empty.framesIn, kNone);
    QCOMPARE(empty.framesOut, kNone);
    QCOMPARE(empty.jitterMs, 0.0);
}

void CallsLiveTest::NextKeepsThePreviousCounts() {
    const StreamSide first =
        calls::Next(std::nullopt, {{QStringLiteral("frames_in"), kFrames}, {QStringLiteral("frames_out"), kOtherFrames}}, kT0);
    const StreamSide second = calls::Next(
        first, {{QStringLiteral("frames_in"), kMoreFrames}, {QStringLiteral("frames_out"), kFrames}}, kT0 + kWarnAgeMs);
    QCOMPARE(second.lastSampleMs, kT0 + kWarnAgeMs);
    QCOMPARE(second.framesIn, kMoreFrames);
    QCOMPARE(second.prevFramesIn, kFrames);
    QCOMPARE(second.framesOut, kFrames);
    QCOMPARE(second.prevFramesOut, kOtherFrames);
    QVERIFY(second.hasPrev);
}

void CallsLiveTest::HealthOfMic() {
    QCOMPARE(calls::HealthOf(std::nullopt, Side::Mic, kT0), Health::Bad);
    const StreamSide moving = MicSide({.atMs = kT0, .frames = kMoreFrames, .prevFrames = kFrames, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(moving, Side::Mic, kT0 + kWarnAgeMs), Health::Ok);
    QCOMPARE(calls::HealthOf(moving, Side::Mic, kT0 + kWarnAgeMs + 1), Health::Warn);
    QCOMPARE(calls::HealthOf(moving, Side::Mic, kT0 + kBadAgeMs), Health::Warn);
    QCOMPARE(calls::HealthOf(moving, Side::Mic, kT0 + kBadAgeMs + 1), Health::Bad);
    const StreamSide same = MicSide({.atMs = kT0, .frames = kFrames, .prevFrames = kFrames, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(same, Side::Mic, kT0), Health::Warn);
    const StreamSide fewer = MicSide({.atMs = kT0, .frames = kFewerFrames, .prevFrames = kFrames, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(fewer, Side::Mic, kT0), Health::Warn);
    const StreamSide none = MicSide({.atMs = kT0, .frames = 0, .prevFrames = 0, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(none, Side::Mic, kT0), Health::Ok);
    StreamSide first = same;
    first.hasPrev = false;
    QCOMPARE(calls::HealthOf(first, Side::Mic, kT0), Health::Ok);
    StreamSide jittery = moving;
    jittery.jitterMs = kJitterBadMs + kJitterStep;
    QCOMPARE(calls::HealthOf(jittery, Side::Mic, kT0), Health::Ok);
}

void CallsLiveTest::HealthOfSpk() {
    QCOMPARE(calls::HealthOf(std::nullopt, Side::Spk, kT0), Health::Bad);
    const StreamSide moving = SpkSide({.atMs = kT0, .frames = kMoreFrames, .prevFrames = kFrames, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(moving, Side::Spk, kT0 + kWarnAgeMs), Health::Ok);
    QCOMPARE(calls::HealthOf(moving, Side::Spk, kT0 + kWarnAgeMs + 1), Health::Warn);
    QCOMPARE(calls::HealthOf(moving, Side::Spk, kT0 + kBadAgeMs), Health::Warn);
    QCOMPARE(calls::HealthOf(moving, Side::Spk, kT0 + kBadAgeMs + 1), Health::Bad);
    StreamSide jitter = moving;
    jitter.jitterMs = kJitterWarnMs;
    QCOMPARE(calls::HealthOf(jitter, Side::Spk, kT0), Health::Ok);
    jitter.jitterMs = kJitterWarnMs + kJitterStep;
    QCOMPARE(calls::HealthOf(jitter, Side::Spk, kT0), Health::Warn);
    jitter.jitterMs = kJitterBadMs;
    QCOMPARE(calls::HealthOf(jitter, Side::Spk, kT0), Health::Warn);
    jitter.jitterMs = kJitterBadMs + kJitterStep;
    QCOMPARE(calls::HealthOf(jitter, Side::Spk, kT0), Health::Bad);
    const StreamSide same = SpkSide({.atMs = kT0, .frames = kFrames, .prevFrames = kFrames, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(same, Side::Spk, kT0), Health::Bad);
    const StreamSide fewer = SpkSide({.atMs = kT0, .frames = kFewerFrames, .prevFrames = kFrames, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(fewer, Side::Spk, kT0), Health::Ok);
    const StreamSide none = SpkSide({.atMs = kT0, .frames = 0, .prevFrames = 0, .jitterMs = 0});
    QCOMPARE(calls::HealthOf(none, Side::Spk, kT0), Health::Ok);
}

void CallsLiveTest::WatchEntersAndClears() {
    const LogCapture capture;
    Rig rig;
    InLongCall(rig);
    BothSidesOf(rig.store, LongCall(), kT0);
    Tick(rig, kT0 + kBadAgeMs);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    Tick(rig, kT0 + kBadAgeMs + 1);
    QCOMPARE(rig.store.calls.deadSince.value(LongCall()), kT0 + kBadAgeMs + 1);
    const QStringList entered = LogCapture::Lines(QtWarningMsg, QStringLiteral("dead call entered"));
    QCOMPARE(entered.size(), 1);
    QVERIFY(entered.first().contains(QStringLiteral("bilateral-stale")));
    QVERIFY(entered.first().contains(haoma::desktop::contacts::ShortId(LongCall())));
    QVERIFY(!entered.first().contains(LongCall()));
    const qint64 later = kT0 + kBadAgeMs + kWarnAgeMs;
    SampleOfCall(rig.store, LongCall(),
                 {.side = QStringLiteral("mic"), .framesIn = 0, .framesOut = kMoreFrames, .atMs = later});
    SampleOfCall(rig.store, LongCall(),
                 {.side = QStringLiteral("spk"), .framesIn = kMoreFrames, .framesOut = 0, .atMs = later});
    Tick(rig, later);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    const QStringList cleared = LogCapture::Lines(QtInfoMsg, QStringLiteral("dead call cleared"));
    QCOMPARE(cleared.size(), 1);
    QVERIFY(!cleared.first().contains(LongCall()));
    QVERIFY(rig.OutOf(wire::kRespondCall).isEmpty());
}

void CallsLiveTest::WatchWaitsOutALostConnection() {
    Rig rig;
    rig.InCall();
    BothSides(rig.store, kT0);
    const qint64 entered = kT0 + kBadAgeMs + 1;
    Tick(rig, entered);
    QVERIFY(rig.store.calls.deadSince.contains(CallA()));
    rig.System(system_events::kHaomaConnectionLost);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    Tick(rig, entered + kDeadEndMs + 1);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    rig.System(system_events::kHaomaConnectionMade);
    rig.Frame(wire::kWelcome, rig.LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    QVERIFY(rig.store.session.haomaConnected);
    Tick(rig, entered + kDeadEndMs + kDeadEndMs);
    QVERIFY(rig.OutOf(wire::kRespondCall).isEmpty());
}

void CallsLiveTest::WatchFiresOnceAfterTenSeconds() {
    Rig rig;
    rig.InCall();
    BothSides(rig.store, kT0);
    const qint64 entered = kT0 + kBadAgeMs + 1;
    Tick(rig, entered);
    Tick(rig, entered + kDeadEndMs);
    QVERIFY(rig.OutOf(wire::kRespondCall).isEmpty());
    Tick(rig, entered + kDeadEndMs + 1);
    const QList<QJsonObject> ends = rig.OutOf(wire::kRespondCall);
    QCOMPARE(ends.size(), 1);
    const QJsonObject payload = PayloadOf(ends.first());
    QCOMPARE(payload.value(QStringLiteral("call_id")).toString(), CallA());
    QCOMPARE(payload.value(QStringLiteral("action")).toString(), Word(calls::kActionEnd));
    QCOMPARE(payload.value(QStringLiteral("reason")).toString(), Word(calls::kReasonAutoHangup));
    const QString id = ends.first().value(QStringLiteral("id")).toString();
    QVERIFY(rig.store.calls.asks.value(id).automatic);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    QVERIFY(rig.store.calls.autoEnds.isEmpty());
    Tick(rig, entered + kDeadEndMs + kDeadEndMs);
    QCOMPARE(rig.OutOf(wire::kRespondCall).size(), 1);
}

void CallsLiveTest::AutoEndRefusedGivesNoWords() {
    Rig rig;
    rig.InCall();
    BothSides(rig.store, kT0);
    const qint64 entered = kT0 + kBadAgeMs + 1;
    Tick(rig, entered);
    Tick(rig, entered + kDeadEndMs + 1);
    rig.Refuse(rig.LastId(wire::kRespondCall), QStringLiteral("backend_send"));
    QCOMPARE(rig.store.calls.error.count, kNoError);
    QVERIFY(rig.store.calls.error.words.isEmpty());
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsLiveTest::AutoEndForACallNotLiveSendsNothing() {
    Rig rig;
    rig.InCall();
    rig.store.calls.autoEnds.append(CallB());
    Tick(rig, kT0);
    QVERIFY(rig.OutOf(wire::kRespondCall).isEmpty());
    QVERIFY(rig.store.calls.autoEnds.isEmpty());
}

void CallsLiveTest::WatchPeerSilentWins() {
    const LogCapture capture;
    Rig rig;
    rig.InCall();
    BothSides(rig.store, kT0);
    Sample(rig.store, {.side = QStringLiteral("spk"), .framesIn = kFrames, .framesOut = 0, .atMs = kT0});
    Tick(rig, kT0 + kBadAgeMs + 1);
    const QStringList entered = LogCapture::Lines(QtWarningMsg, QStringLiteral("dead call entered"));
    QCOMPARE(entered.size(), 1);
    QVERIFY(entered.first().contains(QStringLiteral("peer-silent")));
}

void CallsLiveTest::WatchNeedsFramesInBeforePeerSilent() {
    Rig rig;
    rig.InCall();
    Sample(rig.store, {.side = QStringLiteral("mic"), .framesIn = 0, .framesOut = kFrames, .atMs = kT0});
    Sample(rig.store, {.side = QStringLiteral("spk"), .framesIn = 0, .framesOut = 0, .atMs = kT0});
    Sample(rig.store, {.side = QStringLiteral("spk"), .framesIn = 0, .framesOut = 0, .atMs = kT0});
    Tick(rig, kT0);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    Sample(rig.store, {.side = QStringLiteral("spk"), .framesIn = kFrames, .framesOut = 0, .atMs = kT0});
    Sample(rig.store, {.side = QStringLiteral("spk"), .framesIn = kFrames, .framesOut = 0, .atMs = kT0});
    Tick(rig, kT0);
    QCOMPARE(rig.store.calls.deadSince.value(CallA()), kT0);
}

void CallsLiveTest::WatchSkipsAnEndOut() {
    Rig rig;
    rig.InCall();
    BothSides(rig.store, kT0);
    rig.Person(person::kHangUp, CallIdArgs(CallA()));
    QVERIFY(rig.store.calls.endSent.contains(CallA()));
    Tick(rig, kT0 + kBadAgeMs + 1);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
}

void CallsLiveTest::WatchSkipsACallNotAccepted() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(Ringing()));
    BothSides(rig.store, kT0);
    Tick(rig, kT0 + kBadAgeMs + 1);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
}

void CallsLiveTest::WatchSkipsOneSideSeen() {
    Rig rig;
    rig.InCall();
    Sample(rig.store, {.side = QStringLiteral("mic"), .framesIn = 0, .framesOut = kFrames, .atMs = kT0});
    Tick(rig, kT0 + kBadAgeMs + 1);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
}

void CallsLiveTest::TickAfterTheCallEndedDoesNothing() {
    Rig rig;
    rig.InCall();
    BothSides(rig.store, kT0);
    rig.Push(AliceIn(Ended()));
    rig.outbox.haoma.clear();
    Tick(rig, kT0 + kBadAgeMs + kDeadEndMs);
    QVERIFY(rig.store.calls.deadSince.isEmpty());
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void CallsLiveTest::EndOfAnEndedCallRefusedGivesNoWords() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kHangUp, CallIdArgs(CallA()));
    const QString id = rig.LastId(wire::kRespondCall);
    rig.Push(AliceIn(Ended()));
    rig.Refuse(id, QStringLiteral("backend_send"));
    QCOMPARE(rig.store.calls.error.count, kNoError);
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsLiveTest::EndOfALiveCallRefusedGivesWords() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kHangUp, CallIdArgs(CallA()));
    rig.Refuse(rig.LastId(wire::kRespondCall), QStringLiteral("backend_send"));
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsNoEnd));
    QVERIFY(rig.store.calls.live.contains(CallA()));
}

void CallsLiveTest::MuteSendsTheInverse() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kMute, CallIdArgs(CallA()));
    QCOMPARE(rig.OutOf(wire::kCallControl).size(), 1);
    QCOMPARE(PayloadOf(rig.OutOf(wire::kCallControl).last()).value(QStringLiteral("action")).toString(),
             Word(calls::kControlMute));
    QCOMPARE(PayloadOf(rig.OutOf(wire::kCallControl).last()).value(QStringLiteral("call_id")).toString(), CallA());
    QVERIFY(rig.store.calls.muted.isEmpty());
    rig.Person(person::kMute, CallIdArgs(CallA()));
    QCOMPARE(rig.OutOf(wire::kCallControl).size(), 2);
    QCOMPARE(PayloadOf(rig.OutOf(wire::kCallControl).last()).value(QStringLiteral("action")).toString(),
             Word(calls::kControlMute));
    rig.Frame(wire::kCallControlled, rig.LastId(wire::kCallControl),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("action"), Word(calls::kControlMute)}});
    QVERIFY(rig.store.calls.muted.contains(CallA()));
    rig.Person(person::kMute, CallIdArgs(CallA()));
    QCOMPARE(PayloadOf(rig.OutOf(wire::kCallControl).last()).value(QStringLiteral("action")).toString(),
             Word(calls::kControlUnmute));
    QVERIFY(rig.store.calls.muted.contains(CallA()));
    rig.Frame(wire::kCallControlled, rig.LastId(wire::kCallControl),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("action"), Word(calls::kControlUnmute)}});
    QVERIFY(rig.store.calls.muted.isEmpty());
}

void CallsLiveTest::MuteOnACallNotAcceptedSendsNothing() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(Ringing()));
    rig.outbox.haoma.clear();
    rig.Person(person::kMute, CallIdArgs(CallA()));
    rig.Person(person::kMute, CallIdArgs(CallB()));
    QVERIFY(rig.OutOf(wire::kCallControl).isEmpty());
}

void CallsLiveTest::LateControlledIsDropped() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kMute, CallIdArgs(CallA()));
    const QString id = rig.LastId(wire::kCallControl);
    rig.Push(AliceIn(Ended()));
    rig.Frame(wire::kCallControlled, id,
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("action"), Word(calls::kControlMute)}});
    QVERIFY(rig.store.calls.muted.isEmpty());
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsLiveTest::ControlRefusedWords_data() {
    QTest::addColumn<QString>("code");
    QTest::addColumn<bool>("unmute");
    QTest::addColumn<QString>("words");
    QTest::newRow("not_ready") << QStringLiteral("not_ready") << false << Word(calls::kWordsNotReady);
    QTest::newRow("internal mute") << QStringLiteral("internal") << false << Word(calls::kWordsNoMute);
    QTest::newRow("bad_request unmute") << QStringLiteral("bad_request") << true << Word(calls::kWordsNoUnmute);
}

void CallsLiveTest::ControlRefusedWords() {
    QFETCH(QString, code);
    QFETCH(bool, unmute);
    QFETCH(QString, words);
    Rig rig;
    rig.InCall();
    if (unmute) {
        rig.store.calls.muted.insert(CallA());
    }
    rig.Person(person::kMute, CallIdArgs(CallA()));
    rig.Refuse(rig.LastId(wire::kCallControl), code);
    QCOMPARE(rig.store.calls.error.words, words);
    QCOMPARE(rig.store.calls.error.callId, CallA());
    QVERIFY(rig.store.calls.live.contains(CallA()));
    QCOMPARE(rig.store.calls.muted.contains(CallA()), unmute);
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsLiveTest::ControlRefusedUnknownCallDropsTheRow() {
    Rig rig;
    rig.InCall();
    FillCallA(rig);
    rig.Person(person::kMute, CallIdArgs(CallA()));
    rig.Refuse(rig.LastId(wire::kCallControl), QStringLiteral("unknown_call"));
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsEnded));
    QCOMPARE(rig.store.calls.error.callId, CallA());
    QVERIFY(!rig.store.calls.live.contains(CallA()));
    QVERIFY(rig.store.calls.terminal.contains(CallA()));
    QVERIFY(!CallAHasState(rig.store.calls));
    rig.Push(AliceIn(QStringLiteral("accepted")));
    QVERIFY(!rig.store.calls.live.contains(CallA()));
}

void CallsLiveTest::ControlRefusedForACallNotLiveGivesNoWords() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kMute, CallIdArgs(CallA()));
    const QString id = rig.LastId(wire::kCallControl);
    rig.Push(AliceIn(Ended()));
    rig.Refuse(id, QStringLiteral("internal"));
    QCOMPARE(rig.store.calls.error.count, kNoError);
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsLiveTest::StatsOfOtherSidesAreDropped() {
    Rig rig;
    rig.InCall();
    for (const QString& side : {QStringLiteral("cam"), QStringLiteral("vid")}) {
        rig.Frame(wire::kCallStreamEvent, {},
                  StatsBody(CallA(), {.side = side, .framesIn = kFrames, .framesOut = kFrames, .atMs = 0}));
    }
    QVERIFY(!rig.store.calls.streams.contains(CallA()));
    rig.Frame(wire::kCallStreamEvent, {},
              StatsBody(CallB(), {.side = QStringLiteral("mic"), .framesIn = 0, .framesOut = kFrames, .atMs = 0}));
    QVERIFY(rig.store.calls.streams.isEmpty());
    rig.Frame(wire::kCallStreamEvent, {},
              StatsBody(CallA(), {.side = QStringLiteral("spk"), .framesIn = kFrames, .framesOut = 0, .atMs = 0}));
    const em::CallStream stream = rig.store.calls.streams.value(CallA());
    QVERIFY(stream.spk.has_value());
    QVERIFY(!stream.mic.has_value());
    QCOMPARE(stream.spk.value_or(StreamSide{}).framesIn, kFrames);
}

void CallsLiveTest::StatsMoveNoView() {
    Rig rig;
    rig.InCall();
    int heard = 0;
    rig.dispatcher.SetListener([&heard](em::PartSet  , em::ViewSet  ) { ++heard; });
    rig.Frame(wire::kCallStreamEvent, {},
              StatsBody(CallA(), {.side = QStringLiteral("mic"), .framesIn = 0, .framesOut = kFrames, .atMs = 0}));
    QVERIFY(rig.store.calls.streams.value(CallA()).mic.has_value());
    QCOMPARE(heard, 0);
    em::Incoming in;
    in.body = StatsBody(CallA(), {.side = QStringLiteral("spk"), .framesIn = kFrames, .framesOut = 0, .atMs = 0});
    QVERIFY(!haoma::desktop::dispatcher_calls::OnCallStreamEvent(rig.store, in));
}

void CallsLiveTest::WarnLogsOnceWithNoReason() {
    const LogCapture capture;
    Rig rig;
    InLongCall(rig);
    const QString reason = QStringLiteral("reason-text-xyz");
    const QJsonObject warn{{QStringLiteral("call_id"), LongCall()},
                           {QStringLiteral("side"), QStringLiteral("vid")},
                           {QStringLiteral("type"), QStringLiteral("warn")},
                           {QStringLiteral("reason"), reason}};
    rig.Frame(wire::kCallStreamEvent, {}, warn);
    rig.Frame(wire::kCallStreamEvent, {}, warn);
    const QStringList warns = LogCapture::Lines(QtWarningMsg, QStringLiteral("streamer"));
    QCOMPARE(warns.size(), 1);
    QVERIFY(warns.first().contains(haoma::desktop::contacts::ShortId(LongCall())));
    QVERIFY(!warns.first().contains(LongCall()));
    QVERIFY(warns.first().contains(QStringLiteral("vid")));
    QVERIFY(LogCapture::Lines(QtWarningMsg, reason).isEmpty());
    QVERIFY(LogCapture::Lines(QtInfoMsg, reason).isEmpty());
    QCOMPARE(LogCapture::Lines(QtDebugMsg, reason).size(), 2);
    QJsonObject other = warn;
    other.insert(QStringLiteral("type"), QStringLiteral("error"));
    other.insert(QStringLiteral("reason"), QStringLiteral("other"));
    rig.Frame(wire::kCallStreamEvent, {}, other);
    QCOMPARE(LogCapture::Lines(QtWarningMsg, QStringLiteral("streamer")).size(), 2);
    other.insert(QStringLiteral("side"), QStringLiteral("odd-side-xyz"));
    rig.Frame(wire::kCallStreamEvent, {}, other);
    QVERIFY(LogCapture::Lines(QtWarningMsg, QStringLiteral("odd-side-xyz")).isEmpty());
    QCOMPARE(LogCapture::Lines(QtWarningMsg, QStringLiteral("streamer other")).size(), 1);
}

void CallsLiveTest::CameraOpenIsDebugOnly() {
    const LogCapture capture;
    Rig rig;
    rig.InCall();
    rig.Frame(wire::kCallStreamEvent, {},
              {{QStringLiteral("call_id"), CallA()},
               {QStringLiteral("side"), QStringLiteral("cam")},
               {QStringLiteral("type"), QStringLiteral("error")},
               {QStringLiteral("reason"), QStringLiteral("video_capture_open")}});
    QVERIFY(LogCapture::Lines(QtWarningMsg, QStringLiteral("streamer")).isEmpty());
    QCOMPARE(LogCapture::Lines(QtDebugMsg, QStringLiteral("video_capture_open")).size(), 1);
    QVERIFY(!rig.store.calls.warned.contains(CallA()));
}

void CallsLiveTest::TerminalPushDropsTheCallState() {
    Rig rig;
    rig.InCall();
    FillCallA(rig);
    QVERIFY(rig.store.calls.muted.contains(CallA()));
    QVERIFY(rig.store.calls.streams.contains(CallA()));
    QVERIFY(rig.store.calls.deadSince.contains(CallA()));
    QVERIFY(rig.store.calls.autoEnds.contains(CallA()));
    QVERIFY(rig.store.calls.warned.contains(CallA()));
    rig.Push(AliceIn(Ended()));
    QVERIFY(!CallAHasState(rig.store.calls));
}

void CallsLiveTest::UnknownCallRefusalDropsTheCallState() {
    Rig rig;
    rig.InCall();
    FillCallA(rig);
    QVERIFY(CallAHasState(rig.store.calls));
    rig.Person(person::kHangUp, CallIdArgs(CallA()));
    rig.Refuse(rig.LastId(wire::kRespondCall), QStringLiteral("unknown_call"));
    QVERIFY(!rig.store.calls.live.contains(CallA()));
    QVERIFY(!CallAHasState(rig.store.calls));
}

}  

QTEST_GUILESS_MAIN(calls_rig::CallsLiveTest)
#include "calls_live_test.moc"
