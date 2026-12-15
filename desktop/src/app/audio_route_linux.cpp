
#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/audio/raw.h>
#include <spa/param/param.h>
#include <spa/param/props.h>
#include <spa/param/route.h>
#include <spa/pod/builder.h>
#include <spa/pod/parser.h>
#include <spa/utils/dict.h>

#include <QByteArray>
#include <QLoggingCategory>

#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <bit>
#include <type_traits>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "src/app/audio_route_pw.h"
#include "src/core/calls.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcRoute, "haoma.route")

constexpr const char* kLoopName = "haoma-route";
constexpr QLatin1StringView kDefaultMetadata{"default"};
constexpr const char* kTargetKey = "target.object";
constexpr const char* kIdType = "Spa:Id";
constexpr const char* kRouteDeviceKey = "card.profile.device";
constexpr QLatin1StringView kAudioDeviceClass{"Audio/Device"};
constexpr std::uint32_t kMaxChannels = 8;
constexpr std::size_t kPodBufferSize = 1024;
constexpr std::size_t kMeterPodBufferSize = 512;

QString Prop(const spa_dict* props, const char* key) {
    const char* value = props == nullptr ? nullptr : spa_dict_lookup(props, key);
    return value == nullptr ? QString() : QString::fromUtf8(value);
}

std::optional<std::uint32_t> UintProp(const spa_dict* props, const char* key) {
    const char* value = props == nullptr ? nullptr : spa_dict_lookup(props, key);
    if (value == nullptr) {
        return std::nullopt;
    }
    bool ok = false;
    const std::uint32_t parsed = QString::fromUtf8(value).toUInt(&ok);
    return ok ? std::make_optional(parsed) : std::nullopt;
}

std::optional<int> IntProp(const spa_dict* props, const char* key) {
    const char* value = props == nullptr ? nullptr : spa_dict_lookup(props, key);
    if (value == nullptr) {
        return std::nullopt;
    }
    bool ok = false;
    const int parsed = QString::fromUtf8(value).toInt(&ok);
    return ok ? std::make_optional(parsed) : std::nullopt;
}

pw_thread_loop* NewLoop() {
    static std::once_flag once;
    std::call_once(once, [] { pw_init(nullptr, nullptr); });
    return pw_thread_loop_new(kLoopName, nullptr);
}

pw_context* NewContext(pw_thread_loop* loop) {
    return loop == nullptr ? nullptr : pw_context_new(pw_thread_loop_get_loop(loop), nullptr, 0);
}

pw_core* Connect(pw_context* context) { return context == nullptr ? nullptr : pw_context_connect(context, nullptr, 0); }

class LoopLock {
   public:
    explicit LoopLock(pw_thread_loop* loop) : loop_(loop) { pw_thread_loop_lock(loop_); }
    ~LoopLock() { pw_thread_loop_unlock(loop_); }
    LoopLock(const LoopLock&) = delete;
    LoopLock& operator=(const LoopLock&) = delete;
    LoopLock(LoopLock&&) = delete;
    LoopLock& operator=(LoopLock&&) = delete;

   private:
    pw_thread_loop* loop_;
};

struct MeterStream {
    pw_stream* stream = nullptr;
    spa_hook hook{};
    QString target;
    mutable std::atomic<float> peak{0};
    std::atomic<bool> live{false};
    bool linked = false;  
};

class LinuxAudioRoute : public AudioRoute {
   public:
    explicit LinuxAudioRoute(Sink sink);
    ~LinuxAudioRoute() override;
    LinuxAudioRoute(const LinuxAudioRoute&) = delete;
    LinuxAudioRoute& operator=(const LinuxAudioRoute&) = delete;
    LinuxAudioRoute(LinuxAudioRoute&&) = delete;
    LinuxAudioRoute& operator=(LinuxAudioRoute&&) = delete;

    void Move(const RouteWanted& wanted) override;
    void SetVolume(const VolumeWanted& wanted) override;
    void Meter(bool on) override;
    [[nodiscard]] AudioPeaks Peaks() const override;
    void Stop() override;

