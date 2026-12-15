
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QStringList>
#include <QVariantMap>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/audio/raw.h>
#include <spa/pod/builder.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

#include "src/app/ring_out.h"
#include "src/core/ring.h"

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcRingOut, "haoma.ring")

constexpr QLatin1StringView kService{"org.freedesktop.Notifications"};
constexpr QLatin1StringView kPath{"/org/freedesktop/Notifications"};
constexpr QLatin1StringView kAppName{"Notes"};
constexpr uint kClosedByPerson = 2;
constexpr unsigned char kUrgencyCritical = 2;
constexpr std::size_t kPodBufferSize = 1024;

class Tone {
   public:
    explicit Tone(bool repeat);
    ~Tone();
    Tone(const Tone&) = delete;
    Tone& operator=(const Tone&) = delete;
    Tone(Tone&&) = delete;
    Tone& operator=(Tone&&) = delete;

   private:
    static void OnProcess(void* data);

    const std::vector<std::int16_t> samples_ = ring::Tone(ring::kToneRate);
    const bool repeat_;
    std::size_t at_ = 0;
    pw_thread_loop* loop_;
    pw_stream* stream_ = nullptr;
};

pw_thread_loop* NewLoop() {
    static std::once_flag once;
    std::call_once(once, [] { pw_init(nullptr, nullptr); });
    return pw_thread_loop_new("haoma-ring", nullptr);
}

Tone::Tone(bool repeat) : repeat_(repeat), loop_(NewLoop()) {
    if (loop_ == nullptr) {
        qCDebug(lcRingOut) << "ring: no PipeWire loop; no sound";
        return;
    }
    static const pw_stream_events kEvents = [] {
        pw_stream_events events{};
        events.version = PW_VERSION_STREAM_EVENTS;
        events.process = &OnProcess;
        return events;
    }();
    const std::array<spa_dict_item, 4> items{{
        {PW_KEY_MEDIA_TYPE, "Audio"},
        {PW_KEY_MEDIA_CATEGORY, "Playback"},
        {PW_KEY_MEDIA_ROLE, "Notification"},
        {PW_KEY_NODE_NAME, "haoma-ring"},
    }};
    const spa_dict dict{0, static_cast<std::uint32_t>(items.size()), items.data()};
    stream_ = pw_stream_new_simple(pw_thread_loop_get_loop(loop_), "haoma-ring", pw_properties_new_dict(&dict),
                                   &kEvents, this);
    if (stream_ == nullptr) {
        qCDebug(lcRingOut) << "ring: the PipeWire stream could not be made; no sound";
        return;
    }
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_S16;
    info.rate = ring::kToneRate;
    info.channels = 1;
    std::array<std::uint8_t, kPodBufferSize> buffer{};
    spa_pod_builder builder{};
    spa_pod_builder_init(&builder, buffer.data(), static_cast<std::uint32_t>(buffer.size()));
    std::array<const spa_pod*, 1> params{spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};
    using FlagBits = std::underlying_type_t<pw_stream_flags>;
    const auto flags = std::bit_cast<pw_stream_flags>(static_cast<FlagBits>(
        static_cast<FlagBits>(PW_STREAM_FLAG_AUTOCONNECT) | static_cast<FlagBits>(PW_STREAM_FLAG_MAP_BUFFERS)));
    const int res = pw_stream_connect(stream_, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params.data(),
                                      static_cast<std::uint32_t>(params.size()));
    if (res < 0 || pw_thread_loop_start(loop_) < 0) {
        qCDebug(lcRingOut) << "ring: the PipeWire stream did not start, code" << res << "; no sound";
        return;
    }
    qCDebug(lcRingOut) << "ring: sound on," << (repeat ? "again until stopped" : "once");
}

Tone::~Tone() {
    if (loop_ != nullptr) {
        pw_thread_loop_stop(loop_);
    }
    if (stream_ != nullptr) {
        pw_stream_destroy(stream_);
    }
    if (loop_ != nullptr) {
        pw_thread_loop_destroy(loop_);
    }
    qCDebug(lcRingOut) << "ring: sound off";
}

void Tone::OnProcess(void* data) {
    auto* tone = static_cast<Tone*>(data);
    pw_buffer* buffer = pw_stream_dequeue_buffer(tone->stream_);
    if (buffer == nullptr) {
        return;
    }
    const std::span<spa_data> datas(buffer->buffer->datas, buffer->buffer->n_datas);
    if (!datas.empty() && datas[0].data != nullptr && datas[0].chunk != nullptr) {
        spa_data& data0 = datas[0];
        std::size_t count = data0.maxsize / sizeof(std::int16_t);
        if (buffer->requested != 0) {
            count = std::min<std::size_t>(count, buffer->requested);
        }
        const std::span<std::int16_t> out(static_cast<std::int16_t*>(data0.data), count);
        for (std::int16_t& sample : out) {
            if (tone->at_ == tone->samples_.size() && tone->repeat_) {
                tone->at_ = 0;
            }
            sample = tone->at_ < tone->samples_.size() ? tone->samples_[tone->at_++] : std::int16_t{0};
        }
        data0.chunk->offset = 0;
        data0.chunk->stride = sizeof(std::int16_t);
        data0.chunk->size = static_cast<std::uint32_t>(count * sizeof(std::int16_t));
    }
    pw_stream_queue_buffer(tone->stream_, buffer);
}

class LinuxRingOut final : public RingOut {
    Q_OBJECT

