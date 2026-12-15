
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include <QLatin1StringView>

#include <spa/param/props.h>
#include <spa/param/route.h>
#include <spa/pod/builder.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "src/app/audio_route_pw.h"
#include "src/core/calls.h"

namespace {

namespace ar = haoma::desktop::audio_route;
namespace calls = haoma::desktop::calls;
using haoma::desktop::AudioDevice;
using haoma::desktop::RouteWanted;
using haoma::desktop::VolumeWanted;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

constexpr std::size_t kPodBufferBytes = 1024;
using PodBuffer = std::array<std::uint8_t, kPodBufferBytes>;

spa_pod_builder Builder(PodBuffer& buffer) {
    spa_pod_builder builder{};
    spa_pod_builder_init(&builder, buffer.data(), static_cast<std::uint32_t>(buffer.size()));
    return builder;
}

const spa_pod* AddProps(spa_pod_builder* builder, std::uint32_t id, std::optional<bool> mute,
                        const std::vector<float>& volumes) {
    spa_pod_frame frame{};
    spa_pod_builder_push_object(builder, &frame, SPA_TYPE_OBJECT_Props, id);
    if (mute.has_value()) {
        spa_pod_builder_prop(builder, SPA_PROP_mute, 0);
        spa_pod_builder_bool(builder, *mute);
    }
    spa_pod_builder_prop(builder, SPA_PROP_channelVolumes, 0);
    spa_pod_builder_array(builder, static_cast<std::uint32_t>(sizeof(float)), SPA_TYPE_Float,
                          static_cast<std::uint32_t>(volumes.size()), volumes.data());
    return static_cast<const spa_pod*>(spa_pod_builder_pop(builder, &frame));
}

constexpr std::uint32_t kBuiltinDevice = 50;
constexpr std::uint32_t kBuiltinSink = 44;
constexpr std::uint32_t kBuiltinSource = 45;
constexpr std::uint32_t kUsbDevice = 76;
constexpr std::uint32_t kUsbSink = 75;
constexpr std::uint32_t kUsbSource = 92;
constexpr std::uint32_t kSpk = 79;
constexpr std::uint32_t kMic = 96;
constexpr std::uint64_t kBuiltinSinkSerial = 1814;
constexpr std::uint64_t kBuiltinSourceSerial = 1815;
constexpr std::uint64_t kUsbSinkSerial = 1843;
constexpr std::uint64_t kUsbSourceSerial = 1844;
constexpr std::uint64_t kSpkSerial = 1856;
constexpr std::uint64_t kMicSerial = 1862;
constexpr int kBuiltinSinkRouteDevice = 8;
constexpr int kBuiltinSourceRouteDevice = 7;
constexpr int kUsbSinkRouteDevice = 4;
constexpr int kUsbSourceRouteDevice = 0;

constexpr double kBuiltinMicVolume = 0.029790;
constexpr double kBuiltinSpkVolume = 0.388376;
constexpr double kUsbMicVolume = 0.021952;
constexpr double kUsbSpkVolume = 0.103793;
constexpr float kBuiltinSpkVolumeF = 0.388376F;
constexpr float kBuiltinMicVolumeF = 0.029790F;
constexpr double kSame = 1e-6;

constexpr double kHalfVolume = 0.5;
constexpr float kHalfVolumeF = 0.5F;
constexpr double kVirtualSinkVolume = 0.7;

constexpr std::uint32_t kLinkSpkToUsbSink = 95;
constexpr std::uint32_t kLinkUsbSourceToMic = 106;
constexpr std::uint32_t kLinkBuiltinSourceToMic = 123;

constexpr std::uint64_t kBtSinkSerial = 9001;
constexpr std::uint64_t kBtSourceSerial = 9002;

constexpr int kOtherRouteDevice = 9;
constexpr double kSysMuteMicVolume = 0.03;
constexpr double kSysMuteSpkVolume = 0.39;

constexpr QLatin1StringView kBuiltinSinkName{
    "alsa_output.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.stereo-fallback"};
constexpr QLatin1StringView kBuiltinSourceName{
    "alsa_input.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.stereo-fallback"};
constexpr QLatin1StringView kUsbSinkName{
    "alsa_output.usb-EP105-136D-240408_AB13X_USB_Audio_20210726905926-00.analog-stereo"};
constexpr QLatin1StringView kUsbSourceName{
    "alsa_input.usb-EP105-136D-240408_AB13X_USB_Audio_20210726905926-00.analog-stereo"};
constexpr QLatin1StringView kBuiltinCardName{"alsa_card.pci-0000_00_1f.3-platform-skl_hda_dsp_generic"};
constexpr QLatin1StringView kBuiltinCardDesc{"sof-hda-dsp"};
constexpr QLatin1StringView kUsbCardName{"alsa_card.usb-EP105-136D-240408_AB13X_USB_Audio_20210726905926-00"};
constexpr QLatin1StringView kUsbCardDesc{"AB13X USB Audio"};

ar::Node HardwareNode(QLatin1StringView mediaClass, QLatin1StringView name, std::uint64_t serial,
                      std::uint32_t deviceId, int routeDevice, double propsVolume, bool propsMute) {
    return {.mediaClass = QString(mediaClass),
            .name = QString(name),
            .description = {},
            .nick = {},
            .serial = serial,
            .deviceId = deviceId,
            .routeDevice = routeDevice,
            .props = ar::Node::Props{.volume = propsVolume, .mute = propsMute, .channels = 2}};
}

ar::DeviceRoute RouteOf(std::uint32_t index, bool isOutput, int device, double volume, bool mute) {
    return {.index = index, .isOutput = isOutput, .device = device, .volume = volume, .mute = mute};
}

ar::Device BuiltinDevice() {
    return {.name = QString(kBuiltinCardName),
            .description = QString(kBuiltinCardDesc),
            .nick = {},
            .bus = QStringLiteral("pci"),
            .formFactor = {},
            .routes = {RouteOf(0,  false, kBuiltinSourceRouteDevice, kBuiltinMicVolume,  true),
                      RouteOf(2,  true, kBuiltinSinkRouteDevice, kBuiltinSpkVolume,  false)}};
}

ar::Device UsbDevice() {
    return {.name = QString(kUsbCardName),
            .description = QString(kUsbCardDesc),
            .nick = {},
            .bus = QStringLiteral("usb"),
            .formFactor = {},
            .routes = {RouteOf(0,  false, kUsbSourceRouteDevice, kUsbMicVolume,  false),
                      RouteOf(2,  true, kUsbSinkRouteDevice, kUsbSpkVolume,  false)}};
}

ar::Graph DumpGraph() {
    ar::Graph graph;
    graph.devices[kBuiltinDevice] = BuiltinDevice();
    graph.devices[kUsbDevice] = UsbDevice();
    graph.nodes[kBuiltinSink] =
        HardwareNode(ar::kClassSink, kBuiltinSinkName, kBuiltinSinkSerial, kBuiltinDevice, kBuiltinSinkRouteDevice,
                    kBuiltinSpkVolume,  false);
    graph.nodes[kBuiltinSource] = HardwareNode(ar::kClassSource, kBuiltinSourceName, kBuiltinSourceSerial,
                                               kBuiltinDevice, kBuiltinSourceRouteDevice, kBuiltinMicVolume,
                                                false);
    graph.nodes[kUsbSink] = HardwareNode(ar::kClassSink, kUsbSinkName, kUsbSinkSerial, kUsbDevice,
                                         kUsbSinkRouteDevice, kUsbSpkVolume,  false);
    graph.nodes[kUsbSource] = HardwareNode(ar::kClassSource, kUsbSourceName, kUsbSourceSerial, kUsbDevice,
                                           kUsbSourceRouteDevice, kUsbMicVolume,  false);
    graph.nodes[kSpk] = {.mediaClass = QStringLiteral("Stream/Output/Audio"),
                        .name = QString(ar::kSpkNode),
                        .description = {},
                        .nick = {},
                        .serial = kSpkSerial,
                        .deviceId = std::nullopt,
                        .routeDevice = std::nullopt,
                        .props = ar::Node::Props{.volume = 1.0, .mute = false, .channels = 1}};
    graph.nodes[kMic] = {.mediaClass = QStringLiteral("Stream/Input/Audio"),
                        .name = QString(ar::kMicNode),
                        .description = {},
                        .nick = {},
                        .serial = kMicSerial,
                        .deviceId = std::nullopt,
                        .routeDevice = std::nullopt,
                        .props = ar::Node::Props{.volume = 1.0, .mute = false, .channels = 1}};
    return graph;
}

constexpr std::uint32_t kCamera = 130;
constexpr std::uint32_t kUsbCamera = 131;
constexpr std::uint32_t kScreencast = 132;
constexpr std::uint32_t kCam = 133;
constexpr std::uint32_t kCameraDevice = 128;
constexpr std::uint32_t kUsbCameraDevice = 129;
constexpr std::uint32_t kLinkCameraToCam = 134;
constexpr std::uint64_t kCameraSerial = 1901;
constexpr std::uint64_t kUsbCameraSerial = 1902;
constexpr std::uint64_t kScreencastSerial = 1903;
constexpr std::uint64_t kCamSerial = 1904;
constexpr QLatin1StringView kCameraName{"v4l2_input.pci-0000_00_14.0-usb-0_5_1.0"};
constexpr QLatin1StringView kUsbCameraName{"v4l2_input.pci-0000_00_14.0-usb-0_2_1.0"};

ar::Node VideoNode(QLatin1StringView name, std::uint64_t serial, std::optional<std::uint32_t> deviceId,
                   QLatin1StringView description) {
    return {.mediaClass = QString(ar::kClassCamera),
            .name = QString(name),
            .description = QString(description),
            .nick = {},
            .serial = serial,
            .deviceId = deviceId,
            .routeDevice = std::nullopt,
            .props = std::nullopt};
}

ar::Graph CameraGraph() {
    ar::Graph graph = DumpGraph();
    graph.nodes[kCamera] =
        VideoNode(kCameraName, kCameraSerial, kCameraDevice, QLatin1StringView("Integrated Camera"));
    graph.nodes[kUsbCamera] =
        VideoNode(kUsbCameraName, kUsbCameraSerial, kUsbCameraDevice, QLatin1StringView("USB Camera"));
    graph.nodes[kScreencast] = VideoNode(QLatin1StringView("xdg-desktop-portal-screencast"), kScreencastSerial,
                                         std::nullopt, QLatin1StringView("Screen"));
    graph.nodes[kCam] = {.mediaClass = QStringLiteral("Stream/Input/Video"),
                        .name = QString(ar::kCamNode),
                        .description = {},
                        .nick = {},
                        .serial = kCamSerial,
                        .deviceId = std::nullopt,
                        .routeDevice = std::nullopt,
                        .props = std::nullopt};
    graph.links[kLinkCameraToCam] = {.output = kCamera, .input = kCam};
    return graph;
}

const AudioDevice* FindLine(const ar::Snapshot& snapshot, const QString& id) {
    for (const auto& device : snapshot.devices) {
        if (device.id == id) {
            return &device;
        }
    }
    return nullptr;
}

}  

