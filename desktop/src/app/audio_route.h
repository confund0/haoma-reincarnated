
#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

#include "src/core/store_calls.h"

namespace haoma::desktop::audio_route {

struct Snapshot {
    QList<AudioDevice> devices;
    QString speaker;
    QString mic;
    std::optional<StreamVolume> spkStream;
    std::optional<StreamVolume> micStream;
    QList<CameraLine> cameras;
    QString camera;

    bool operator==(const Snapshot&) const = default;
};

[[nodiscard]] QJsonObject SnapshotJson(const Snapshot& snapshot);

}  

namespace haoma::desktop {

class AudioRoute : public QObject {
    Q_OBJECT

   public:
    using Sink = std::function<void(const QJsonObject& devices)>;

    static std::unique_ptr<AudioRoute> Start(Sink sink);

    ~AudioRoute() override = default;
    AudioRoute(const AudioRoute&) = delete;
    AudioRoute& operator=(const AudioRoute&) = delete;
    AudioRoute(AudioRoute&&) = delete;
    AudioRoute& operator=(AudioRoute&&) = delete;

    virtual void Move(const RouteWanted&  ) {}
    virtual void SetVolume(const VolumeWanted&  ) {}
    virtual void Meter(bool  ) {}
    [[nodiscard]] virtual AudioPeaks Peaks() const { return {}; }
    virtual void Stop() {}

   signals:
    void Changed(const QJsonObject& devices);

   protected:
    explicit AudioRoute(Sink sink);
};

}  