   private:
    static void OnDone(void* data, std::uint32_t  , int seq);
    static void OnError(void* data, std::uint32_t id, int  , int res, const char*  );
    static void OnGlobal(void* data, std::uint32_t id, std::uint32_t  , const char* type,
                         std::uint32_t  , const spa_dict* props);
    static void OnGlobalRemove(void* data, std::uint32_t id);
    static int OnProperty(void* data, std::uint32_t subject, const char* key, const char*  ,
                          const char* value);
    static void OnNodeInfo(void* data, const pw_node_info* info);
    static void OnNodeParam(void* data, int  , std::uint32_t id, std::uint32_t  ,
                            std::uint32_t  , const spa_pod* param);
    static void OnDeviceInfo(void* data, const pw_device_info* info);
    static void OnDeviceParam(void* data, int seq, std::uint32_t id, std::uint32_t  ,
                              std::uint32_t  , const spa_pod* param);

    static constexpr pw_core_events kCoreEvents{.version = PW_VERSION_CORE_EVENTS,
                                                .info = nullptr,
                                                .done = &OnDone,
                                                .ping = nullptr,
                                                .error = &OnError,
                                                .remove_id = nullptr,
                                                .bound_id = nullptr,
                                                .add_mem = nullptr,
                                                .remove_mem = nullptr,
                                                .bound_props = nullptr};
    static constexpr pw_registry_events kRegistryEvents{
        .version = PW_VERSION_REGISTRY_EVENTS, .global = &OnGlobal, .global_remove = &OnGlobalRemove};
    static constexpr pw_metadata_events kMetadataEvents{.version = PW_VERSION_METADATA_EVENTS,
                                                        .property = &OnProperty};
    static constexpr pw_node_events kNodeEvents{
        .version = PW_VERSION_NODE_EVENTS, .info = &OnNodeInfo, .param = &OnNodeParam};
    static constexpr pw_device_events kDeviceEvents{
        .version = PW_VERSION_DEVICE_EVENTS, .info = &OnDeviceInfo, .param = &OnDeviceParam};

    struct BoundNode {
        LinuxAudioRoute* self = nullptr;
        std::uint32_t id = 0;
        pw_node* proxy = nullptr;
        spa_hook hook{};
    };
    struct BoundDevice {
        LinuxAudioRoute* self = nullptr;
        std::uint32_t id = 0;
        pw_device* proxy = nullptr;
        spa_hook hook{};
    };

    void BindNode(std::uint32_t id);
    void BindDevice(std::uint32_t id);
    void BindMetadata(std::uint32_t id);
    void DropMetadata();
    void DropBoundNode(std::uint32_t id);
    void DropBoundDevice(std::uint32_t id);
    void Publish();
    void Lost(const char* why);
    void WriteNodeVolume(const audio_route::VolumeWrite& write, double volume);
    void AimMeters(const audio_route::Snapshot& snapshot);
    void AimMeter(MeterStream& meter, std::optional<std::uint32_t> nodeId, const char* streamName);
    void StopMeter(MeterStream& meter);
    void CheckMeterLink(MeterStream& meter, const audio_route::Link& link, const char* debugWord);
    static void OnMeterProcess(void* data);

    pw_thread_loop* loop_;
    pw_context* context_;
    pw_core* core_;
    pw_registry* registry_ = nullptr;
    pw_metadata* metadata_ = nullptr;
    spa_hook coreHook_{};
    spa_hook registryHook_{};
    spa_hook metadataHook_{};
    int syncSeq_ = 0;
    bool synced_ = false;
    bool lost_ = false;
    bool stopped_ = false;
    audio_route::Graph graph_;
    std::map<std::uint32_t, BoundNode> boundNodes_;
    std::map<std::uint32_t, BoundDevice> boundDevices_;
    std::optional<audio_route::Snapshot> sent_;
    std::atomic<bool> metering_{false};
    MeterStream spkMeter_;
    MeterStream micMeter_;
    std::atomic<float> spkFactor_{0};
    std::atomic<float> micFactor_{0};
};

LinuxAudioRoute::LinuxAudioRoute(Sink sink)
    : AudioRoute(std::move(sink)), loop_(NewLoop()), context_(NewContext(loop_)), core_(Connect(context_)) {
    if (core_ == nullptr) {
        Lost("no PipeWire to connect to");
        return;
    }
    pw_core_add_listener(core_, &coreHook_, &kCoreEvents, this);
    registry_ = pw_core_get_registry(core_, PW_VERSION_REGISTRY, 0);
    if (registry_ == nullptr) {
        Lost("no PipeWire registry");
        return;
    }
    pw_registry_add_listener(registry_, &registryHook_, &kRegistryEvents, this);
    syncSeq_ = pw_core_sync(core_, PW_ID_CORE, 0);
    if (syncSeq_ < 0) {
        Lost("the first PipeWire sync failed");
        return;
    }
    if (pw_thread_loop_start(loop_) < 0) {
        Lost("the PipeWire loop did not start");
        return;
    }
    qCDebug(lcRoute) << "audio route: connected; waiting for the first list";
}