class AudioRoutePwTest : public QObject {
    Q_OBJECT

   private slots:
    void DumpGroupingTwoLines();
    void RouteOverProps();
    void NoDeviceOwnLine();
    void SecondSinkOfADeviceOwnLine();
    void CurrentSpeakerAndMicFromLinks();
    void CurrentFallsBackToDefaults();
    void StreamsFromNewestNode();
    void NoStreamsWithoutProps();
    void BluetoothKindAndHiddenName();
    void MovesEveryStreamNodeOfTheSide();
    void MovesNone_data();
    void MovesNone();
    void CamerasWithADeviceOnly();
    void MovesTheCamStream();
    void VolumeWritesBothStreamNodes();
    void VolumeWritesNoneForAnotherStream();
    void RemoveGlobalDropsNodeLinkDevice();
    void RemoveGlobalOfMetadataClearsDefaults();
    void SetDefaultSetsAndClearsAKey();
    void SetDefaultSkipsOtherSubjectsAndKeys();
    void SetDefaultNullKeyClearsSubjectZero();
    void SetDefaultClearAllWithAnySubject();
    void PropsPodParses();
    void PropsPodWithoutMuteLeavesItUnset();
    void RoutePodParses();
    void RoutePodWithoutDeviceIsNone();
    void TakeRouteReplacesTheChangedRoute();
};

