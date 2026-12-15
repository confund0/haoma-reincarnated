
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <string_view>

#include "src/core/dispatcher_calls.h"
#include "test/calls_rig.h"

namespace calls_rig {
namespace {

QString VidName() { return QStringLiteral("haoma-vid-test-1"); }
QString OtherName() { return QStringLiteral("haoma-vid-test-2"); }
QString Vid() { return QStringLiteral("vid"); }
QString Cam() { return QStringLiteral("cam"); }
QString VideoMute() { return QStringLiteral("video_mute"); }
QString VideoUnmute() { return QStringLiteral("video_unmute"); }

struct RawOf {
    QString callId;
    QString side;
    QString name;
};

QJsonObject RawBody(const RawOf& raw) {
    return {{QStringLiteral("call_id"), raw.callId},
            {QStringLiteral("side"), raw.side},
            {QStringLiteral("raw_unix"), raw.name}};
}

em::Incoming RawIn(const RawOf& raw) {
    em::Incoming in;
    in.body = RawBody(raw);
    return in;
}

struct EventOf {
    QString callId;
    QString side;
    QString type;
};

em::Incoming EventIn(const EventOf& event) {
    em::Incoming in;
    in.body = {{QStringLiteral("call_id"), event.callId},
               {QStringLiteral("side"), event.side},
               {QStringLiteral("type"), event.type}};
    return in;
}

struct ReasonOf {
    QString callId;
    QString side;
    QString type;
    QString reason;
};

em::Incoming ReasonIn(const ReasonOf& event) {
    em::Incoming in = EventIn({.callId = event.callId, .side = event.side, .type = event.type});
    in.body.insert(QStringLiteral("reason"), event.reason);
    return in;
}

QString CamName() { return QStringLiteral("haoma-cam-test-1"); }
QString Error() { return QStringLiteral("error"); }
QString Warn() { return QStringLiteral("warn"); }
QString CaptureOpen() { return QStringLiteral("video_capture_open"); }
QString CaptureReopen() { return QStringLiteral("video_capture_reopen"); }
QString Accepted() { return QStringLiteral("accepted"); }

void PushVideo(Rig& rig, const QString& status) {
    QJsonObject call = CallJson(AliceIn(status));
    call.insert(QStringLiteral("modalities"), QJsonArray{QStringLiteral("audio"), QStringLiteral("video")});
    rig.Frame(wire::kCallStateChanged, {}, {{QStringLiteral("call"), call}});
}

void InVideoCall(Rig& rig) {
    rig.Messenger();
    PushVideo(rig, Accepted());
    rig.outbox.haoma.clear();
}

QJsonObject CallIdArgs(const QString& callId) { return {{QStringLiteral("call_id"), callId}}; }

QString LastAction(const Rig& rig) {
    const QList<QJsonObject> sent = rig.OutOf(wire::kCallControl);
    return sent.isEmpty() ? QString()
                          : sent.last().value(QStringLiteral("payload")).toObject().value(QStringLiteral("action")).toString();
}

void Controlled(Rig& rig, std::string_view action) {
    rig.Frame(wire::kCallControlled, rig.LastId(wire::kCallControl),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("action"), Word(action)}});
}

}  

class CallsVideoTest : public QObject {
    Q_OBJECT

   private slots:
    void RawTransportVidIsStored();
    void RawTransportOthersAreDropped();
    void CameraOffAndOnMoveTheSet();
    void CameraEventsOfOtherSidesAreDropped();
    void TerminalDropsTheVideoState();
    void PeerCallsMarkVideo();
    void CameraSendsTheInverse();
    void CameraLateSendsNothing();
    void ControlledMovesOnlyItsFlag();
    void LateVideoControlledIsDropped();
    void CaptureOpenErrorSetsCameraFailed();
    void CaptureReopenTurnsTheCameraOff();
    void CaptureOpenAfterCameraOnIsFailed();
    void CaptureReopenWhileOffStaysOff();
    void CaptureReopenBeforeTheReplyKeepsItOff();
    void CallStartedEndedDropsTheNames();
    void RefusedGoneDropsTheNames();
    void TerminalKeepsTheOtherCall();
    void RawTransportCamIsStoredOnce();
    void RawTransportBeforeTheFirstStateIsKept();
    void RawTransportOfAnEndedCallIsDropped();
    void CameraRefusedWords();
    void ClockSampleIsStoredQuietly();
    void ClockSampleOfACallNotLiveIsDropped();
};

