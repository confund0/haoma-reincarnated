
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstdint>
#include <optional>

namespace haoma::desktop {

struct CallEntry {
    QString callId;
    QString chatId;
    QString peerId;
    QString direction;  
    QString status;     
    QStringList modalities;
    qint64 startedAt = 0;
    qint64 updatedAt = 0;
    qint64 endedAt = 0;
    QString failReason;

    bool operator==(const CallEntry&) const = default;
};

struct CallAsk {
    QString callId;  
    QString chatId;  
    QString action;
    bool automatic = false;

    bool operator==(const CallAsk&) const = default;
};

struct StreamSide {
    qint64 lastSampleMs = 0;
    qint64 framesOut = 0;
    qint64 prevFramesOut = 0;
    qint64 framesIn = 0;
    qint64 prevFramesIn = 0;
    double jitterMs = 0;
    bool hasPrev = false;

    bool operator==(const StreamSide&) const = default;
};

struct CallStream {
    std::optional<StreamSide> mic;
    std::optional<StreamSide> spk;

    bool operator==(const CallStream&) const = default;
};

struct CallError {
    QString callId;
    QString chatId;
    QString words;
    std::uint64_t count = 0;

    bool operator==(const CallError&) const = default;
};

struct HeldLock {
    QString verb;      
    QJsonObject args;  
    QSet<QString> waits;
    std::uint64_t serial = 0;

    bool operator==(const HeldLock&) const = default;
};

struct AudioSide {
    QString id;
    double volume = 0;
    bool mute = false;

    bool operator==(const AudioSide&) const = default;
};

struct AudioDevice {
    QString id;
    QString name;
    QString kind;
    std::optional<AudioSide> out;
    std::optional<AudioSide> in;

    bool operator==(const AudioDevice&) const = default;
};

struct CameraLine {
    QString id;
    QString name;

    bool operator==(const CameraLine&) const = default;
};

struct StreamVolume {
    double volume = 1;
    bool mute = false;

    bool operator==(const StreamVolume&) const = default;
};

struct RouteWanted {
    QString stream;
    QString device;

    bool operator==(const RouteWanted&) const = default;
};

struct VolumeWanted {
    QString stream;
    double volume = 1;

    bool operator==(const VolumeWanted&) const = default;
};

struct AudioDevices {
    QList<AudioDevice> devices;
    QString speaker;
    QString mic;
    std::optional<StreamVolume> spkStream;
    std::optional<StreamVolume> micStream;
    QList<CameraLine> cameras;
    QString camera;
    RouteWanted wanted;
    std::uint64_t moves = 0;
    qint64 wantedAtMs = 0;
    VolumeWanted volume;
    std::uint64_t volumes = 0;
    qint64 volumeAtMs = 0;

    bool operator==(const AudioDevices&) const = default;
};

struct AudioPeaks {
    float spk = -1;
    float mic = -1;

    bool operator==(const AudioPeaks&) const = default;
};

struct ClockSample {
    std::int64_t localNs = 0;
    std::int64_t senderPtsNs = 0;
    std::int64_t receivedNs = 0;

    bool operator==(const ClockSample&) const = default;
};

struct CallsPart {
    QMap<QString, CallEntry> live;
    QSet<QString> terminal;
    QSet<QString> endSent;
    QHash<QString, CallAsk> asks;
    HeldLock held;
    QSet<QString> muted;
    QSet<QString> videoMuted;
    QSet<QString> cameraFailed;
    QSet<QString> reopenFailed;
    QHash<QString, CallStream> streams;
    QHash<QString, qint64> deadSince;
    QStringList autoEnds;
    QHash<QString, QSet<QString>> warned;
    QHash<QString, QString> vidUnix;
    QHash<QString, QString> camUnix;
    QSet<QString> peerCameraOff;
    QHash<QString, ClockSample> clockSamples;
    QSet<QString> silenced;
    CallError error;
    QString statusWords;
    std::uint64_t statusCount = 0;
    AudioDevices route;
    bool showLevels = true;

    bool operator==(const CallsPart&) const = default;
};

}  