void AudioRoutePwTest::DumpGroupingTwoLines() {
    const ar::Snapshot snapshot = ar::BuildSnapshot(DumpGraph());
    QCOMPARE(snapshot.devices.size(), 2);
    const AudioDevice& first = snapshot.devices.at(0);
    QCOMPARE(first.id, QString(kBuiltinCardName));
    QCOMPARE(first.name, QString(kBuiltinCardDesc));
    QCOMPARE(first.kind, Word(calls::kKindSpeaker));
    QVERIFY(first.out.has_value());
    QVERIFY(first.in.has_value());
    const AudioDevice& second = snapshot.devices.at(1);
    QCOMPARE(second.id, QString(kUsbCardName));
    QCOMPARE(second.name, QString(kUsbCardDesc));
    QCOMPARE(second.kind, Word(calls::kKindHeadset));
    QVERIFY(second.out.has_value());
    QVERIFY(second.in.has_value());
}

void AudioRoutePwTest::RouteOverProps() {
    const ar::Snapshot snapshot = ar::BuildSnapshot(DumpGraph());
    const AudioDevice* line = FindLine(snapshot, QString(kBuiltinCardName));
    if (line == nullptr) {
        QFAIL("no line for the built-in card");
    }
    if (!line->in.has_value()) {
        QFAIL("the built-in card's line has no in side");
    }
    QVERIFY(line->in->mute);
    QCOMPARE(line->in->volume, kBuiltinMicVolume);
    QCOMPARE(line->in->id, QString(kBuiltinSourceName));
    if (!line->out.has_value()) {
        QFAIL("the built-in card's line has no out side");
    }
    QVERIFY(!line->out->mute);
    QCOMPARE(line->out->volume, kBuiltinSpkVolume);
}