LinuxAudioRoute::~LinuxAudioRoute() {
    LinuxAudioRoute::Stop();
    StopMeter(spkMeter_);
    StopMeter(micMeter_);
    if (metadata_ != nullptr) {
        DropMetadata();
    }
    for (auto& [id, bound] : boundNodes_) {
        spa_hook_remove(&bound.hook);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(bound.proxy));
    }
    for (auto& [id, bound] : boundDevices_) {
        spa_hook_remove(&bound.hook);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(bound.proxy));
    }
    if (registry_ != nullptr) {
        spa_hook_remove(&registryHook_);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry_));
    }
    if (core_ != nullptr) {
        spa_hook_remove(&coreHook_);
        pw_core_disconnect(core_);
    }
    if (context_ != nullptr) {
        pw_context_destroy(context_);
    }
    if (loop_ != nullptr) {
        pw_thread_loop_destroy(loop_);
    }
    qCDebug(lcRoute) << "audio route: stopped";
}

void LinuxAudioRoute::Stop() {
    if (loop_ == nullptr || stopped_) {
        return;
    }
    stopped_ = true;
    pw_thread_loop_stop(loop_);
    qCDebug(lcRoute) << "audio route: the PipeWire thread stopped";
}

void LinuxAudioRoute::Move(const RouteWanted& wanted) {
    if (core_ == nullptr) {
        qCDebug(lcRoute) << "audio route: not connected; nothing moved";
        return;
    }
    const LoopLock lock(loop_);
    if (lost_ || metadata_ == nullptr) {
        qCDebug(lcRoute) << "audio route: no default metadata; nothing moved";
        return;
    }
    const QList<audio_route::TargetWrite> writes = audio_route::Moves(graph_, wanted);
    if (writes.isEmpty()) {
        qCDebug(lcRoute) << "audio route: no" << wanted.stream << "stream node or no such device; nothing moved";
        return;
    }
    bool moved = false;
    for (const audio_route::TargetWrite& write : writes) {
        const QByteArray value = write.value.toUtf8();
        const int res = pw_metadata_set_property(metadata_, write.subject, kTargetKey, kIdType, value.constData());
        if (res < 0) {
            qCDebug(lcRoute) << "audio route: the move was refused, code" << res;
        } else {
            moved = true;
        }
    }
    if (moved) {
        qCInfo(lcRoute).noquote() << "audio route move sent" << wanted.stream;
    } else {
        qCDebug(lcRoute).noquote() << "audio route: nothing moved for" << wanted.stream;
    }
}

void LinuxAudioRoute::SetVolume(const VolumeWanted& wanted) {
    if (core_ == nullptr) {
        qCDebug(lcRoute) << "audio route: not connected; no volume sent";
        return;
    }
    const LoopLock lock(loop_);
    if (lost_) {
        return;
    }
    const QList<audio_route::VolumeWrite> writes = audio_route::VolumeWrites(graph_, wanted);
    if (writes.isEmpty()) {
        qCDebug(lcRoute) << "audio route: no" << wanted.stream << "stream node; no volume sent";
        return;
    }
    for (const audio_route::VolumeWrite& write : writes) {
        WriteNodeVolume(write, wanted.volume);
    }
    qCDebug(lcRoute).noquote() << "audio route volume sent" << wanted.stream;
}

