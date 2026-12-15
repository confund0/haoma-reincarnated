
#include "src/app/audio_route_pw.h"

#include <spa/param/props.h>
#include <spa/param/route.h>
#include <spa/pod/iter.h>
#include <spa/utils/defs.h>

#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1StringView>

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "src/core/calls.h"

namespace haoma::desktop::audio_route {
namespace {

constexpr QLatin1StringView kBluetoothPrefix{"bluez_"};
constexpr QLatin1StringView kUsb{"usb"};
constexpr QLatin1StringView kBusBluetooth{"bluetooth"};
constexpr QLatin1StringView kBusUsb{"usb"};
constexpr QLatin1StringView kBluetoothName{"Bluetooth device"};

QString Q(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

AudioSide SideOf(const Graph& graph, const Node& node, bool isOutput) {
    AudioSide side{.id = node.name};
    if (node.deviceId && node.routeDevice) {
        const auto deviceIt = graph.devices.find(*node.deviceId);
        if (deviceIt != graph.devices.end()) {
            for (const DeviceRoute& route : deviceIt->second.routes) {
                if (route.device == *node.routeDevice && route.isOutput == isOutput) {
                    side.volume = route.volume;
                    side.mute = route.mute;
                    return side;
                }
            }
        }
    }
    if (node.props) {
        side.volume = node.props->volume;
        side.mute = node.props->mute;
    }
    return side;
}

QString NameIfClass(const Graph& graph, std::uint32_t id, QLatin1StringView mediaClass) {
    const auto found = graph.nodes.find(id);
    return found != graph.nodes.end() && found->second.mediaClass == mediaClass ? found->second.name : QString();
}

QLatin1StringView ClassOf(Way way) {
    switch (way) {
        case Way::Speaker:
            return kClassSink;
        case Way::Mic:
            return kClassSource;
        case Way::Camera:
            return kClassCamera;
    }
    return {};
}

QLatin1StringView StreamNodeOf(Way way) {
    switch (way) {
        case Way::Speaker:
            return kSpkNode;
        case Way::Mic:
            return kMicNode;
        case Way::Camera:
            return kCamNode;
    }
    return {};
}

std::optional<Way> WayOf(const QString& stream) {
    if (stream == Q(calls::kRouteSpk)) {
        return Way::Speaker;
    }
    if (stream == Q(calls::kRouteMic)) {
        return Way::Mic;
    }
    if (stream == Q(calls::kRouteCam)) {
        return Way::Camera;
    }
    return std::nullopt;
}

QString Linked(const Graph& graph, Way way) {
    const std::optional<std::uint32_t> stream = Newest(graph, StreamNodeOf(way));
    if (!stream) {
        return {};
    }
    for (const auto& [id, link] : graph.links) {
        const bool speaker = way == Way::Speaker;
        if ((speaker ? link.output : link.input) != *stream) {
            continue;
        }
        const QString name = NameIfClass(graph, speaker ? link.input : link.output, ClassOf(way));
        if (!name.isEmpty()) {
            return name;
        }
    }
    return {};
}

std::optional<StreamVolume> StreamOf(const Graph& graph, QLatin1StringView name) {
    const std::optional<std::uint32_t> id = Newest(graph, name);
    if (!id) {
        return std::nullopt;
    }
    const Node& node = graph.nodes.at(*id);
    if (!node.props) {
        return std::nullopt;
    }
    return StreamVolume{.volume = node.props->volume, .mute = node.props->mute};
}

struct Member {
    std::uint32_t id = 0;
    const Node* node = nullptr;
};

struct Pending {
    std::uint32_t order = 0;
    AudioDevice device;
};

struct LineParts {
    QString lineId;
    QString bus;
    const Device* device = nullptr;
    std::optional<Member> out;
    std::optional<Member> in;
};

Pending LineOf(const Graph& graph, const LineParts& parts) {
    const std::optional<Member>& out = parts.out;
    const std::optional<Member>& in = parts.in;
    if (!out.has_value() && !in.has_value()) {
        return {};  
    }
    const Member& first = out.has_value() ? *out : *in;
    Pending pending;
    pending.order = out.has_value() && in.has_value() ? std::min(out->id, in->id) : first.id;
    pending.device.id = parts.lineId;
    const Device* device = parts.device;
    if (device != nullptr && !device->description.isEmpty()) {
        pending.device.name = device->description;
    } else if (device != nullptr && !device->nick.isEmpty()) {
        pending.device.name = device->nick;
    } else {
        pending.device.name = NameOf(*first.node);
    }
    pending.device.kind = KindOf(parts.bus, first.node->name, out.has_value(), in.has_value());
    if (out.has_value()) {
        pending.device.out = SideOf(graph, *out->node,  true);
    }
    if (in.has_value()) {
        pending.device.in = SideOf(graph, *in->node,  false);
    }
    return pending;
}

}  

std::optional<std::uint32_t> Newest(const Graph& graph, QLatin1StringView name) {
    std::optional<std::uint32_t> newest;
    std::uint64_t serial = 0;
    for (const auto& [id, node] : graph.nodes) {
        if (node.name == name && (!newest || node.serial > serial)) {
            newest = id;
            serial = node.serial;
        }
    }
    return newest;
}

QString KindOf(const QString& bus, const QString& nodeName, bool hasOut, bool hasIn) {
    if (bus == kBusBluetooth || nodeName.startsWith(kBluetoothPrefix)) {
        return Q(calls::kKindBluetooth);
    }
    if (bus == kBusUsb || nodeName.contains(kUsb)) {
        if (hasOut && hasIn) {
            return Q(calls::kKindHeadset);
        }
        return Q(hasOut ? calls::kKindHeadphones : calls::kKindMicrophone);
    }
    return Q(hasOut ? calls::kKindSpeaker : calls::kKindMicrophone);
}

QString NameOf(const Node& node) {
    if (!node.description.isEmpty()) {
        return node.description;
    }
    if (!node.nick.isEmpty()) {
        return node.nick;
    }
    return node.name.startsWith(kBluetoothPrefix) ? QString(kBluetoothName) : node.name;
}

QString DefaultName(QByteArrayView json) {
    return QJsonDocument::fromJson(json.toByteArray()).object().value(QLatin1StringView("name")).toString();
}

Snapshot BuildSnapshot(const Graph& graph) {
    std::map<std::uint32_t, std::vector<Member>> sinksByDevice;
    std::map<std::uint32_t, std::vector<Member>> sourcesByDevice;
    std::vector<Member> standalone;
    for (const auto& [id, node] : graph.nodes) {
        const bool sink = node.mediaClass == kClassSink;
        const bool source = node.mediaClass == kClassSource;
        if (!sink && !source) {
            continue;  
        }
        if (node.deviceId && graph.devices.contains(*node.deviceId)) {
            (sink ? sinksByDevice : sourcesByDevice)[*node.deviceId].push_back({.id = id, .node = &node});
        } else {
            standalone.push_back({.id = id, .node = &node});
        }
    }

    std::vector<Pending> pending;
    std::set<std::uint32_t> deviceIds;
    for (const auto& entry : sinksByDevice) {
        deviceIds.insert(entry.first);
    }
    for (const auto& entry : sourcesByDevice) {
        deviceIds.insert(entry.first);
    }
    for (const std::uint32_t deviceId : deviceIds) {
        static const std::vector<Member> kNone;
        const std::vector<Member>& sinks = sinksByDevice.contains(deviceId) ? sinksByDevice.at(deviceId) : kNone;
        const std::vector<Member>& sources = sourcesByDevice.contains(deviceId) ? sourcesByDevice.at(deviceId) : kNone;
        const auto deviceIt = graph.devices.find(deviceId);
        const Device* device = deviceIt == graph.devices.end() ? nullptr : &deviceIt->second;
        const QString bus = device == nullptr ? QString() : device->bus;
        const QString lineId = device != nullptr && !device->name.isEmpty()
                                   ? device->name
                                   : (!sinks.empty() ? sinks.front().node->name : sources.front().node->name);
        const std::optional<Member> firstSink = sinks.empty() ? std::nullopt : std::make_optional(sinks.front());
        const std::optional<Member> firstSource = sources.empty() ? std::nullopt : std::make_optional(sources.front());
        pending.push_back(LineOf(
            graph, {.lineId = lineId, .bus = bus, .device = device, .out = firstSink, .in = firstSource}));
        for (std::size_t i = 1; i < sinks.size(); ++i) {
            pending.push_back(LineOf(graph, {.lineId = sinks[i].node->name,
                                             .bus = bus,
                                             .device = device,
                                             .out = sinks[i],
                                             .in = std::nullopt}));
        }
        for (std::size_t i = 1; i < sources.size(); ++i) {
            pending.push_back(LineOf(graph, {.lineId = sources[i].node->name,
                                             .bus = bus,
                                             .device = device,
                                             .out = std::nullopt,
                                             .in = sources[i]}));
        }
    }
    for (const Member& member : standalone) {
        const bool sink = member.node->mediaClass == kClassSink;
        pending.push_back(LineOf(graph, {.lineId = member.node->name,
                                         .bus = QString(),
                                         .device = nullptr,
                                         .out = sink ? std::make_optional(member) : std::nullopt,
                                         .in = sink ? std::nullopt : std::make_optional(member)}));
    }
    std::sort(pending.begin(), pending.end(), [](const Pending& a, const Pending& b) { return a.order < b.order; });

    Snapshot snapshot;
    for (Pending& line : pending) {
        snapshot.devices.append(std::move(line.device));
    }
    snapshot.speaker = Linked(graph, Way::Speaker);
    if (snapshot.speaker.isEmpty()) {
        snapshot.speaker = graph.defaultSink;
    }
    snapshot.mic = Linked(graph, Way::Mic);
    if (snapshot.mic.isEmpty()) {
        snapshot.mic = graph.defaultSource;
    }
    snapshot.spkStream = StreamOf(graph, kSpkNode);
    snapshot.micStream = StreamOf(graph, kMicNode);
    for (const auto& [id, node] : graph.nodes) {
        if (node.mediaClass == kClassCamera && node.deviceId) {
            snapshot.cameras.append({.id = node.name, .name = NameOf(node)});
        }
    }
    snapshot.camera = Linked(graph, Way::Camera);
    return snapshot;
}

QList<TargetWrite> Moves(const Graph& graph, const RouteWanted& wanted) {
    const std::optional<Way> way = WayOf(wanted.stream);
    if (!way) {
        return {};
    }
    const QLatin1StringView mediaClass = ClassOf(*way);
    const QLatin1StringView streamName = StreamNodeOf(*way);
    std::optional<std::uint64_t> serial;
    for (const auto& [id, node] : graph.nodes) {
        if (node.mediaClass == mediaClass && node.name == wanted.device) {
            serial = node.serial;
            break;
        }
    }
    if (!serial) {
        return {};
    }
    QList<TargetWrite> writes;
    for (const auto& [id, node] : graph.nodes) {
        if (node.name == streamName) {
            writes.append({.subject = id, .value = QString::number(*serial)});
        }
    }
    return writes;
}

QList<VolumeWrite> VolumeWrites(const Graph& graph, const VolumeWanted& wanted) {
    const bool spk = wanted.stream == Q(calls::kRouteSpk);
    if (!spk && wanted.stream != Q(calls::kRouteMic)) {
        return {};
    }
    const QLatin1StringView streamName = spk ? kSpkNode : kMicNode;
    QList<VolumeWrite> writes;
    for (const auto& [id, node] : graph.nodes) {
        if (node.name == streamName) {
            const int channels = node.props ? std::max(1, node.props->channels) : 1;
            writes.append({.subject = id, .channels = channels});
        }
    }
    return writes;
}

bool RemoveGlobal(Graph& graph, std::uint32_t id) {
    if (graph.metadata == id) {
        graph.metadata.reset();
        graph.defaultSink.clear();
        graph.defaultSource.clear();
        return true;
    }
    return graph.nodes.erase(id) + graph.links.erase(id) + graph.devices.erase(id) > 0;
}

bool SetDefault(Graph& graph, const Property& property, std::uint32_t anySubject) {
    const bool clearAll = property.subject == anySubject && property.key == nullptr;
    if (property.subject != kDefaultsSubject && !clearAll) {
        return false;
    }
    if (property.key == nullptr) {
        graph.defaultSink.clear();
        graph.defaultSource.clear();
        return true;
    }
    const QString name = property.value == nullptr ? QString() : DefaultName(QByteArrayView(property.value));
    const std::string_view key(property.key);
    if (key == kDefaultSinkKey) {
        graph.defaultSink = name;
    } else if (key == kDefaultSourceKey) {
        graph.defaultSource = name;
    } else {
        return false;
    }
    return true;
}

ParsedProps ParseProps(const spa_pod* pod) {
    ParsedProps parsed;
    if (pod == nullptr || !spa_pod_is_object_type(pod, SPA_TYPE_OBJECT_Props)) {
        return parsed;
    }
    if (const spa_pod_prop* prop = spa_pod_find_prop(pod, nullptr, SPA_PROP_mute); prop != nullptr) {
        bool mute = false;
        if (spa_pod_get_bool(&prop->value, &mute) >= 0) {
            parsed.mute = mute;
        }
    }
    if (const spa_pod_prop* prop = spa_pod_find_prop(pod, nullptr, SPA_PROP_channelVolumes); prop != nullptr) {
        constexpr std::uint32_t kMaxChannels = 32;
        std::array<float, kMaxChannels> volumes{};
        const std::uint32_t count = spa_pod_copy_array(&prop->value, SPA_TYPE_Float, volumes.data(), kMaxChannels);
        if (count > 0) {
            const std::span<const float> used(volumes.data(), count);
            parsed.volume = static_cast<double>(*std::max_element(used.begin(), used.end()));
            parsed.channels = static_cast<int>(count);
        }
    }
    return parsed;
}

std::optional<ParsedRoute> ParseRoute(const spa_pod* pod) {
    if (pod == nullptr || !spa_pod_is_object_type(pod, SPA_TYPE_OBJECT_ParamRoute)) {
        return std::nullopt;
    }
    const spa_pod_prop* index = spa_pod_find_prop(pod, nullptr, SPA_PARAM_ROUTE_index);
    const spa_pod_prop* direction = spa_pod_find_prop(pod, nullptr, SPA_PARAM_ROUTE_direction);
    const spa_pod_prop* device = spa_pod_find_prop(pod, nullptr, SPA_PARAM_ROUTE_device);
    std::int32_t indexValue = 0;
    std::uint32_t directionValue = 0;
    std::int32_t deviceValue = 0;
    if (index == nullptr || direction == nullptr || device == nullptr ||
        spa_pod_get_int(&index->value, &indexValue) < 0 || spa_pod_get_id(&direction->value, &directionValue) < 0 ||
        spa_pod_get_int(&device->value, &deviceValue) < 0) {
        return std::nullopt;
    }
    ParsedRoute route{.index = indexValue,
                      .isOutput = directionValue == SPA_DIRECTION_OUTPUT,
                      .device = deviceValue,
                      .props = {}};
    if (const spa_pod_prop* props = spa_pod_find_prop(pod, nullptr, SPA_PARAM_ROUTE_props); props != nullptr) {
        route.props = ParseProps(&props->value);
    }
    return route;
}

void TakeRoute(Device& device, const DeviceRoute& route) {
    for (DeviceRoute& held : device.routes) {
        if (held.isOutput == route.isOutput && held.device == route.device) {
            held = route;
            return;
        }
    }
    device.routes.append(route);
}

}  