void AudioRoutePwTest::NoDeviceOwnLine() {
    ar::Graph graph = DumpGraph();
    constexpr std::uint32_t kVirtual = 999;
    constexpr std::uint64_t kVirtualSerial = 5000;
    graph.nodes[kVirtual] = {.mediaClass = QString(ar::kClassSink),
                            .name = QStringLiteral("virtual-sink"),
                            .description = QStringLiteral("Virtual Sink"),
                            .nick = {},
                            .serial = kVirtualSerial,
                            .deviceId = std::nullopt,
                            .routeDevice = std::nullopt,
                            .props = ar::Node::Props{.volume = kVirtualSinkVolume, .mute = true, .channels = 2}};
    const ar::Snapshot snapshot = ar::BuildSnapshot(graph);
    const AudioDevice* line = FindLine(snapshot, QStringLiteral("virtual-sink"));
    if (line == nullptr) {
        QFAIL("no line for the virtual sink");
    }
    QCOMPARE(line->name, QStringLiteral("Virtual Sink"));
    QCOMPARE(line->kind, Word(calls::kKindSpeaker));
    if (!line->out.has_value()) {
        QFAIL("the virtual sink's line has no out side");
    }
    QVERIFY(!line->in.has_value());
    QVERIFY(line->out->mute);
    QCOMPARE(line->out->volume, kVirtualSinkVolume);
}

void AudioRoutePwTest::SecondSinkOfADeviceOwnLine() {
    ar::Graph graph = DumpGraph();
    constexpr std::uint32_t kSecondSink = 998;
    constexpr std::uint64_t kSecondSinkSerial = 5001;
    graph.nodes[kSecondSink] = HardwareNode(ar::kClassSink, QLatin1StringView("builtin-second-sink"),
                                            kSecondSinkSerial, kBuiltinDevice, kBuiltinSinkRouteDevice,
                                            kHalfVolume, false);
    const ar::Snapshot snapshot = ar::BuildSnapshot(graph);
    QCOMPARE(snapshot.devices.size(), 3);
    const AudioDevice* line = FindLine(snapshot, QStringLiteral("builtin-second-sink"));
    if (line == nullptr) {
        QFAIL("no line for the second sink");
    }
    if (!line->out.has_value()) {
        QFAIL("the second sink's line has no out side");
    }
    QVERIFY(!line->in.has_value());
    QCOMPARE(line->kind, Word(calls::kKindSpeaker));
}

void AudioRoutePwTest::CurrentSpeakerAndMicFromLinks() {
    ar::Graph graph = DumpGraph();
    graph.links[kLinkSpkToUsbSink] = {.output = kSpk, .input = kUsbSink};
    graph.links[kLinkUsbSourceToMic] = {.output = kUsbSource, .input = kMic};
    const ar::Snapshot snapshot = ar::BuildSnapshot(graph);
    QCOMPARE(snapshot.speaker, QString(kUsbSinkName));
    QCOMPARE(snapshot.mic, QString(kUsbSourceName));

    ar::Graph moved = graph;
    moved.links.erase(kLinkUsbSourceToMic);
    moved.links[kLinkBuiltinSourceToMic] = {.output = kBuiltinSource, .input = kMic};
    const ar::Snapshot movedSnapshot = ar::BuildSnapshot(moved);
    QCOMPARE(movedSnapshot.speaker, QString(kUsbSinkName));
    QCOMPARE(movedSnapshot.mic, QString(kBuiltinSourceName));
}