namespace {

constexpr qint64 kLocalNs = 9'007'199'254'740'993;
constexpr qint64 kSenderPtsNs = 123'456'789'012;

QJsonObject ClockBody(const QString& callId) {
    return {{QStringLiteral("call_id"), callId},
            {QStringLiteral("local_ns"), kLocalNs},
            {QStringLiteral("sender_pts_ns"), kSenderPtsNs}};
}

}  

void CallsVideoTest::ClockSampleIsStoredQuietly() {
    Rig rig;
    rig.InCall();
    int heard = 0;
    rig.dispatcher.SetListener([&heard](em::PartSet parts, em::ViewSet  ) {
        heard += parts.Has(em::Part::Calls) ? 1 : 0;
    });
    rig.Frame(wire::kCallClockSample, {}, ClockBody(CallA()));
    const em::ClockSample sample = rig.store.calls.clockSamples.value(CallA());
    QCOMPARE(sample.localNs, kLocalNs);
    QCOMPARE(sample.senderPtsNs, kSenderPtsNs);
    QVERIFY(sample.receivedNs > 0);
    QCOMPARE(heard, 0);
}

void CallsVideoTest::ClockSampleOfACallNotLiveIsDropped() {
    Rig rig;
    rig.Messenger();
    rig.Frame(wire::kCallClockSample, {}, ClockBody(CallA()));
    QVERIFY(rig.store.calls.clockSamples.isEmpty());
    rig.InCall();
    rig.Frame(wire::kCallClockSample, {}, ClockBody(CallA()));
    QVERIFY(rig.store.calls.clockSamples.contains(CallA()));
    rig.Push(AliceIn(QStringLiteral("ended")));
    QVERIFY(rig.store.calls.clockSamples.isEmpty());
    rig.Frame(wire::kCallClockSample, {}, ClockBody(CallA()));
    QVERIFY(rig.store.calls.clockSamples.isEmpty());
}

void CallsVideoTest::CameraRefusedWords() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    rig.Refuse(rig.LastId(wire::kCallControl), QStringLiteral("internal"));
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsNoCameraOff));
    QVERIFY(rig.store.calls.live.contains(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    rig.Refuse(rig.LastId(wire::kCallControl), QStringLiteral("internal"));
    QCOMPARE(rig.store.calls.error.words, Word(calls::kWordsNoCameraOn));
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
}

void CallsVideoTest::RawTransportVidIsStored() {
    Rig rig;
    rig.InCall();
    int heard = 0;
    rig.dispatcher.SetListener([&heard](em::PartSet parts, em::ViewSet  ) {
        heard += parts.Has(em::Part::Calls) ? 1 : 0;
    });
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = VidName()}));
    QCOMPARE(rig.store.calls.vidUnix.value(CallA()), VidName());
    QCOMPARE(heard, 1);
}

void CallsVideoTest::RawTransportOthersAreDropped() {
    Rig rig;
    rig.InCall();
    rig.Frame(wire::kCallStreamRawTransport, {},
              RawBody({.callId = CallA(), .side = QStringLiteral("mic"), .name = VidName()}));
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = QString()}));
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = VidName()}));
    em::Incoming second;
    second.body = RawBody({.callId = CallA(), .side = Vid(), .name = OtherName()});
    QVERIFY(!haoma::desktop::dispatcher_calls::OnCallStreamRawTransport(rig.store, second));
    QCOMPARE(rig.store.calls.vidUnix.value(CallA()), VidName());
    rig.Push(AliceIn(QStringLiteral("ended")));
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = VidName()}));
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
}

void CallsVideoTest::CameraOffAndOnMoveTheSet() {
    Rig rig;
    rig.InCall();
    using haoma::desktop::dispatcher_calls::OnCallStreamEvent;
    QVERIFY(OnCallStreamEvent(rig.store, EventIn({.callId = CallA(), .side = Cam(), .type = VideoMute()})));
    QVERIFY(rig.store.calls.peerCameraOff.contains(CallA()));
    QVERIFY(!OnCallStreamEvent(rig.store, EventIn({.callId = CallA(), .side = Cam(), .type = VideoMute()})));
    QVERIFY(OnCallStreamEvent(rig.store, EventIn({.callId = CallA(), .side = Cam(), .type = VideoUnmute()})));
    QVERIFY(!rig.store.calls.peerCameraOff.contains(CallA()));
    QVERIFY(!OnCallStreamEvent(rig.store, EventIn({.callId = CallA(), .side = Cam(), .type = VideoUnmute()})));
}

