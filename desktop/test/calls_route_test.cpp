
#include "test/calls_rig.h"

#include "src/app/audio_route.h"

namespace calls_rig {

namespace ar = haoma::desktop::audio_route;
using em::AudioDevice;
using em::AudioSide;
using em::StreamVolume;

namespace {

constexpr QLatin1StringView kSpeakerId{"alsa_output.pci-a"};
constexpr QLatin1StringView kMicId{"alsa_input.pci-a"};
constexpr QLatin1StringView kBudsId{"bluez_output.AA_BB.1"};
constexpr QLatin1StringView kBudsMicId{"bluez_input.AA_BB.0"};
constexpr QLatin1StringView kCamId{"v4l2_input.pci-0000_00_14.0-usb-0_5_1.0"};
constexpr QLatin1StringView kUsbCamId{"v4l2_input.pci-0000_00_14.0-usb-0_2_1.0"};
constexpr qint64 kT0 = 1'000'000;
constexpr double kSpeakerVolume = 0.4;
constexpr double kMicVolume = 0.03;
constexpr double kHalf = 0.5;
constexpr double kEighth = 0.125;
constexpr double kPastTheCap = 9;
constexpr double kFloatError = 1e-5;

ar::Snapshot Snapshot() {
    return {.devices = {AudioDevice{.id = QStringLiteral("alsa_card.pci-a"),
                                    .name = QStringLiteral("Built-in Audio"),
                                    .kind = Word(calls::kKindSpeaker),
                                    .out = AudioSide{.id = QString(kSpeakerId), .volume = kSpeakerVolume, .mute = false},
                                    .in = AudioSide{.id = QString(kMicId), .volume = kMicVolume, .mute = false}},
                        AudioDevice{.id = QStringLiteral("bluez_card.AA_BB"),
                                    .name = QStringLiteral("Buds"),
                                    .kind = Word(calls::kKindBluetooth),
                                    .out = AudioSide{.id = QString(kBudsId), .volume = 1, .mute = false},
                                    .in = AudioSide{.id = QString(kBudsMicId), .volume = 1, .mute = false}}},
            .speaker = QString(kSpeakerId),
            .mic = QString(kMicId),
            .spkStream = StreamVolume{.volume = 1, .mute = false},
            .micStream = StreamVolume{.volume = 1, .mute = false},
            .cameras = {em::CameraLine{.id = QString(kCamId), .name = QStringLiteral("Integrated Camera")},
                        em::CameraLine{.id = QString(kUsbCamId), .name = QStringLiteral("USB Camera")}},
            .camera = QString(kCamId)};
}

QJsonObject RouteArgs(std::string_view stream, const QString& device) {
    return {{QStringLiteral("stream"), Word(stream)}, {QStringLiteral("device"), device}};
}

QJsonObject VolumeArgs(std::string_view stream, double volume) {
    return {{QStringLiteral("stream"), Word(stream)}, {QStringLiteral("volume"), volume}};
}

void VerifyEmptied(const em::AudioDevices& route, std::uint64_t moves, std::uint64_t volumes) {
    QVERIFY(route.devices.isEmpty());
    QVERIFY(route.speaker.isEmpty());
    QVERIFY(route.mic.isEmpty());
    QVERIFY(!route.spkStream.has_value());
    QVERIFY(!route.micStream.has_value());
    QVERIFY(route.cameras.isEmpty());
    QVERIFY(route.camera.isEmpty());
    QVERIFY(route.wanted == em::RouteWanted{});
    QCOMPARE(route.moves, moves);
    QCOMPARE(route.volumes, volumes);
}

enum class Drop { StatePush, EndRefused, ControlRefused };

}  

class CallsRouteTest : public QObject {
    Q_OBJECT