void AudioRoutePwTest::CurrentFallsBackToDefaults() {
    ar::Graph graph = DumpGraph();
    graph.defaultSink = QString(kBuiltinSinkName);
    graph.defaultSource = QString(kBuiltinSourceName);
    const ar::Snapshot snapshot = ar::BuildSnapshot(graph);
    QCOMPARE(snapshot.speaker, QString(kBuiltinSinkName));
    QCOMPARE(snapshot.mic, QString(kBuiltinSourceName));
}

void AudioRoutePwTest::StreamsFromNewestNode() {
    const ar::Snapshot snapshot = ar::BuildSnapshot(DumpGraph());
    if (!snapshot.spkStream.has_value()) {
        QFAIL("the snapshot has no spkStream");
    }
    QCOMPARE(snapshot.spkStream->volume, 1.0);
    QVERIFY(!snapshot.spkStream->mute);
    if (!snapshot.micStream.has_value()) {
        QFAIL("the snapshot has no micStream");
    }
    QCOMPARE(snapshot.micStream->volume, 1.0);
}

void AudioRoutePwTest::NoStreamsWithoutProps() {
    ar::Graph graph = DumpGraph();
    graph.nodes.erase(kSpk);
    graph.nodes[kMic].props.reset();
    const ar::Snapshot snapshot = ar::BuildSnapshot(graph);
    QVERIFY(!snapshot.spkStream.has_value());
    QVERIFY(!snapshot.micStream.has_value());
}

void AudioRoutePwTest::BluetoothKindAndHiddenName() {
    ar::Graph graph;
    constexpr std::uint32_t kBtDevice = 200;
    constexpr std::uint32_t kBtSink = 201;
    constexpr std::uint32_t kBtSource = 202;
    constexpr QLatin1StringView kBtSinkName{"bluez_output.AA_BB_CC_DD_EE_FF.1"};
    constexpr QLatin1StringView kBtSourceName{"bluez_input.AA_BB_CC_DD_EE_FF.0"};
    graph.devices[kBtDevice] = {.name = QStringLiteral("bluez_card.AA_BB_CC_DD_EE_FF"),
                               .description = {},  
                               .nick = {},
                               .bus = QStringLiteral("bluetooth"),
                               .formFactor = {},
                               .routes = {}};
    graph.nodes[kBtSink] = HardwareNode(ar::kClassSink, kBtSinkName, kBtSinkSerial, kBtDevice, 0, kHalfVolume, false);
    graph.nodes[kBtSource] =
        HardwareNode(ar::kClassSource, kBtSourceName, kBtSourceSerial, kBtDevice, 0, kHalfVolume, false);
    const ar::Snapshot snapshot = ar::BuildSnapshot(graph);
    const AudioDevice* line = FindLine(snapshot, QStringLiteral("bluez_card.AA_BB_CC_DD_EE_FF"));
    QVERIFY(line != nullptr);
    QCOMPARE(line->kind, Word(calls::kKindBluetooth));
    QVERIFY(!line->name.contains(QStringLiteral("AA_BB_CC_DD_EE_FF")));
    QCOMPARE(line->name, QStringLiteral("Bluetooth device"));
}

void AudioRoutePwTest::MovesEveryStreamNodeOfTheSide() {
    const ar::Graph graph = DumpGraph();
    const QList<ar::TargetWrite> spkWrites =
        ar::Moves(graph, {.stream = Word(calls::kRouteSpk), .device = QString(kUsbSinkName)});
    QCOMPARE(spkWrites, (QList<ar::TargetWrite>{{.subject = kSpk, .value = QString::number(kUsbSinkSerial)}}));
    const QList<ar::TargetWrite> micWrites =
        ar::Moves(graph, {.stream = Word(calls::kRouteMic), .device = QString(kUsbSourceName)});
    QCOMPARE(micWrites, (QList<ar::TargetWrite>{{.subject = kMic, .value = QString::number(kUsbSourceSerial)}}));
}