   public:
    LinuxRingOut();
    ~LinuxRingOut() override;
    LinuxRingOut(const LinuxRingOut&) = delete;
    LinuxRingOut& operator=(const LinuxRingOut&) = delete;
    LinuxRingOut(LinuxRingOut&&) = delete;
    LinuxRingOut& operator=(LinuxRingOut&&) = delete;

    void Show(const ring::Plan& plan) override;
    void Stop() override;

   private slots:
    void OnActionInvoked(uint id, const QString& key);
    void OnClosed(uint id, uint reason);
    void OnActivationToken(uint id, const QString& token);

   private:
    void Notify(const ring::Plan& plan);
    void Close();
    void CloseId(uint id);

    QDBusConnection bus_ = QDBusConnection::sessionBus();
    std::optional<ring::Plan> shown_;
    uint id_ = 0;
    bool acted_ = false;
    QByteArray token_;
    std::uint64_t asked_ = 0;
    std::map<std::uint64_t, QDBusPendingCallWatcher*> pending_;
    std::unique_ptr<Tone> tone_;
};

LinuxRingOut::LinuxRingOut() {
    const bool action = bus_.connect(kService, kPath, kService, QStringLiteral("ActionInvoked"), this,
                                     SLOT(OnActionInvoked(uint, QString)));
    const bool closed = bus_.connect(kService, kPath, kService, QStringLiteral("NotificationClosed"), this,
                                     SLOT(OnClosed(uint, uint)));
    const bool token = bus_.connect(kService, kPath, kService, QStringLiteral("ActivationToken"), this,
                                    SLOT(OnActivationToken(uint, QString)));
    if (!action || !closed || !token) {
        qCDebug(lcRingOut) << "ring: no session bus; no banner";
    }
}

LinuxRingOut::~LinuxRingOut() { LinuxRingOut::Stop(); }

void LinuxRingOut::Show(const ring::Plan& plan) {
    if (shown_ == plan) {
        return;
    }
    if (!shown_ || shown_->callId != plan.callId || shown_->loop != plan.loop) {
        tone_.reset();
        tone_ = std::make_unique<Tone>(plan.loop);
    }
    Close();
    shown_ = plan;
    Notify(plan);
}

void LinuxRingOut::Stop() {
    ++asked_;
    shown_.reset();
    tone_.reset();
    Close();
}

void LinuxRingOut::Notify(const ring::Plan& plan) {
    QStringList actions{QStringLiteral("default"), QString()};
    if (plan.buttons) {
        actions << QStringLiteral("decline") << QStringLiteral("Decline");
        if (!plan.declineOnly) {
            actions << QStringLiteral("answer") << QStringLiteral("Answer");
        }
    }
    const QVariantMap hints{{QStringLiteral("urgency"), QVariant::fromValue(kUrgencyCritical)},
                            {QStringLiteral("suppress-sound"), true}};
    const QString body =
        plan.label.isEmpty() ? QString() : QStringLiteral("%1 is calling").arg(plan.label.toHtmlEscaped());
    QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("Notify"));
    call << QString(kAppName) << uint{0} << QString()
         << (plan.video ? QStringLiteral("Incoming video call") : QStringLiteral("Incoming audio call")) << body
         << actions << hints << std::int32_t{0};
    const std::uint64_t ask = ++asked_;
    auto* watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call), this);
    pending_.emplace(ask, watcher);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, ask](QDBusPendingCallWatcher* done) {
        pending_.erase(ask);
        done->deleteLater();
        const QDBusPendingReply<uint> reply = *done;
        if (reply.isError()) {
            qCDebug(lcRingOut).noquote() << "ring: no banner:" << reply.error().message();
            return;
        }
        if (ask != asked_) {
            qCDebug(lcRingOut) << "ring: a late banner" << reply.value() << "closed";
            CloseId(reply.value());
            return;
        }
        id_ = reply.value();
        qCDebug(lcRingOut) << "ring: banner" << id_ << "shown";
    });
}

void LinuxRingOut::Close() {
    if (id_ != 0) {
        CloseId(id_);
    }
    id_ = 0;
    acted_ = false;
    token_.clear();
}

void LinuxRingOut::CloseId(uint id) {
    QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("CloseNotification"));
    call << id;
    bus_.asyncCall(call);
}

void LinuxRingOut::OnActionInvoked(uint id, const QString& key) {
    if (id == 0 || id != id_ || !shown_) {
        return;
    }
    acted_ = true;
    const QString callId = shown_->callId;
    const QByteArray token = token_;
    qCDebug(lcRingOut).noquote() << "ring: banner" << id << "action" << key;
    if (key == QLatin1StringView("answer")) {
        emit AnswerWanted(callId);
        emit WindowWanted(token);
    } else if (key == QLatin1StringView("decline")) {
        emit DeclineWanted(callId);
    } else if (key == QLatin1StringView("default")) {
        emit WindowWanted(token);
    }
}

void LinuxRingOut::OnActivationToken(uint id, const QString& token) {
    if (id != 0 && id == id_) {
        token_ = token.toUtf8();
    }
}

void LinuxRingOut::OnClosed(uint id, uint reason) {
    if (id == 0 || id != id_) {
        return;
    }
    qCDebug(lcRingOut) << "ring: banner" << id << "closed, reason" << reason;
    id_ = 0;
    if (reason == kClosedByPerson && !acted_ && shown_) {
        emit SilenceWanted(shown_->callId);
    }
}

}  

std::unique_ptr<RingOut> RingOut::Make() { return std::make_unique<LinuxRingOut>(); }

}  

#include "ring_out_linux.moc"