void CallsVideoTest::CameraEventsOfOtherSidesAreDropped() {
    Rig rig;
    rig.InCall();
    using haoma::desktop::dispatcher_calls::OnCallStreamEvent;
    QVERIFY(!OnCallStreamEvent(rig.store, EventIn({.callId = CallA(), .side = Vid(), .type = VideoMute()})));
    QVERIFY(!OnCallStreamEvent(rig.store, EventIn({.callId = CallB(), .side = Cam(), .type = VideoMute()})));
    QVERIFY(rig.store.calls.peerCameraOff.isEmpty());
}

void CallsVideoTest::TerminalDropsTheVideoState() {
    Rig rig;
    InVideoCall(rig);
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = VidName()}));
    QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamEvent(
        rig.store, EventIn({.callId = CallA(), .side = Cam(), .type = VideoMute()})));
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Cam(), .name = CamName()}));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamEvent(
        rig.store, ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureOpen()})));
    QVERIFY(!rig.store.calls.camUnix.isEmpty());
    QVERIFY(!rig.store.calls.videoMuted.isEmpty());
    rig.Push(AliceIn(QStringLiteral("ended")));
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
    QVERIFY(rig.store.calls.peerCameraOff.isEmpty());
    QVERIFY(rig.store.calls.camUnix.isEmpty());
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
    QVERIFY(rig.store.calls.cameraFailed.isEmpty());
}

void CallsVideoTest::RawTransportBeforeTheFirstStateIsKept() {
    Rig rig;
    rig.Messenger();
    QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamRawTransport(
        rig.store, RawIn({.callId = CallA(), .side = Cam(), .name = CamName()})));
    QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamRawTransport(
        rig.store, RawIn({.callId = CallA(), .side = Vid(), .name = VidName()})));
    PushVideo(rig, QStringLiteral("ringing"));
    QVERIFY(rig.store.calls.live.contains(CallA()));
    QCOMPARE(rig.store.calls.camUnix.value(CallA()), CamName());
    QCOMPARE(rig.store.calls.vidUnix.value(CallA()), VidName());
}

void CallsVideoTest::RawTransportOfAnEndedCallIsDropped() {
    Rig rig;
    rig.Messenger();
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Cam(), .name = CamName()}));
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = VidName()}));
    rig.Push(AliceIn(QStringLiteral("failed")));
    QVERIFY(rig.store.calls.camUnix.isEmpty());
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
    using haoma::desktop::dispatcher_calls::OnCallStreamRawTransport;
    QVERIFY(!OnCallStreamRawTransport(rig.store, RawIn({.callId = CallA(), .side = Cam(), .name = CamName()})));
    QVERIFY(!OnCallStreamRawTransport(rig.store, RawIn({.callId = CallA(), .side = Vid(), .name = VidName()})));
    QVERIFY(rig.store.calls.camUnix.isEmpty());
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
}

void CallsVideoTest::CameraSendsTheInverse() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QCOMPARE(rig.OutOf(wire::kCallControl).size(), 1);
    QCOMPARE(LastAction(rig), Word(calls::kControlVideoMute));
    QCOMPARE(rig.OutOf(wire::kCallControl)
                 .last()
                 .value(QStringLiteral("payload"))
                 .toObject()
                 .value(QStringLiteral("call_id"))
                 .toString(),
             CallA());
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
    Controlled(rig, calls::kControlVideoMute);
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QCOMPARE(LastAction(rig), Word(calls::kControlVideoUnmute));
    Controlled(rig, calls::kControlVideoUnmute);
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
}

void CallsVideoTest::CameraLateSendsNothing() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallB()));
    PushVideo(rig, QStringLiteral("ringing"));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QVERIFY(rig.OutOf(wire::kCallControl).isEmpty());
    PushVideo(rig, Accepted());
    QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamEvent(
        rig.store, ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureOpen()})));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QVERIFY(rig.OutOf(wire::kCallControl).isEmpty());
}