void AudioRoutePwTest::MovesNone_data() {
    QTest::addColumn<QString>("stream");
    QTest::addColumn<QString>("device");
    QTest::newRow("no such device") << Word(calls::kRouteSpk) << QStringLiteral("gone");
    QTest::newRow("a mic for spk") << Word(calls::kRouteSpk) << QString(kUsbSourceName);
    QTest::newRow("unknown stream") << QStringLiteral("screen") << QString(kUsbSinkName);
    QTest::newRow("a mic for cam") << Word(calls::kRouteCam) << QString(kUsbSourceName);
    QTest::newRow("a camera for mic") << Word(calls::kRouteMic) << QString(kUsbCameraName);
}

void AudioRoutePwTest::MovesNone() {
    QFETCH(QString, stream);
    QFETCH(QString, device);
    QVERIFY(ar::Moves(CameraGraph(), RouteWanted{.stream = stream, .device = device}).isEmpty());
}

void AudioRoutePwTest::CamerasWithADeviceOnly() {
    const ar::Snapshot snapshot = ar::BuildSnapshot(CameraGraph());
    QCOMPARE(snapshot.cameras,
             (QList<haoma::desktop::CameraLine>{{.id = QString(kCameraName), .name = QStringLiteral("Integrated Camera")},
                                                {.id = QString(kUsbCameraName), .name = QStringLiteral("USB Camera")}}));
    QCOMPARE(snapshot.camera, QString(kCameraName));
    QCOMPARE(snapshot.devices, ar::BuildSnapshot(DumpGraph()).devices);
    ar::Graph unlinked = CameraGraph();
    unlinked.links.erase(kLinkCameraToCam);
    QVERIFY(ar::BuildSnapshot(unlinked).camera.isEmpty());
}

void AudioRoutePwTest::MovesTheCamStream() {
    const QList<ar::TargetWrite> writes =
        ar::Moves(CameraGraph(), {.stream = Word(calls::kRouteCam), .device = QString(kUsbCameraName)});
    QCOMPARE(writes, (QList<ar::TargetWrite>{{.subject = kCam, .value = QString::number(kUsbCameraSerial)}}));
}

void AudioRoutePwTest::VolumeWritesBothStreamNodes() {
    const ar::Graph graph = DumpGraph();
    const QList<ar::VolumeWrite> spkWrites = ar::VolumeWrites(graph, {.stream = Word(calls::kRouteSpk), .volume = kHalfVolume});
    QCOMPARE(spkWrites, (QList<ar::VolumeWrite>{{.subject = kSpk, .channels = 1}}));
    const QList<ar::VolumeWrite> micWrites = ar::VolumeWrites(graph, {.stream = Word(calls::kRouteMic), .volume = kHalfVolume});
    QCOMPARE(micWrites, (QList<ar::VolumeWrite>{{.subject = kMic, .channels = 1}}));
}

void AudioRoutePwTest::VolumeWritesNoneForAnotherStream() {
    QVERIFY(ar::VolumeWrites(DumpGraph(), {.stream = QStringLiteral("cam"), .volume = kHalfVolume}).isEmpty());
}

void AudioRoutePwTest::RemoveGlobalDropsNodeLinkDevice() {
    ar::Graph graph = DumpGraph();
    graph.links[kLinkSpkToUsbSink] = {.output = kSpk, .input = kUsbSink};
    QVERIFY(ar::RemoveGlobal(graph, kUsbSink));
    QVERIFY(!graph.nodes.contains(kUsbSink));
    QVERIFY(ar::RemoveGlobal(graph, kLinkSpkToUsbSink));
    QVERIFY(graph.links.empty());
    QVERIFY(ar::RemoveGlobal(graph, kUsbDevice));
    QVERIFY(!graph.devices.contains(kUsbDevice));
    QVERIFY(!ar::RemoveGlobal(graph, 123456));
}

void AudioRoutePwTest::RemoveGlobalOfMetadataClearsDefaults() {
    ar::Graph graph = DumpGraph();
    constexpr std::uint32_t kMetadata = 40;
    graph.metadata = kMetadata;
    graph.defaultSink = QString(kBuiltinSinkName);
    graph.defaultSource = QString(kBuiltinSourceName);
    QVERIFY(ar::RemoveGlobal(graph, kMetadata));
    QVERIFY(graph.defaultSink.isEmpty());
    QVERIFY(graph.defaultSource.isEmpty());
    QVERIFY(!graph.metadata.has_value());
    QCOMPARE(graph.nodes.size(), DumpGraph().nodes.size());
}

