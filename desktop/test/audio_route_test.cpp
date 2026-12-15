
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include <QLatin1StringView>

#include <optional>

#include "src/app/audio_route.h"
#include "src/core/store_calls.h"

namespace {

namespace ar = haoma::desktop::audio_route;
using haoma::desktop::AudioDevice;
using haoma::desktop::AudioSide;
using haoma::desktop::StreamVolume;

constexpr double kCardAOutVolume = 0.5;
constexpr double kCardAInVolume = 0.2;
constexpr double kUsbOutVolume = 0.3;
constexpr double kSpkStreamVolume = 0.8;
constexpr double kMicStreamVolume = 0.6;

}  

class AudioRouteTest : public QObject {
    Q_OBJECT

   private slots:
    void SnapshotJsonShape();
};

void AudioRouteTest::SnapshotJsonShape() {
    ar::Snapshot snapshot;
    snapshot.devices.append(AudioDevice{.id = QStringLiteral("card-a"),
                                        .name = QStringLiteral("sof-hda-dsp"),
                                        .kind = QStringLiteral("speaker"),
                                        .out = AudioSide{.id = QStringLiteral("sink-a"), .volume = kCardAOutVolume, .mute = false},
                                        .in = AudioSide{.id = QStringLiteral("source-a"), .volume = kCardAInVolume, .mute = true}});
    snapshot.devices.append(
        AudioDevice{.id = QStringLiteral("usb-out"), .name = QStringLiteral("AB13X USB Audio"),
                   .kind = QStringLiteral("headphones"),
                   .out = AudioSide{.id = QStringLiteral("usb-sink"), .volume = kUsbOutVolume, .mute = false},
                   .in = std::nullopt});
    snapshot.speaker = QStringLiteral("sink-a");
    snapshot.mic = QStringLiteral("source-a");
    snapshot.spkStream = StreamVolume{.volume = kSpkStreamVolume, .mute = false};
    snapshot.micStream = StreamVolume{.volume = kMicStreamVolume, .mute = true};

    QJsonObject json = ar::SnapshotJson(snapshot);
    QCOMPARE(json.value(QLatin1StringView("speaker")).toString(), QStringLiteral("sink-a"));
    QCOMPARE(json.value(QLatin1StringView("mic")).toString(), QStringLiteral("source-a"));
    const QJsonArray devices = json.value(QLatin1StringView("devices")).toArray();
    QCOMPARE(devices.size(), 2);
    const QJsonObject first = devices.first().toObject();
    QCOMPARE(first.value(QLatin1StringView("id")).toString(), QStringLiteral("card-a"));
    QCOMPARE(first.value(QLatin1StringView("name")).toString(), QStringLiteral("sof-hda-dsp"));
    QCOMPARE(first.value(QLatin1StringView("kind")).toString(), QStringLiteral("speaker"));
    const QJsonObject out = first.value(QLatin1StringView("out")).toObject();
    QCOMPARE(out.value(QLatin1StringView("id")).toString(), QStringLiteral("sink-a"));
    QCOMPARE(out.value(QLatin1StringView("volume")).toDouble(), kCardAOutVolume);
    QVERIFY(first.value(QLatin1StringView("in")).toObject().value(QLatin1StringView("mute")).toBool());

    const QJsonObject second = devices.at(1).toObject();
    QVERIFY(!second.contains(QLatin1StringView("in")));
    QVERIFY(second.contains(QLatin1StringView("out")));

    QVERIFY(json.contains(QLatin1StringView("spk_stream")));
    QVERIFY(json.contains(QLatin1StringView("mic_stream")));
    QCOMPARE(json.value(QLatin1StringView("spk_stream")).toObject().value(QLatin1StringView("volume")).toDouble(),
             kSpkStreamVolume);

    snapshot.cameras.append({.id = QStringLiteral("v4l2-a"), .name = QStringLiteral("Integrated Camera")});
    snapshot.camera = QStringLiteral("v4l2-a");
    json = ar::SnapshotJson(snapshot);
    const QJsonArray cameras = json.value(QLatin1StringView("cameras")).toArray();
    QCOMPARE(cameras.size(), 1);
    QCOMPARE(cameras.first().toObject().value(QLatin1StringView("id")).toString(), QStringLiteral("v4l2-a"));
    QCOMPARE(cameras.first().toObject().value(QLatin1StringView("name")).toString(),
             QStringLiteral("Integrated Camera"));
    QCOMPARE(json.value(QLatin1StringView("camera")).toString(), QStringLiteral("v4l2-a"));

    ar::Snapshot none;
    const QJsonObject noneJson = ar::SnapshotJson(none);
    QVERIFY(!noneJson.contains(QLatin1StringView("spk_stream")));
    QVERIFY(!noneJson.contains(QLatin1StringView("mic_stream")));
}

QTEST_GUILESS_MAIN(AudioRouteTest)
#include "audio_route_test.moc"