void LinuxAudioRoute::WriteNodeVolume(const audio_route::VolumeWrite& write, double volume) {
    const auto found = boundNodes_.find(write.subject);
    if (found == boundNodes_.end()) {
        return;
    }
    std::array<float, kMaxChannels> volumes{};
    const int count = std::clamp(write.channels, 1, static_cast<int>(kMaxChannels));
    std::fill_n(volumes.begin(), count, static_cast<float>(volume));
    std::array<std::uint8_t, kPodBufferSize> buffer{};
    spa_pod_builder builder{};
    spa_pod_builder_init(&builder, buffer.data(), static_cast<std::uint32_t>(buffer.size()));
    spa_pod_frame frame{};
    spa_pod_builder_push_object(&builder, &frame, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props);
    spa_pod_builder_prop(&builder, SPA_PROP_channelVolumes, 0);
    spa_pod_builder_array(&builder, static_cast<std::uint32_t>(sizeof(float)), SPA_TYPE_Float,
                          static_cast<std::uint32_t>(count), volumes.data());
    const auto* pod = static_cast<const spa_pod*>(spa_pod_builder_pop(&builder, &frame));
    pw_node_set_param(found->second.proxy, SPA_PARAM_Props, 0, pod);
}

void LinuxAudioRoute::Meter(bool on) {
    if (core_ == nullptr) {
        qCDebug(lcRoute) << "audio route: not connected; no meters";
        return;
    }
    const LoopLock lock(loop_);
    metering_.store(on);
    if (!on) {
        StopMeter(spkMeter_);
        StopMeter(micMeter_);
        return;
    }
    AimMeters(audio_route::BuildSnapshot(graph_));
}

void LinuxAudioRoute::AimMeters(const audio_route::Snapshot& snapshot) {
    std::optional<std::uint32_t> mic;
    for (const auto& [id, node] : graph_.nodes) {
        if (node.mediaClass == audio_route::kClassSource && node.name == snapshot.mic) {
            mic = id;
            break;
        }
    }
    AimMeter(spkMeter_, audio_route::Newest(graph_, audio_route::kSpkNode), "haoma-meter-spk");
    AimMeter(micMeter_, mic, "haoma-meter-mic");
}

void LinuxAudioRoute::AimMeter(MeterStream& meter, std::optional<std::uint32_t> nodeId, const char* streamName) {
    const QString target =
        nodeId ? QString::number(graph_.nodes.at(*nodeId).serial) : QString();
    if (target == meter.target) {
        return;  
    }
    StopMeter(meter);
    meter.target = target;
    if (target.isEmpty()) {
        return;
    }
    const std::array<spa_dict_item, 5> items{{
        {PW_KEY_MEDIA_TYPE, "Audio"},
        {PW_KEY_MEDIA_CATEGORY, "Capture"},
        {PW_KEY_NODE_NAME, streamName},
        {"node.dont-reconnect", "true"},
        {PW_KEY_STREAM_MONITOR, "true"},
    }};
    const spa_dict dict{0, static_cast<std::uint32_t>(items.size()), items.data()};
    pw_properties* props = pw_properties_new_dict(&dict);
    const QByteArray targetUtf8 = target.toUtf8();
    pw_properties_set(props, kTargetKey, targetUtf8.constData());
    static const pw_stream_events kEvents = [] {
        pw_stream_events events{};
        events.version = PW_VERSION_STREAM_EVENTS;
        events.process = &OnMeterProcess;
        return events;
    }();
    meter.stream = pw_stream_new(core_, streamName, props);
    if (meter.stream == nullptr) {
        qCDebug(lcRoute) << "audio route: the meter stream could not be made";
        return;
    }
    pw_stream_add_listener(meter.stream, &meter.hook, &kEvents, &meter);
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_F32;  
    std::array<std::uint8_t, kMeterPodBufferSize> buffer{};
    spa_pod_builder builder{};
    spa_pod_builder_init(&builder, buffer.data(), static_cast<std::uint32_t>(buffer.size()));
    std::array<const spa_pod*, 1> params{spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};
    using FlagBits = std::underlying_type_t<pw_stream_flags>;
    const auto flags = std::bit_cast<pw_stream_flags>(static_cast<FlagBits>(
        static_cast<FlagBits>(PW_STREAM_FLAG_AUTOCONNECT) | static_cast<FlagBits>(PW_STREAM_FLAG_MAP_BUFFERS) |
        static_cast<FlagBits>(PW_STREAM_FLAG_RT_PROCESS)));
    const int res = pw_stream_connect(meter.stream, PW_DIRECTION_INPUT, PW_ID_ANY, flags, params.data(),
                                      static_cast<std::uint32_t>(params.size()));
    if (res < 0) {
        qCDebug(lcRoute) << "audio route: the meter stream did not connect, code" << res;
        StopMeter(meter);
        return;
    }
    meter.linked = false;  
    meter.live.store(true);
}

