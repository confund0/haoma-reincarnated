
#pragma once

#include <QByteArrayView>
#include <QList>
#include <QString>

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>

#include "src/app/audio_route.h"
#include "src/core/store_calls.h"

struct spa_pod;

namespace haoma::desktop::audio_route {

inline constexpr QLatin1StringView kClassSink{"Audio/Sink"};
inline constexpr QLatin1StringView kClassSource{"Audio/Source"};
inline constexpr QLatin1StringView kSpkNode{"haoma-spk"};
inline constexpr QLatin1StringView kMicNode{"haoma-mic"};
inline constexpr QLatin1StringView kClassCamera{"Video/Source"};
inline constexpr QLatin1StringView kCamNode{"haoma-cam"};

struct Node {
    QString mediaClass;
    QString name;
    QString description;
    QString nick;
    std::uint64_t serial = 0;
    std::optional<std::uint32_t> deviceId;
    std::optional<int> routeDevice;

    struct Props {
        double volume = 0;  
        bool mute = false;
        int channels = 1;  
    };
    std::optional<Props> props;
};

struct Link {
    std::uint32_t output = 0;
    std::uint32_t input = 0;
};

struct DeviceRoute {
    std::uint32_t index = 0;
    bool isOutput = false;  
    int device = 0;         
    double volume = 0;      
    bool mute = false;
};

struct Device {
    QString name;         
    QString description;  
    QString nick;          
    QString bus;           
    QString formFactor;    
    QList<DeviceRoute> routes;
};

struct Graph {
    std::map<std::uint32_t, Node> nodes;
    std::map<std::uint32_t, Link> links;
    std::map<std::uint32_t, Device> devices;
    QString defaultSink;
    QString defaultSource;
    std::optional<std::uint32_t> metadata;
};

struct Property {
    std::uint32_t subject = 0;
    const char* key = nullptr;
    const char* value = nullptr;
};

inline constexpr std::uint32_t kDefaultsSubject = 0;
inline constexpr std::string_view kDefaultSinkKey = "default.audio.sink";
inline constexpr std::string_view kDefaultSourceKey = "default.audio.source";

struct TargetWrite {
    std::uint32_t subject = 0;
    QString value;

    bool operator==(const TargetWrite&) const = default;
};

struct VolumeWrite {
    std::uint32_t subject = 0;
    int channels = 1;

    bool operator==(const VolumeWrite&) const = default;
};

enum class Way { Speaker, Mic, Camera };

[[nodiscard]] QString KindOf(const QString& bus, const QString& nodeName, bool hasOut, bool hasIn);
[[nodiscard]] std::optional<std::uint32_t> Newest(const Graph& graph, QLatin1StringView name);
[[nodiscard]] QString NameOf(const Node& node);
[[nodiscard]] QString DefaultName(QByteArrayView json);
[[nodiscard]] Snapshot BuildSnapshot(const Graph& graph);
[[nodiscard]] QList<TargetWrite> Moves(const Graph& graph, const RouteWanted& wanted);
[[nodiscard]] QList<VolumeWrite> VolumeWrites(const Graph& graph, const VolumeWanted& wanted);
bool RemoveGlobal(Graph& graph, std::uint32_t id);
bool SetDefault(Graph& graph, const Property& property, std::uint32_t anySubject);

struct ParsedProps {
    std::optional<double> volume;
    std::optional<bool> mute;
    std::optional<int> channels;
};
[[nodiscard]] ParsedProps ParseProps(const spa_pod* pod);

struct ParsedRoute {
    int index = 0;
    bool isOutput = false;
    int device = 0;
    ParsedProps props;
};
[[nodiscard]] std::optional<ParsedRoute> ParseRoute(const spa_pod* pod);

void TakeRoute(Device& device, const DeviceRoute& route);

}  
