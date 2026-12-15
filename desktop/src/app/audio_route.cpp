
#include "src/app/audio_route.h"

#include <QJsonArray>
#include <QLatin1StringView>

#include <utility>

namespace haoma::desktop::audio_route {
namespace {

QJsonObject SideJson(const AudioSide& side) {
    return QJsonObject{{QLatin1StringView("id"), side.id},
                       {QLatin1StringView("volume"), side.volume},
                       {QLatin1StringView("mute"), side.mute}};
}

QJsonObject StreamJson(const StreamVolume& stream) {
    return QJsonObject{{QLatin1StringView("volume"), stream.volume}, {QLatin1StringView("mute"), stream.mute}};
}

QJsonArray LinesJson(const QList<AudioDevice>& devices) {
    QJsonArray lines;
    for (const AudioDevice& device : devices) {
        QJsonObject line{{QLatin1StringView("id"), device.id},
                         {QLatin1StringView("name"), device.name},
                         {QLatin1StringView("kind"), device.kind}};
        if (device.out.has_value()) {
            line.insert(QLatin1StringView("out"), SideJson(*device.out));
        }
        if (device.in.has_value()) {
            line.insert(QLatin1StringView("in"), SideJson(*device.in));
        }
        lines.append(line);
    }
    return lines;
}

QJsonArray CamerasJson(const QList<CameraLine>& cameras) {
    QJsonArray lines;
    for (const CameraLine& camera : cameras) {
        lines.append(QJsonObject{{QLatin1StringView("id"), camera.id}, {QLatin1StringView("name"), camera.name}});
    }
    return lines;
}

}  

QJsonObject SnapshotJson(const Snapshot& snapshot) {
    QJsonObject json{{QLatin1StringView("devices"), LinesJson(snapshot.devices)},
                     {QLatin1StringView("speaker"), snapshot.speaker},
                     {QLatin1StringView("mic"), snapshot.mic},
                     {QLatin1StringView("cameras"), CamerasJson(snapshot.cameras)},
                     {QLatin1StringView("camera"), snapshot.camera}};
    if (snapshot.spkStream.has_value()) {
        json.insert(QLatin1StringView("spk_stream"), StreamJson(*snapshot.spkStream));
    }
    if (snapshot.micStream.has_value()) {
        json.insert(QLatin1StringView("mic_stream"), StreamJson(*snapshot.micStream));
    }
    return json;
}

}  

namespace haoma::desktop {

AudioRoute::AudioRoute(Sink sink) {
    connect(this, &AudioRoute::Changed, this, std::move(sink), Qt::QueuedConnection);
}

}  