void LinuxAudioRoute::StopMeter(MeterStream& meter) {
    meter.live.store(false);
    if (meter.stream != nullptr) {
        pw_stream_destroy(meter.stream);
        meter.stream = nullptr;
        meter.hook = {};
    }
    meter.target.clear();
    meter.linked = false;
    meter.peak.store(0.0F);
}

void LinuxAudioRoute::OnMeterProcess(void* data) {
    auto* meter = static_cast<MeterStream*>(data);
    pw_buffer* buffer = pw_stream_dequeue_buffer(meter->stream);
    if (buffer == nullptr) {
        return;
    }
    const spa_buffer* spaBuffer = buffer->buffer;
    const std::span<spa_data> datas(spaBuffer->datas, spaBuffer->n_datas);
    if (!datas.empty() && datas[0].data != nullptr && datas[0].chunk != nullptr) {
        const spa_data& data0 = datas[0];
        const std::uint32_t offset = std::min(data0.chunk->offset, data0.maxsize);
        const std::uint32_t size = std::min(data0.chunk->size, data0.maxsize - offset);
        const std::span<const std::uint8_t> bytes(static_cast<const std::uint8_t*>(data0.data), data0.maxsize);
        const std::span<const std::uint8_t> sampleBytes = bytes.subspan(offset, size);
        const auto* samples = reinterpret_cast<const float*>(sampleBytes.data());
        const auto count = static_cast<std::uint32_t>(size / sizeof(float));
        const std::span<const float> peaks(samples, count);
        float peak = 0;
        for (const float sample : peaks) {
            peak = std::max(peak, std::abs(sample));
        }
        float current = meter->peak.load();
        while (peak > current && !meter->peak.compare_exchange_weak(current, peak)) {
        }
    }
    pw_stream_queue_buffer(meter->stream, buffer);
}

void LinuxAudioRoute::CheckMeterLink(MeterStream& meter, const audio_route::Link& link, const char* debugWord) {
    if (meter.stream == nullptr || meter.linked || meter.target.isEmpty()) {
        return;
    }
    const std::uint32_t meterNodeId = pw_stream_get_node_id(meter.stream);
    if (meterNodeId == PW_ID_ANY || link.input != meterNodeId) {
        return;
    }
    const auto outputNode = graph_.nodes.find(link.output);
    if (outputNode == graph_.nodes.end() || QString::number(outputNode->second.serial) != meter.target) {
        return;
    }
    meter.linked = true;
    qCDebug(lcRoute) << "audio route:" << debugWord;
}

AudioPeaks LinuxAudioRoute::Peaks() const {
    if (!metering_.load()) {
        return {};
    }
    AudioPeaks peaks;
    if (spkMeter_.live.load()) {
        peaks.spk = spkMeter_.peak.exchange(0.0F) * spkFactor_.load();
    }
    if (micMeter_.live.load()) {
        peaks.mic = micMeter_.peak.exchange(0.0F) * micFactor_.load();
    }
    return peaks;
}

void LinuxAudioRoute::OnDone(void* data, std::uint32_t  , int seq) {
    auto* self = static_cast<LinuxAudioRoute*>(data);
    if (self->synced_ || seq != self->syncSeq_) {
        return;
    }
    self->synced_ = true;
    qCDebug(lcRoute) << "audio route: the first list is in";
    self->Publish();
}

void LinuxAudioRoute::OnError(void* data, std::uint32_t id, int  , int res, const char*  ) {
    auto* self = static_cast<LinuxAudioRoute*>(data);
    if (id == PW_ID_CORE && res == -EPIPE) {
        self->Lost("PipeWire went away");
        return;
    }
    qCDebug(lcRoute) << "audio route: error on object" << id << "code" << res;
}