   private slots:
    void DevicesFillThePart();
    void SameDevicesChangeNothing();
    void DevicesDroppedWithNoAcceptedCall();
    void ListsEmptyWhenTheLastAcceptedCallGoes_data();
    void ListsEmptyWhenTheLastAcceptedCallGoes();
    void ListsStayWhileAnotherCallIsAccepted();
    void ForgetEmptiesTheRouteKeepsTheCounts();
    void RouteMovesTheCount();
    void RouteGuards_data();
    void RouteGuards();
    void VolumeMovesTheCount();
    void VolumeClamped();
    void VolumeGuards_data();
    void VolumeGuards();
    void LevelsKeptUntilQuit();
    void RouteLandedOnce();
    void RouteNotSeenOnce();
    void VolumeLandedOnce();
    void SystemMuted_data();
    void SystemMuted();
};

void CallsRouteTest::DevicesFillThePart() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    const em::AudioDevices& route = rig.store.calls.route;
    const ar::Snapshot expected = Snapshot();
    QCOMPARE(route.devices, expected.devices);
    QCOMPARE(route.speaker, expected.speaker);
    QCOMPARE(route.mic, expected.mic);
    QCOMPARE(route.spkStream, expected.spkStream);
    QCOMPARE(route.micStream, expected.micStream);
    QCOMPARE(route.cameras, expected.cameras);
    QCOMPARE(route.camera, expected.camera);
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void CallsRouteTest::SameDevicesChangeNothing() {
    Rig rig;
    rig.InCall();
    const QJsonObject json = ar::SnapshotJson(Snapshot());
    QVERIFY(calls::TakeDevices(rig.store, json, kT0));
    QVERIFY(!calls::TakeDevices(rig.store, json, kT0));
}

void CallsRouteTest::DevicesDroppedWithNoAcceptedCall() {
    Rig rig;
    rig.Messenger();
    rig.Push(AliceIn(QStringLiteral("ringing")));
    QVERIFY(!calls::TakeDevices(rig.store, ar::SnapshotJson(Snapshot()), kT0));
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    VerifyEmptied(rig.store.calls.route, 0, 0);
}

void CallsRouteTest::ListsEmptyWhenTheLastAcceptedCallGoes_data() {
    QTest::addColumn<int>("drop");
    QTest::newRow("ended push") << static_cast<int>(Drop::StatePush);
    QTest::newRow("end refused unknown_call") << static_cast<int>(Drop::EndRefused);
    QTest::newRow("mute refused unknown_call") << static_cast<int>(Drop::ControlRefused);
}

void CallsRouteTest::ListsEmptyWhenTheLastAcceptedCallGoes() {
    QFETCH(int, drop);
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    rig.Person(person::kRoute, RouteArgs(calls::kRouteSpk, QString(kBudsId)));
    rig.Person(person::kAudioVolume, VolumeArgs(calls::kRouteMic, kHalf));
    QCOMPARE(rig.store.calls.route.moves, std::uint64_t{1});
    QCOMPARE(rig.store.calls.route.volumes, std::uint64_t{1});
    const QString unknown = QStringLiteral("unknown_call");
    switch (static_cast<Drop>(drop)) {
        case Drop::StatePush:
            rig.Push(AliceIn(QStringLiteral("ended")));
            break;
        case Drop::EndRefused:
            rig.Person(person::kHangUp, {{QStringLiteral("call_id"), CallA()}});
            rig.Refuse(rig.LastId(wire::kRespondCall), unknown);
            break;
        case Drop::ControlRefused:
            rig.Person(person::kMute, {{QStringLiteral("call_id"), CallA()}});
            rig.Refuse(rig.LastId(wire::kCallControl), unknown);
            break;
    }
    QVERIFY(rig.store.calls.live.isEmpty());
    VerifyEmptied(rig.store.calls.route, 1, 1);
}

void CallsRouteTest::ListsStayWhileAnotherCallIsAccepted() {
    Rig rig;
    rig.InCall();
    rig.Push({.callId = CallB(), .chatId = Bob(), .peerId = BobPeer(), .direction = Out(),
              .status = QStringLiteral("accepted"), .failReason = {}});
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    rig.Push(AliceIn(QStringLiteral("ended")));
    QCOMPARE(rig.store.calls.route.devices, Snapshot().devices);
}

void CallsRouteTest::ForgetEmptiesTheRouteKeepsTheCounts() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    rig.Person(person::kRoute, RouteArgs(calls::kRouteSpk, QString(kBudsId)));
    rig.Person(person::kAudioVolume, VolumeArgs(calls::kRouteSpk, kHalf));
    rig.System(system_events::kKeeperGone);
    QVERIFY(rig.store.calls.live.isEmpty());
    VerifyEmptied(rig.store.calls.route, 1, 1);
}