void CallsVideoTest::ControlledMovesOnlyItsFlag() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kMute, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlMute);
    QVERIFY(rig.store.calls.muted.contains(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
    QVERIFY(rig.store.calls.muted.contains(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoUnmute);
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
    QVERIFY(rig.store.calls.muted.contains(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    rig.Person(person::kMute, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlUnmute);
    QVERIFY(rig.store.calls.muted.isEmpty());
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
}

void CallsVideoTest::LateVideoControlledIsDropped() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    rig.Push(AliceIn(QStringLiteral("ended")));
    Controlled(rig, calls::kControlVideoMute);
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
    QVERIFY(rig.store.calls.asks.isEmpty());
}

void CallsVideoTest::CaptureOpenErrorSetsCameraFailed() {
    Rig rig;
    InVideoCall(rig);
    using haoma::desktop::dispatcher_calls::OnCallStreamEvent;
    QVERIFY(!OnCallStreamEvent(rig.store,
                               ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = QStringLiteral("x")})));
    QVERIFY(!OnCallStreamEvent(rig.store,
                               ReasonIn({.callId = CallA(), .side = Cam(), .type = Warn(), .reason = CaptureOpen()})));
    QVERIFY(!OnCallStreamEvent(rig.store,
                               ReasonIn({.callId = CallA(), .side = Vid(), .type = Error(), .reason = CaptureOpen()})));
    QVERIFY(!OnCallStreamEvent(rig.store,
                               ReasonIn({.callId = CallB(), .side = Cam(), .type = Error(), .reason = CaptureOpen()})));
    QVERIFY(rig.store.calls.cameraFailed.isEmpty());
    QVERIFY(OnCallStreamEvent(rig.store,
                              ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureOpen()})));
    QVERIFY(rig.store.calls.cameraFailed.contains(CallA()));
    QVERIFY(!OnCallStreamEvent(rig.store,
                               ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureOpen()})));
}

void CallsVideoTest::CaptureReopenTurnsTheCameraOff() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoUnmute);
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
    using haoma::desktop::dispatcher_calls::OnCallStreamEvent;
    QVERIFY(OnCallStreamEvent(rig.store,
                              ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureReopen()})));
    QVERIFY(rig.store.calls.cameraFailed.isEmpty());
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
    QVERIFY(!OnCallStreamEvent(rig.store,
                               ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureReopen()})));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QCOMPARE(LastAction(rig), Word(calls::kControlVideoUnmute));
    Controlled(rig, calls::kControlVideoUnmute);
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
}

void CallsVideoTest::CaptureReopenBeforeTheReplyKeepsItOff() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QVERIFY(!haoma::desktop::dispatcher_calls::OnCallStreamEvent(
        rig.store, ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureReopen()})));
    Controlled(rig, calls::kControlVideoUnmute);
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    QCOMPARE(LastAction(rig), Word(calls::kControlVideoUnmute));
}

void CallsVideoTest::CallStartedEndedDropsTheNames() {
    Rig rig;
    rig.Messenger();
    rig.Person(person::kCall, {{QStringLiteral("chat_id"), Alice()}});
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Cam(), .name = CamName()}));
    QVERIFY(!rig.store.calls.camUnix.isEmpty());
    CallOf call = AliceIn(QStringLiteral("failed"));
    call.direction = Out();
    rig.Frame(wire::kCallStarted, rig.LastId(wire::kStartCall),
              {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("call"), CallJson(call)}});
    QVERIFY(rig.store.calls.live.isEmpty());
    QVERIFY(rig.store.calls.camUnix.isEmpty());
}

void CallsVideoTest::RefusedGoneDropsTheNames() {
    Rig rig;
    rig.Messenger();
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Cam(), .name = CamName()}));
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Vid(), .name = VidName()}));
    haoma::desktop::CallAsk ask;
    ask.callId = CallA();
    ask.action = Word(calls::kActionEnd);
    const QString requestId = QStringLiteral("r-end");
    rig.store.calls.asks.insert(requestId, ask);
    QVERIFY(calls::Refused(rig.store, {.requestId = requestId, .code = QStringLiteral("unknown_call")}));
    QVERIFY(rig.store.calls.camUnix.isEmpty());
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
    QVERIFY(rig.store.calls.terminal.contains(CallA()));
}