void LinuxAudioRoute::OnGlobal(void* data, std::uint32_t id, std::uint32_t  , const char* type,
                               std::uint32_t  , const spa_dict* props) {
    auto* self = static_cast<LinuxAudioRoute*>(data);
    const std::string_view kind(type);
    if (kind == PW_TYPE_INTERFACE_Node) {
        audio_route::Node node{.mediaClass = Prop(props, PW_KEY_MEDIA_CLASS),
                               .name = Prop(props, PW_KEY_NODE_NAME),
                               .description = Prop(props, PW_KEY_NODE_DESCRIPTION),
                               .nick = Prop(props, PW_KEY_NODE_NICK),
                               .serial = Prop(props, PW_KEY_OBJECT_SERIAL).toULongLong(),
                               .deviceId = UintProp(props, PW_KEY_DEVICE_ID),
                               .routeDevice = IntProp(props, kRouteDeviceKey),
                               .props = std::nullopt};
        const bool device = node.mediaClass == audio_route::kClassSink ||
                            node.mediaClass == audio_route::kClassSource ||
                            node.mediaClass == audio_route::kClassCamera;
        if (!device && node.name != audio_route::kSpkNode && node.name != audio_route::kMicNode &&
            node.name != audio_route::kCamNode) {
            return;
        }
        self->graph_.nodes.insert_or_assign(id, node);
        self->BindNode(id);
    } else if (kind == PW_TYPE_INTERFACE_Device) {
        if (Prop(props, PW_KEY_MEDIA_CLASS) != kAudioDeviceClass) {
            return;
        }
        audio_route::Device dev{.name = Prop(props, PW_KEY_DEVICE_NAME),
                                .description = Prop(props, PW_KEY_DEVICE_DESCRIPTION),
                                .nick = Prop(props, PW_KEY_DEVICE_NICK),
                                .bus = Prop(props, PW_KEY_DEVICE_BUS),
                                .formFactor = Prop(props, PW_KEY_DEVICE_FORM_FACTOR),
                                .routes = {}};
        self->graph_.devices.insert_or_assign(id, dev);
        self->BindDevice(id);
    } else if (kind == PW_TYPE_INTERFACE_Link) {
        const audio_route::Link link{.output = Prop(props, PW_KEY_LINK_OUTPUT_NODE).toUInt(),
                                     .input = Prop(props, PW_KEY_LINK_INPUT_NODE).toUInt()};
        self->graph_.links.insert_or_assign(id, link);
        self->CheckMeterLink(self->spkMeter_, link, "the speaker meter is linked");
        self->CheckMeterLink(self->micMeter_, link, "the mic meter is linked");
    } else if (kind == PW_TYPE_INTERFACE_Metadata) {
        if (self->metadata_ == nullptr && Prop(props, PW_KEY_METADATA_NAME) == kDefaultMetadata) {
            self->BindMetadata(id);
        }
        return;
    } else {
        return;
    }
    self->Publish();
}

void LinuxAudioRoute::BindNode(std::uint32_t id) {
    if (boundNodes_.contains(id)) {
        return;
    }
    auto* proxy =
        static_cast<pw_node*>(pw_registry_bind(registry_, id, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0));
    if (proxy == nullptr) {
        return;
    }
    BoundNode& bound = boundNodes_[id];
    bound.self = this;
    bound.id = id;
    bound.proxy = proxy;
    pw_node_add_listener(proxy, &bound.hook, &kNodeEvents, &bound);
    const auto found = graph_.nodes.find(id);
    if (found != graph_.nodes.end() &&
        (found->second.mediaClass == audio_route::kClassCamera || found->second.name == audio_route::kCamNode)) {
        return;
    }
    std::array<std::uint32_t, 1> ids{SPA_PARAM_Props};
    pw_node_subscribe_params(proxy, ids.data(), static_cast<std::uint32_t>(ids.size()));
}

void LinuxAudioRoute::BindDevice(std::uint32_t id) {
    if (boundDevices_.contains(id)) {
        return;
    }
    auto* proxy =
        static_cast<pw_device*>(pw_registry_bind(registry_, id, PW_TYPE_INTERFACE_Device, PW_VERSION_DEVICE, 0));
    if (proxy == nullptr) {
        return;
    }
    BoundDevice& bound = boundDevices_[id];
    bound.self = this;
    bound.id = id;
    bound.proxy = proxy;
    pw_device_add_listener(proxy, &bound.hook, &kDeviceEvents, &bound);
    std::array<std::uint32_t, 1> ids{SPA_PARAM_Route};
    pw_device_subscribe_params(proxy, ids.data(), static_cast<std::uint32_t>(ids.size()));
}

void LinuxAudioRoute::DropBoundNode(std::uint32_t id) {
    const auto found = boundNodes_.find(id);
    if (found == boundNodes_.end()) {
        return;
    }
    spa_hook_remove(&found->second.hook);
    pw_proxy_destroy(reinterpret_cast<pw_proxy*>(found->second.proxy));
    boundNodes_.erase(found);
}