void CallsRouteTest::RouteMovesTheCount() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    rig.Person(person::kRoute, RouteArgs(calls::kRouteSpk, QString(kBudsId)));
    QVERIFY((rig.store.calls.route.wanted ==
             em::RouteWanted{.stream = Word(calls::kRouteSpk), .device = QString(kBudsId)}));
    QCOMPARE(rig.store.calls.route.moves, std::uint64_t{1});
    rig.Person(person::kRoute, RouteArgs(calls::kRouteMic, QString(kBudsMicId)));
    QVERIFY((rig.store.calls.route.wanted ==
             em::RouteWanted{.stream = Word(calls::kRouteMic), .device = QString(kBudsMicId)}));
    QCOMPARE(rig.store.calls.route.moves, std::uint64_t{2});
    rig.Person(person::kRoute, RouteArgs(calls::kRouteMic, QString(kMicId)));
    QCOMPARE(rig.store.calls.route.moves, std::uint64_t{2});
    rig.Person(person::kRoute, RouteArgs(calls::kRouteCam, QString(kUsbCamId)));
    QVERIFY((rig.store.calls.route.wanted ==
             em::RouteWanted{.stream = Word(calls::kRouteCam), .device = QString(kUsbCamId)}));
    QCOMPARE(rig.store.calls.route.moves, std::uint64_t{3});
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void CallsRouteTest::RouteGuards_data() {
    QTest::addColumn<bool>("accepted");
    QTest::addColumn<QString>("stream");
    QTest::addColumn<QString>("device");
    QTest::newRow("no accepted call") << false << Word(calls::kRouteSpk) << QString(kBudsId);
    QTest::newRow("wrong stream") << true << QStringLiteral("screen") << QString(kBudsId);
    QTest::newRow("unknown device") << true << Word(calls::kRouteSpk) << QStringLiteral("gone");
    QTest::newRow("a mic for spk") << true << Word(calls::kRouteSpk) << QString(kBudsMicId);
    QTest::newRow("a speaker for mic") << true << Word(calls::kRouteMic) << QString(kBudsId);
    QTest::newRow("the current speaker") << true << Word(calls::kRouteSpk) << QString(kSpeakerId);
    QTest::newRow("unknown camera") << true << Word(calls::kRouteCam) << QStringLiteral("gone");
    QTest::newRow("a mic for cam") << true << Word(calls::kRouteCam) << QString(kMicId);
    QTest::newRow("a camera for mic") << true << Word(calls::kRouteMic) << QString(kUsbCamId);
    QTest::newRow("the current camera") << true << Word(calls::kRouteCam) << QString(kCamId);
}

void CallsRouteTest::RouteGuards() {
    QFETCH(bool, accepted);
    QFETCH(QString, stream);
    QFETCH(QString, device);
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    if (!accepted) {
        rig.store.calls.live[CallA()].status = QStringLiteral("ringing");
    }
    rig.Person(person::kRoute, {{QStringLiteral("stream"), stream}, {QStringLiteral("device"), device}});
    QCOMPARE(rig.store.calls.route.moves, std::uint64_t{0});
    QVERIFY(rig.store.calls.route.wanted == em::RouteWanted{});
}