void AudioRoutePwTest::SetDefaultSetsAndClearsAKey() {
    constexpr const char* kSinkKey = "default.audio.sink";
    constexpr const char* kSourceKey = "default.audio.source";
    constexpr const char* kSinkJson = R"({"name": "alsa_output.pci-b"})";
    constexpr const char* kSourceJson = R"({"name": "alsa_input.pci-b"})";
    constexpr std::uint32_t kAnySubject = 0xFFFFFFFF;
    ar::Graph graph;
    QVERIFY(ar::SetDefault(graph, {.subject = 0, .key = kSinkKey, .value = kSinkJson}, kAnySubject));
    QCOMPARE(graph.defaultSink, QStringLiteral("alsa_output.pci-b"));
    QVERIFY(ar::SetDefault(graph, {.subject = 0, .key = kSourceKey, .value = kSourceJson}, kAnySubject));
    QCOMPARE(graph.defaultSource, QStringLiteral("alsa_input.pci-b"));
    QVERIFY(ar::SetDefault(graph, {.subject = 0, .key = kSinkKey, .value = nullptr}, kAnySubject));
    QVERIFY(graph.defaultSink.isEmpty());
    QCOMPARE(graph.defaultSource, QStringLiteral("alsa_input.pci-b"));
}

void AudioRoutePwTest::SetDefaultSkipsOtherSubjectsAndKeys() {
    constexpr const char* kSinkKey = "default.audio.sink";
    constexpr const char* kSinkJson = R"({"name": "alsa_output.pci-b"})";
    constexpr std::uint32_t kAnySubject = 0xFFFFFFFF;
    constexpr std::uint32_t kOtherSubject = 5;
    ar::Graph graph;
    graph.defaultSink = QStringLiteral("alsa_output.pci-a");
    graph.defaultSource = QStringLiteral("alsa_input.pci-a");
    QVERIFY(!ar::SetDefault(graph, {.subject = kOtherSubject, .key = kSinkKey, .value = kSinkJson}, kAnySubject));
    QVERIFY(!ar::SetDefault(graph, {.subject = kOtherSubject, .key = nullptr, .value = nullptr}, kAnySubject));
    QVERIFY(!ar::SetDefault(graph, {.subject = 0, .key = "target.object", .value = kSinkJson}, kAnySubject));
    QCOMPARE(graph.defaultSink, QStringLiteral("alsa_output.pci-a"));
    QCOMPARE(graph.defaultSource, QStringLiteral("alsa_input.pci-a"));
}

void AudioRoutePwTest::SetDefaultNullKeyClearsSubjectZero() {
    constexpr std::uint32_t kAnySubject = 0xFFFFFFFF;
    ar::Graph graph;
    graph.defaultSink = QStringLiteral("alsa_output.pci-a");
    graph.defaultSource = QStringLiteral("alsa_input.pci-a");
    QVERIFY(ar::SetDefault(graph, {.subject = 0, .key = nullptr, .value = nullptr}, kAnySubject));
    QVERIFY(graph.defaultSink.isEmpty());
    QVERIFY(graph.defaultSource.isEmpty());
}

void AudioRoutePwTest::SetDefaultClearAllWithAnySubject() {
    constexpr const char* kSinkKey = "default.audio.sink";
    constexpr const char* kSinkJson = R"({"name": "alsa_output.pci-b"})";
    constexpr std::uint32_t kAnySubject = 0xFFFFFFFF;
    ar::Graph graph;
    graph.defaultSink = QStringLiteral("alsa_output.pci-a");
    QVERIFY(!ar::SetDefault(graph, {.subject = kAnySubject, .key = kSinkKey, .value = kSinkJson}, kAnySubject));
    QCOMPARE(graph.defaultSink, QStringLiteral("alsa_output.pci-a"));
    QVERIFY(ar::SetDefault(graph, {.subject = kAnySubject, .key = nullptr, .value = nullptr}, kAnySubject));
    QVERIFY(graph.defaultSink.isEmpty());
}

void AudioRoutePwTest::PropsPodParses() {
    PodBuffer buffer{};
    spa_pod_builder builder = Builder(buffer);
    const spa_pod* pod = AddProps(&builder, SPA_PARAM_Props, false, {kBuiltinSpkVolumeF, kBuiltinSpkVolumeF});
    const ar::ParsedProps parsed = ar::ParseProps(pod);
    QCOMPARE(parsed.mute, std::optional<bool>(false));
    QCOMPARE(parsed.channels, std::optional<int>(2));
    if (!parsed.volume.has_value()) {
        QFAIL("ParseProps found no volume");
    }
    QVERIFY(qAbs(*parsed.volume - kBuiltinSpkVolume) < kSame);
}