void LinuxAudioRoute::DropBoundDevice(std::uint32_t id) {
    const auto found = boundDevices_.find(id);
    if (found == boundDevices_.end()) {
        return;
    }
    spa_hook_remove(&found->second.hook);
    pw_proxy_destroy(reinterpret_cast<pw_proxy*>(found->second.proxy));
    boundDevices_.erase(found);
}

void LinuxAudioRoute::OnNodeInfo(void* data, const pw_node_info* info) {
    auto* bound = static_cast<BoundNode*>(data);
    LinuxAudioRoute* self = bound->self;
    const auto found = self->graph_.nodes.find(bound->id);
    if (found == self->graph_.nodes.end() || (info->change_mask & PW_NODE_CHANGE_MASK_PROPS) == 0) {
        return;
    }
    const spa_dict* props = info->props;
    found->second.description = Prop(props, PW_KEY_NODE_DESCRIPTION);
    found->second.nick = Prop(props, PW_KEY_NODE_NICK);
    found->second.deviceId = UintProp(props, PW_KEY_DEVICE_ID);
    found->second.routeDevice = IntProp(props, kRouteDeviceKey);
    self->Publish();
}

void LinuxAudioRoute::OnNodeParam(void* data, int  , std::uint32_t id, std::uint32_t  ,
                                  std::uint32_t  , const spa_pod* param) {
    if (id != SPA_PARAM_Props) {
        return;
    }
    auto* bound = static_cast<BoundNode*>(data);
    LinuxAudioRoute* self = bound->self;
    const auto found = self->graph_.nodes.find(bound->id);
    if (found == self->graph_.nodes.end()) {
        return;
    }
    const audio_route::ParsedProps parsed = audio_route::ParseProps(param);
    audio_route::Node::Props props = found->second.props.value_or(audio_route::Node::Props{});
    if (parsed.volume) {
        props.volume = *parsed.volume;
    }
    if (parsed.mute) {
        props.mute = *parsed.mute;
    }
    if (parsed.channels) {
        props.channels = *parsed.channels;
    }
    found->second.props = props;
    self->Publish();
}

void LinuxAudioRoute::OnDeviceInfo(void* data, const pw_device_info* info) {
    auto* bound = static_cast<BoundDevice*>(data);
    LinuxAudioRoute* self = bound->self;
    const auto found = self->graph_.devices.find(bound->id);
    if (found == self->graph_.devices.end()) {
        return;
    }
    if ((info->change_mask & PW_DEVICE_CHANGE_MASK_PARAMS) != 0) {
        const std::span<spa_param_info> params(info->params, info->n_params);
        for (const spa_param_info& param : params) {
            if (param.id == SPA_PARAM_Route && param.user > 0) {
                pw_device_enum_params(bound->proxy, 0, SPA_PARAM_Route, 0, 0, nullptr);
            }
        }
    }
    if ((info->change_mask & PW_DEVICE_CHANGE_MASK_PROPS) == 0) {
        return;
    }
    const spa_dict* props = info->props;
    found->second.name = Prop(props, PW_KEY_DEVICE_NAME);
    found->second.description = Prop(props, PW_KEY_DEVICE_DESCRIPTION);
    found->second.nick = Prop(props, PW_KEY_DEVICE_NICK);
    found->second.bus = Prop(props, PW_KEY_DEVICE_BUS);
    found->second.formFactor = Prop(props, PW_KEY_DEVICE_FORM_FACTOR);
    self->Publish();
}

void LinuxAudioRoute::OnDeviceParam(void* data, int  , std::uint32_t id, std::uint32_t  ,
                                    std::uint32_t  , const spa_pod* param) {
    if (id != SPA_PARAM_Route) {
        return;
    }
    auto* bound = static_cast<BoundDevice*>(data);
    LinuxAudioRoute* self = bound->self;
    const auto found = self->graph_.devices.find(bound->id);
    if (found == self->graph_.devices.end()) {
        return;
    }
    const std::optional<audio_route::ParsedRoute> parsed = audio_route::ParseRoute(param);
    if (!parsed.has_value()) {
        return;
    }
    audio_route::DeviceRoute route{.index = static_cast<std::uint32_t>(parsed->index),
                                   .isOutput = parsed->isOutput,
                                   .device = parsed->device,
                                   .volume = parsed->props.volume.value_or(0),
                                   .mute = parsed->props.mute.value_or(false)};
    qCDebug(lcRoute).noquote() << "audio route:" << found->second.description << "route"
                               << (route.isOutput ? "out" : "in") << route.device << "mute" << route.mute << "volume"
                               << route.volume;
    audio_route::TakeRoute(found->second, route);
    self->Publish();
}