void CallsRouteTest::VolumeMovesTheCount() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    rig.Person(person::kAudioVolume, VolumeArgs(calls::kRouteSpk, kEighth));
    QVERIFY((rig.store.calls.route.volume == em::VolumeWanted{.stream = Word(calls::kRouteSpk), .volume = kEighth}));
    QCOMPARE(rig.store.calls.route.volumes, std::uint64_t{1});
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void CallsRouteTest::VolumeClamped() {
    Rig rig;
    rig.InCall();
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(Snapshot()));
    rig.Person(person::kAudioVolume, VolumeArgs(calls::kRouteMic, kPastTheCap));
    QCOMPARE(rig.store.calls.route.volume.volume, calls::kMaxVolume);
    rig.Person(person::kAudioVolume, VolumeArgs(calls::kRouteMic, -1));
    QCOMPARE(rig.store.calls.route.volume.volume, 0.0);
    QCOMPARE(rig.store.calls.route.volumes, std::uint64_t{2});
}

void CallsRouteTest::VolumeGuards_data() {
    QTest::addColumn<bool>("accepted");
    QTest::addColumn<bool>("listed");
    QTest::addColumn<QString>("stream");
    QTest::addColumn<QJsonValue>("volume");
    QTest::newRow("no accepted call") << false << true << Word(calls::kRouteSpk) << QJsonValue(kHalf);
    QTest::newRow("wrong stream") << true << true << QStringLiteral("cam") << QJsonValue(kHalf);
    QTest::newRow("stream not listed") << true << false << Word(calls::kRouteSpk) << QJsonValue(kHalf);
    QTest::newRow("no number") << true << true << Word(calls::kRouteSpk) << QJsonValue(QStringLiteral("half"));
    QTest::newRow("the same volume") << true << true << Word(calls::kRouteSpk) << QJsonValue(1.0);
}

void CallsRouteTest::VolumeGuards() {
    QFETCH(bool, accepted);
    QFETCH(bool, listed);
    QFETCH(QString, stream);
    QFETCH(QJsonValue, volume);
    Rig rig;
    rig.InCall();
    ar::Snapshot snapshot = Snapshot();
    if (!listed) {
        snapshot.spkStream.reset();
    }
    rig.System(system_events::kAudioDevices, ar::SnapshotJson(snapshot));
    if (!accepted) {
        rig.store.calls.live[CallA()].status = QStringLiteral("ringing");
    }
    rig.Person(person::kAudioVolume, {{QStringLiteral("stream"), stream}, {QStringLiteral("volume"), volume}});
    QCOMPARE(rig.store.calls.route.volumes, std::uint64_t{0});
}

void CallsRouteTest::LevelsKeptUntilQuit() {
    Rig rig;
    rig.InCall();
    rig.Person(person::kSoundLevels, {{QStringLiteral("show"), true}});
    QVERIFY(rig.store.calls.showLevels);
    rig.Push(AliceIn(QStringLiteral("ended")));
    QVERIFY(rig.store.calls.showLevels);
    rig.System(system_events::kKeeperGone);
    QVERIFY(rig.store.calls.showLevels);
    rig.Person(person::kSoundLevels, {{QStringLiteral("show"), false}});
    QVERIFY(!rig.store.calls.showLevels);
}