void AudioRoutePwTest::PropsPodWithoutMuteLeavesItUnset() {
    PodBuffer buffer{};
    spa_pod_builder builder = Builder(buffer);
    const spa_pod* pod = AddProps(&builder, SPA_PARAM_Props, std::nullopt, {kHalfVolumeF});
    const ar::ParsedProps parsed = ar::ParseProps(pod);
    QVERIFY(!parsed.mute.has_value());
    QCOMPARE(parsed.channels, std::optional<int>(1));
    QVERIFY(!ar::ParseProps(nullptr).volume.has_value());
}

void AudioRoutePwTest::RoutePodParses() {
    PodBuffer buffer{};
    spa_pod_builder builder = Builder(buffer);
    spa_pod_frame frame{};
    spa_pod_builder_push_object(&builder, &frame, SPA_TYPE_OBJECT_ParamRoute, SPA_PARAM_Route);
    spa_pod_builder_prop(&builder, SPA_PARAM_ROUTE_index, 0);
    spa_pod_builder_int(&builder, 0);
    spa_pod_builder_prop(&builder, SPA_PARAM_ROUTE_direction, 0);
    spa_pod_builder_id(&builder, SPA_DIRECTION_INPUT);
    spa_pod_builder_prop(&builder, SPA_PARAM_ROUTE_device, 0);
    spa_pod_builder_int(&builder, kBuiltinSourceRouteDevice);
    spa_pod_builder_prop(&builder, SPA_PARAM_ROUTE_props, 0);
    AddProps(&builder, SPA_PARAM_Route, true, {kBuiltinMicVolumeF, kBuiltinMicVolumeF});
    const auto* pod = static_cast<const spa_pod*>(spa_pod_builder_pop(&builder, &frame));
    const std::optional<ar::ParsedRoute> route = ar::ParseRoute(pod);
    if (!route.has_value()) {
        QFAIL("ParseRoute found no route");
    }
    QCOMPARE(route->index, 0);
    QVERIFY(!route->isOutput);
    QCOMPARE(route->device, kBuiltinSourceRouteDevice);
    QCOMPARE(route->props.mute, std::optional<bool>(true));
    QVERIFY(qAbs(route->props.volume.value_or(0) - kBuiltinMicVolume) < kSame);
    QVERIFY(!ar::ParseRoute(nullptr).has_value());
}

void AudioRoutePwTest::TakeRouteReplacesTheChangedRoute() {
    ar::Device device;
    ar::TakeRoute(device,
                 {.index = 0, .isOutput = false, .device = kBuiltinSourceRouteDevice, .volume = kSysMuteMicVolume, .mute = false});
    ar::TakeRoute(device,
                 {.index = 2, .isOutput = true, .device = kBuiltinSinkRouteDevice, .volume = kSysMuteSpkVolume, .mute = false});
    ar::TakeRoute(device,
                 {.index = 0, .isOutput = false, .device = kBuiltinSourceRouteDevice, .volume = kSysMuteMicVolume, .mute = true});
    QCOMPARE(device.routes.size(), 2);
    QVERIFY(device.routes[0].mute);
    QVERIFY(!device.routes[0].isOutput);
    QVERIFY(device.routes[1].isOutput);
    ar::TakeRoute(device, {.index = 1, .isOutput = false, .device = kOtherRouteDevice, .volume = 1, .mute = false});
    QCOMPARE(device.routes.size(), 3);
}

void AudioRoutePwTest::RoutePodWithoutDeviceIsNone() {
    PodBuffer buffer{};
    spa_pod_builder builder = Builder(buffer);
    spa_pod_frame frame{};
    spa_pod_builder_push_object(&builder, &frame, SPA_TYPE_OBJECT_ParamRoute, SPA_PARAM_Route);
    spa_pod_builder_prop(&builder, SPA_PARAM_ROUTE_index, 0);
    spa_pod_builder_int(&builder, 2);
    spa_pod_builder_prop(&builder, SPA_PARAM_ROUTE_direction, 0);
    spa_pod_builder_id(&builder, SPA_DIRECTION_OUTPUT);
    const auto* pod = static_cast<const spa_pod*>(spa_pod_builder_pop(&builder, &frame));
    QVERIFY(!ar::ParseRoute(pod).has_value());
}

QTEST_GUILESS_MAIN(AudioRoutePwTest)
#include "audio_route_pw_test.moc"