void CallsVideoTest::TerminalKeepsTheOtherCall() {
    Rig rig;
    InVideoCall(rig);
    rig.Push({.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .direction = In(), .status = QStringLiteral("ringing"),
              .failReason = {}});
    QVERIFY(rig.store.calls.live.contains(CallB()));
    for (const QString& callId : {CallA(), CallB()}) {
        rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = callId, .side = Cam(), .name = CamName()}));
        rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = callId, .side = Vid(), .name = VidName()}));
        QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamEvent(
            rig.store, ReasonIn({.callId = callId, .side = Cam(), .type = Error(), .reason = CaptureReopen()})));
    }
    rig.Push(AliceIn(QStringLiteral("ended")));
    QVERIFY(!rig.store.calls.camUnix.contains(CallA()));
    QCOMPARE(rig.store.calls.camUnix.value(CallB()), CamName());
    QCOMPARE(rig.store.calls.vidUnix.value(CallB()), VidName());
    QVERIFY(rig.store.calls.videoMuted.contains(CallB()));
}

void CallsVideoTest::CaptureOpenAfterCameraOnIsFailed() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoUnmute);
    QVERIFY(haoma::desktop::dispatcher_calls::OnCallStreamEvent(
        rig.store, ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureOpen()})));
    QVERIFY(rig.store.calls.cameraFailed.contains(CallA()));
    QVERIFY(rig.store.calls.videoMuted.isEmpty());
}

void CallsVideoTest::CaptureReopenWhileOffStaysOff() {
    Rig rig;
    InVideoCall(rig);
    rig.Person(person::kCamera, CallIdArgs(CallA()));
    Controlled(rig, calls::kControlVideoMute);
    QVERIFY(!haoma::desktop::dispatcher_calls::OnCallStreamEvent(
        rig.store, ReasonIn({.callId = CallA(), .side = Cam(), .type = Error(), .reason = CaptureReopen()})));
    QVERIFY(rig.store.calls.videoMuted.contains(CallA()));
    QVERIFY(rig.store.calls.cameraFailed.isEmpty());
}

void CallsVideoTest::RawTransportCamIsStoredOnce() {
    Rig rig;
    InVideoCall(rig);
    int heard = 0;
    rig.dispatcher.SetListener([&heard](em::PartSet parts, em::ViewSet  ) {
        heard += parts.Has(em::Part::Calls) ? 1 : 0;
    });
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Cam(), .name = CamName()}));
    QCOMPARE(rig.store.calls.camUnix.value(CallA()), CamName());
    QCOMPARE(heard, 1);
    QVERIFY(rig.store.calls.vidUnix.isEmpty());
    em::Incoming second;
    second.body = RawBody({.callId = CallA(), .side = Cam(), .name = OtherName()});
    QVERIFY(!haoma::desktop::dispatcher_calls::OnCallStreamRawTransport(rig.store, second));
    QCOMPARE(rig.store.calls.camUnix.value(CallA()), CamName());
    rig.Push(AliceIn(QStringLiteral("ended")));
    rig.Frame(wire::kCallStreamRawTransport, {}, RawBody({.callId = CallA(), .side = Cam(), .name = CamName()}));
    QVERIFY(rig.store.calls.camUnix.isEmpty());
}

void CallsVideoTest::PeerCallsMarkVideo() {
    em::CallsPart part;
    em::CallEntry audio;
    audio.callId = CallA();
    audio.chatId = Alice();
    audio.peerId = AlicePeer();
    audio.status = QStringLiteral("ringing");
    audio.modalities = {QStringLiteral("audio")};
    audio.startedAt = kStartedAt;
    part.live.insert(audio.callId, audio);
    QVERIFY(!calls::PeerCalls(part).value(AlicePeer()).video);
    em::CallEntry video = audio;
    video.callId = CallB();
    video.modalities = {QStringLiteral("audio"), QStringLiteral("video")};
    video.startedAt = kRetiredAt;
    part.live.insert(video.callId, video);
    QVERIFY(calls::PeerCalls(part).value(AlicePeer()).video);
    QCOMPARE(calls::PeerCalls(part).value(AlicePeer()).callId, CallB());
}

}  

QTEST_GUILESS_MAIN(calls_rig::CallsVideoTest)
#include "calls_video_test.moc"