void CallsRouteTest::RouteLandedOnce() {
    Rig rig;
    rig.InCall();
    QVERIFY(calls::TakeDevices(rig.store, ar::SnapshotJson(Snapshot()), kT0));
    QVERIFY(calls::AskRoute(rig.store, RouteArgs(calls::kRouteSpk, QString(kBudsId)), kT0));
    ar::Snapshot moved = Snapshot();
    moved.speaker = QString(kBudsId);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^route landed: spk on Buds after 120 ms$")));
    QVERIFY(calls::TakeDevices(rig.store, ar::SnapshotJson(moved), kT0 + 120));
    QCOMPARE(rig.store.calls.route.wantedAtMs, qint64{0});
    QVERIFY(!calls::Tick(rig.store, kT0 + calls::kReadBackMs + 1));
    QVERIFY(calls::AskRoute(rig.store, RouteArgs(calls::kRouteCam, QString(kUsbCamId)), kT0));
    moved.camera = QString(kUsbCamId);
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("^route landed: cam on USB Camera after 120 ms$")));
    QVERIFY(calls::TakeDevices(rig.store, ar::SnapshotJson(moved), kT0 + 120));
    QCOMPARE(rig.store.calls.route.wantedAtMs, qint64{0});
}

void CallsRouteTest::RouteNotSeenOnce() {
    Rig rig;
    rig.InCall();
    QVERIFY(calls::TakeDevices(rig.store, ar::SnapshotJson(Snapshot()), kT0));
    QVERIFY(calls::AskRoute(rig.store, RouteArgs(calls::kRouteSpk, QString(kBudsId)), kT0));
    QVERIFY(!calls::Tick(rig.store, kT0 + calls::kReadBackMs));
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^route not seen after 2000 ms: spk to Buds$")));
    QVERIFY(calls::Tick(rig.store, kT0 + calls::kReadBackMs + 1));
    QVERIFY(!calls::Tick(rig.store, kT0 + (2 * calls::kReadBackMs)));
}

void CallsRouteTest::VolumeLandedOnce() {
    Rig rig;
    rig.InCall();
    QVERIFY(calls::TakeDevices(rig.store, ar::SnapshotJson(Snapshot()), kT0));
    QVERIFY(calls::AskVolume(rig.store, VolumeArgs(calls::kRouteMic, kEighth), kT0));
    ar::Snapshot set = Snapshot();
    if (!set.micStream.has_value()) {
        QFAIL("Snapshot() has no micStream");
    }
    set.micStream->volume = static_cast<double>(static_cast<float>(kEighth)) + kFloatError;
    QTest::ignoreMessage(QtDebugMsg, QRegularExpression(QStringLiteral("^volume landed: mic at 0.125 after 40 ms$")));
    QVERIFY(calls::TakeDevices(rig.store, ar::SnapshotJson(set), kT0 + 40));
    QCOMPARE(rig.store.calls.route.volumeAtMs, qint64{0});
}

void CallsRouteTest::SystemMuted_data() {
    QTest::addColumn<bool>("sideMute");
    QTest::addColumn<bool>("streamMute");
    QTest::addColumn<bool>("muted");
    QTest::newRow("none") << false << false << false;
    QTest::newRow("the device") << true << false << true;
    QTest::newRow("haoma's stream") << false << true << true;
}

void CallsRouteTest::SystemMuted() {
    QFETCH(bool, sideMute);
    QFETCH(bool, streamMute);
    QFETCH(bool, muted);
    ar::Snapshot snapshot = Snapshot();
    std::optional<AudioSide>& in = snapshot.devices.first().in;
    if (!in.has_value()) {
        QFAIL("Snapshot()'s first line has no in side");
    }
    if (!snapshot.micStream.has_value()) {
        QFAIL("Snapshot() has no micStream");
    }
    in->mute = sideMute;
    snapshot.micStream->mute = streamMute;
    em::AudioDevices route;
    route.devices = snapshot.devices;
    route.speaker = snapshot.speaker;
    route.mic = snapshot.mic;
    route.spkStream = snapshot.spkStream;
    route.micStream = snapshot.micStream;
    QCOMPARE(calls::SystemMuted(route, Word(calls::kRouteMic)), muted);
    QVERIFY(!calls::SystemMuted(route, Word(calls::kRouteSpk)));
}

}  

QTEST_GUILESS_MAIN(calls_rig::CallsRouteTest)
#include "calls_route_test.moc"