void LinuxAudioRoute::OnGlobalRemove(void* data, std::uint32_t id) {
    auto* self = static_cast<LinuxAudioRoute*>(data);
    if (self->metadata_ != nullptr && self->graph_.metadata == id) {
        qCDebug(lcRoute) << "audio route: the default metadata went";
        self->DropMetadata();
    }
    self->DropBoundNode(id);
    self->DropBoundDevice(id);
    if (audio_route::RemoveGlobal(self->graph_, id)) {
        self->Publish();
    }
}

int LinuxAudioRoute::OnProperty(void* data, std::uint32_t subject, const char* key, const char*  ,
                                const char* value) {
    auto* self = static_cast<LinuxAudioRoute*>(data);
    if (audio_route::SetDefault(self->graph_, {.subject = subject, .key = key, .value = value}, PW_ID_ANY)) {
        self->Publish();
    }
    return 0;
}

void LinuxAudioRoute::BindMetadata(std::uint32_t id) {
    metadata_ = static_cast<pw_metadata*>(
        pw_registry_bind(registry_, id, PW_TYPE_INTERFACE_Metadata, PW_VERSION_METADATA, 0));
    if (metadata_ == nullptr) {
        qCDebug(lcRoute) << "audio route: the default metadata could not be bound";
        return;
    }
    graph_.metadata = id;
    pw_metadata_add_listener(metadata_, &metadataHook_, &kMetadataEvents, this);
    if (!synced_) {
        const int seq = pw_core_sync(core_, PW_ID_CORE, syncSeq_);
        if (seq < 0) {
            Lost("a PipeWire sync failed");
            return;
        }
        syncSeq_ = seq;
    }
    qCDebug(lcRoute) << "audio route: the default metadata is bound";
}

void LinuxAudioRoute::DropMetadata() {
    spa_hook_remove(&metadataHook_);
    pw_proxy_destroy(reinterpret_cast<pw_proxy*>(metadata_));
    metadata_ = nullptr;
}

void LinuxAudioRoute::Publish() {
    if (!synced_ || lost_) {
        return;
    }
    audio_route::Snapshot snapshot = audio_route::BuildSnapshot(graph_);
    if (metering_.load()) {
        bool spkMuted = snapshot.spkStream && snapshot.spkStream->mute;
        for (const AudioDevice& device : snapshot.devices) {
            if (device.out && device.out->id == snapshot.speaker && device.out->mute) {
                spkMuted = true;
            }
        }
        bool micMuted = snapshot.micStream && snapshot.micStream->mute;
        for (const AudioDevice& device : snapshot.devices) {
            if (device.in && device.in->id == snapshot.mic && device.in->mute) {
                micMuted = true;
            }
        }
        double spkVolume = 0;
        for (const AudioDevice& device : snapshot.devices) {
            if (device.out && device.out->id == snapshot.speaker) {
                spkVolume = device.out->volume;
            }
        }
        spkFactor_.store(spkMuted ? 0.0F : static_cast<float>(spkVolume));
        micFactor_.store(micMuted || !snapshot.micStream ? 0.0F
                                                         : static_cast<float>(snapshot.micStream->volume));
        AimMeters(snapshot);
    }
    if (sent_ == snapshot) {
        return;
    }
    qCDebug(lcRoute) << "audio route: a new list," << snapshot.devices.size() << "device lines";
    emit Changed(audio_route::SnapshotJson(snapshot));
    sent_ = std::move(snapshot);
}

void LinuxAudioRoute::Lost(const char* why) {
    if (lost_) {
        return;
    }
    lost_ = true;
    qCInfo(lcRoute).nospace() << "audio route: " << why << "; no devices listed";
    sent_ = audio_route::Snapshot{};
    emit Changed(audio_route::SnapshotJson(*sent_));
}

}  

std::unique_ptr<AudioRoute> AudioRoute::Start(Sink sink) { return std::make_unique<LinuxAudioRoute>(std::move(sink)); }

}  
