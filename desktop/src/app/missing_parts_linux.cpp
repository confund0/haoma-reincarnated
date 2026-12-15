
#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>
#include <spa/utils/dict.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QLoggingCategory>
#include <QVariant>

#include <cstdint>
#include <ctime>
#include <mutex>
#include <string_view>

#include "src/app/missing_parts.h"

namespace haoma::desktop::missing_parts {
namespace {

Q_LOGGING_CATEGORY(lcParts, "haoma.parts")

static_assert(std::string_view(PW_TYPE_INTERFACE_Metadata) == kMetadataType);

constexpr std::time_t kPipeWireCapSeconds = 2;
constexpr int kBusTimeoutMs = 500;
constexpr QLatin1StringView kNotifications{"org.freedesktop.Notifications"};
constexpr QLatin1StringView kBus{"org.freedesktop.DBus"};
constexpr QLatin1StringView kBusPath{"/org/freedesktop/DBus"};

struct Probe {
    pw_main_loop* loop = nullptr;
    int seq = 0;
    bool done = false;
    bool sessionManager = false;
};

void OnGlobal(void* data, std::uint32_t  , std::uint32_t  , const char* type,
              std::uint32_t  , const spa_dict* props) {
    auto* probe = static_cast<Probe*>(data);
    const char* name = props == nullptr ? nullptr : spa_dict_lookup(props, PW_KEY_METADATA_NAME);
    if (type != nullptr && name != nullptr && IsDefaultMetadata(type, name)) {
        probe->sessionManager = true;
    }
}

void OnDone(void* data, std::uint32_t id, int seq) {
    auto* probe = static_cast<Probe*>(data);
    if (id == PW_ID_CORE && seq == probe->seq) {
        probe->done = true;
        pw_main_loop_quit(probe->loop);
    }
}

void OnError(void* data, std::uint32_t id, int  , int res, const char*  ) {
    if (id == PW_ID_CORE) {
        qCDebug(lcParts) << "pipewire: core error" << res;
        pw_main_loop_quit(static_cast<Probe*>(data)->loop);
    }
}

void OnTimeout(void* data, std::uint64_t  ) {
    qCDebug(lcParts) << "pipewire: no sync done within" << kPipeWireCapSeconds << "s";
    pw_main_loop_quit(static_cast<Probe*>(data)->loop);
}

constexpr pw_core_events kCoreEvents{.version = PW_VERSION_CORE_EVENTS,
                                     .info = nullptr,
                                     .done = &OnDone,
                                     .ping = nullptr,
                                     .error = &OnError,
                                     .remove_id = nullptr,
                                     .bound_id = nullptr,
                                     .add_mem = nullptr,
                                     .remove_mem = nullptr,
                                     .bound_props = nullptr};
constexpr pw_registry_events kRegistryEvents{
    .version = PW_VERSION_REGISTRY_EVENTS, .global = &OnGlobal, .global_remove = nullptr};

void RunProbe(pw_core* core, Probe& probe) {
    pw_loop* loop = pw_main_loop_get_loop(probe.loop);
    spa_hook coreHook{};
    pw_core_add_listener(core, &coreHook, &kCoreEvents, &probe);
    pw_registry* registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
    spa_hook registryHook{};
    spa_source* timer = pw_loop_add_timer(loop, &OnTimeout, &probe);
    if (registry != nullptr && timer != nullptr) {
        pw_registry_add_listener(registry, &registryHook, &kRegistryEvents, &probe);
        probe.seq = pw_core_sync(core, PW_ID_CORE, 0);
        if (probe.seq >= 0) {
            timespec cap{.tv_sec = kPipeWireCapSeconds, .tv_nsec = 0};
            pw_loop_update_timer(loop, timer, &cap, nullptr, false);
            pw_main_loop_run(probe.loop);
        }
        spa_hook_remove(&registryHook);
    }
    if (timer != nullptr) {
        pw_loop_destroy_source(loop, timer);
    }
    if (registry != nullptr) {
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
    }
    spa_hook_remove(&coreHook);
}

void ProbePipeWire(Found& found) {
    static std::once_flag once;
    std::call_once(once, [] { pw_init(nullptr, nullptr); });
    Probe probe{.loop = pw_main_loop_new(nullptr)};
    pw_context* context =
        probe.loop == nullptr ? nullptr : pw_context_new(pw_main_loop_get_loop(probe.loop), nullptr, 0);
    pw_core* core = context == nullptr ? nullptr : pw_context_connect(context, nullptr, 0);
    if (core != nullptr) {
        RunProbe(core, probe);
        pw_core_disconnect(core);
    }
    if (context != nullptr) {
        pw_context_destroy(context);
    }
    if (probe.loop != nullptr) {
        pw_main_loop_destroy(probe.loop);
    }
    qCDebug(lcParts) << "pipewire: connected" << (core != nullptr) << "synced" << probe.done << "session manager"
                     << probe.sessionManager;
    found.pipewire = probe.done;
    found.sessionManager = probe.sessionManager;
}

QVariant AskBus(const QDBusConnection& bus, const QString& method, const QVariantList& args) {
    QDBusMessage call = QDBusMessage::createMethodCall(kBus, kBusPath, kBus, method);
    call.setArguments(args);
    const QDBusMessage reply = bus.call(call, QDBus::Block, kBusTimeoutMs);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        qCDebug(lcParts) << "dbus:" << method << "failed:" << reply.errorName();
        return {};
    }
    return reply.arguments().constFirst();
}

bool HasNotificationServer() {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCDebug(lcParts) << "dbus: no session bus";
        return false;
    }
    if (AskBus(bus, QStringLiteral("NameHasOwner"), {QString(kNotifications)}).toBool()) {
        qCDebug(lcParts) << "dbus: a notification server runs";
        return true;
    }
    const bool activatable =
        AskBus(bus, QStringLiteral("ListActivatableNames"), {}).toStringList().contains(kNotifications);
    qCDebug(lcParts) << "dbus: no notification server runs; activatable" << activatable;
    return activatable;
}

QString ReadOsId() {
    for (const char* path : {"/etc/os-release", "/usr/lib/os-release"}) {
        QFile file(QLatin1StringView{path});
        if (file.open(QIODevice::ReadOnly)) {
            return OsId(file.readAll());
        }
    }
    qCDebug(lcParts) << "os-release: none";
    return {};
}

}  

Found Check(bool emojiFont) {
    Found found;
    ProbePipeWire(found);
    found.notificationServer = HasNotificationServer();
    found.missingTools = MissingTools({});
    found.emojiFont = emojiFont;
    found.osId = ReadOsId();
    return found;
}

}  
