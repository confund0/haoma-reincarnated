
#include "src/core/calls.h"

#include <QJsonArray>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <chrono>
#include <cmath>

#include "src/core/contacts.h"
#include "src/core/peers.h"

namespace haoma::desktop::calls {
namespace {

Q_LOGGING_CATEGORY(lcCalls, "haoma.calls")

constexpr std::string_view kCodeUnknownCall = "unknown_call";
constexpr std::string_view kCodeIllegalState = "illegal_state";
constexpr std::string_view kCodeNotReady = "not_ready";
constexpr std::string_view kFailNoAnswer = "no_answer";
constexpr std::string_view kFailAnsweredElsewhere = "answered_elsewhere";
constexpr std::string_view kSideMic = "mic";
constexpr std::string_view kSideSpk = "spk";
constexpr std::string_view kSideCam = "cam";
constexpr std::string_view kSideVid = "vid";
constexpr std::string_view kTypeStats = "stats";
constexpr std::string_view kTypeWarn = "warn";
constexpr std::string_view kTypeError = "error";
constexpr std::string_view kTypeVideoMute = "video_mute";
constexpr std::string_view kTypeVideoUnmute = "video_unmute";
constexpr std::string_view kReasonCaptureOpen = "video_capture_open";
constexpr std::string_view kReasonCaptureReopen = "video_capture_reopen";
constexpr qint64 kSampleBadMs = 5000;
constexpr qint64 kSampleWarnMs = 2000;
constexpr double kJitterBadMs = 200;
constexpr double kJitterWarnMs = 80;
constexpr qint64 kDeadSampleMs = 5000;
constexpr qint64 kDeadEndMs = 10000;

QString Q(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Text(const QJsonObject& obj, const char* key) { return obj.value(QLatin1StringView(key)).toString(); }

qint64 Number(const QJsonObject& obj, const char* key) {
    return obj.value(QLatin1StringView(key)).toInteger();
}

CallEntry EntryOf(const QJsonObject& obj) {
    CallEntry entry;
    entry.callId = Text(obj, "call_id");
    if (entry.callId.isEmpty()) {
        return entry;
    }
    entry.chatId = Text(obj, "chat_id");
    entry.peerId = Text(obj, "peer_id");
    entry.direction = Text(obj, "direction");
    entry.status = Text(obj, "status");
    for (const QJsonValue& value : obj.value(QLatin1StringView("modalities")).toArray()) {
        entry.modalities.append(value.toString());
    }
    entry.startedAt = Number(obj, "started_at");
    entry.updatedAt = Number(obj, "updated_at");
    entry.endedAt = Number(obj, "ended_at");
    entry.failReason = Text(obj, "fail_reason");
    return entry;
}

const CallEntry* LiveInChat(const CallsPart& part, const QString& chatId) {
    const auto found = std::ranges::find_if(part.live, [&](const CallEntry& entry) { return entry.chatId == chatId; });
    return found == part.live.end() ? nullptr : &*found;
}

QString StartRefusal(const Store& store, const QString& chatId) {
    const bool startOut = std::ranges::any_of(
        store.calls.asks, [&](const CallAsk& ask) { return ask.callId.isEmpty() && ask.chatId == chatId; });
    if (startOut || LiveInChat(store.calls, chatId) != nullptr) {
        return Q(kWordsBusyChat);
    }
    const auto chat = std::ranges::find_if(store.chats.rows, [&](const ChatEntry& row) { return row.chatId == chatId; });
    if (chat != store.chats.rows.end() && !chat->peerId.isEmpty()) {
        const PeerEntry* peer = peers::Find(store, chat->peerId);
        if (peer != nullptr && contacts::Retired(*peer)) {
            return Q(kWordsRetired);
        }
    }
    return {};
}

std::string_view FailWords(const QString& action) {
    if (action == Q(kActionReject)) {
        return kWordsNoDecline;
    }
    if (action == Q(kActionEnd)) {
        return kWordsNoEnd;
    }
    return kWordsNoAnswer;
}

std::string_view ControlFailWords(const QString& action) {
    if (action == Q(kControlVideoMute)) {
        return kWordsNoCameraOff;
    }
    if (action == Q(kControlVideoUnmute)) {
        return kWordsNoCameraOn;
    }
    return action == Q(kControlUnmute) ? kWordsNoUnmute : kWordsNoMute;
}

bool SetError(CallsPart& part, const CallError& error) {
    part.error.callId = error.callId;
    part.error.chatId = error.chatId;
    part.error.words = error.words;
    ++part.error.count;
    return true;
}

void Status(CallsPart& part, const QString& words) {
    qCDebug(lcCalls).noquote() << "status:" << words;
    part.statusWords = words;
    ++part.statusCount;
}

QString StatusWords(const CallEntry& call, const CallEntry* prior) {
    const QString who = contacts::ShortId(call.peerId);
    const QString& status = call.status;
    const bool incoming = call.direction == QLatin1StringView("in");
    if (incoming) {
        if (status == QLatin1StringView("ringing")) {
            return QStringLiteral("ringing — incoming call from %1").arg(who);
        }
        if (status == QLatin1StringView("accepted")) {
            return QStringLiteral("connected — call with %1").arg(who);
        }
        if (status == QLatin1StringView("rejected")) {
            return QStringLiteral("call from %1 ended (declined)").arg(who);
        }
        if (status == QLatin1StringView("ended")) {
            if (call.failReason == Q(kFailAnsweredElsewhere)) {
                return QStringLiteral("call from %1 answered on another device").arg(who);
            }
            if (prior != nullptr && prior->status == Q(kStatusRinging)) {
                return QStringLiteral("missed call from %1").arg(who);
            }
            return QStringLiteral("call from %1 ended").arg(who);
        }
        if (status == QLatin1StringView("failed")) {
            return QStringLiteral("call from %1 failed: %2").arg(who, call.failReason);
        }
        return {};
    }
    if (status == QLatin1StringView("accepted")) {
        return QStringLiteral("connected — %1 answered").arg(who);
    }
    if (status == QLatin1StringView("rejected")) {
        return QStringLiteral("%1 declined: %2")
            .arg(who, call.failReason.isEmpty() ? QStringLiteral("declined") : call.failReason);
    }
    if (status == QLatin1StringView("ended")) {
        return QStringLiteral("call with %1 ended").arg(who);
    }
    if (status == QLatin1StringView("failed")) {
        if (call.failReason == Q(kFailNoAnswer)) {
            return QStringLiteral("no answer from %1").arg(who);
        }
        return QStringLiteral("outgoing call to %1 failed: %2").arg(who, call.failReason);
    }
    return {};  
}

bool AcceptedIn(const CallsPart& part) {
    return std::ranges::any_of(part.live, [](const CallEntry& entry) { return entry.status == Q(kStatusAccepted); });
}

void DropCall(CallsPart& part, const QString& callId) {
    part.muted.remove(callId);
    part.videoMuted.remove(callId);
    part.cameraFailed.remove(callId);
    part.reopenFailed.remove(callId);
    part.streams.remove(callId);
    part.deadSince.remove(callId);
    part.autoEnds.removeAll(callId);
    part.warned.remove(callId);
    part.vidUnix.remove(callId);
    part.camUnix.remove(callId);
    part.peerCameraOff.remove(callId);
    part.clockSamples.remove(callId);
    part.silenced.remove(callId);
    if (!AcceptedIn(part)) {
        AudioDevices kept;
        kept.moves = part.route.moves;
        kept.volumes = part.route.volumes;
        part.route = kept;
    }
}

std::optional<AudioSide> SideOf(const QJsonObject& line, const char* key) {
    const QJsonValue value = line.value(QLatin1StringView(key));
    if (!value.isObject()) {
        return std::nullopt;
    }
    const QJsonObject side = value.toObject();
    return AudioSide{.id = Text(side, "id"),
                     .volume = side.value(QLatin1StringView("volume")).toDouble(),
                     .mute = side.value(QLatin1StringView("mute")).toBool()};
}

std::optional<StreamVolume> StreamOf(const QJsonObject& body, const char* key) {
    const QJsonValue value = body.value(QLatin1StringView(key));
    if (!value.isObject()) {
        return std::nullopt;
    }
    const QJsonObject stream = value.toObject();
    return StreamVolume{.volume = stream.value(QLatin1StringView("volume")).toDouble(),
                        .mute = stream.value(QLatin1StringView("mute")).toBool()};
}

QList<AudioDevice> LinesOf(const QJsonObject& body) {
    QList<AudioDevice> lines;
    for (const QJsonValue& value : body.value(QLatin1StringView("devices")).toArray()) {
        const QJsonObject line = value.toObject();
        lines.append({.id = Text(line, "id"),
                      .name = Text(line, "name"),
                      .kind = Text(line, "kind"),
                      .out = SideOf(line, "out"),
                      .in = SideOf(line, "in")});
    }
    return lines;
}

QList<CameraLine> CamerasOf(const QJsonObject& body) {
    QList<CameraLine> cameras;
    for (const QJsonValue& value : body.value(QLatin1StringView("cameras")).toArray()) {
        const QJsonObject camera = value.toObject();
        cameras.append({.id = Text(camera, "id"), .name = Text(camera, "name")});
    }
    return cameras;
}

QString NameIn(const AudioDevices& route, const QString& stream, const QString& sideId) {
    if (stream == Q(kRouteCam)) {
        for (const CameraLine& camera : route.cameras) {
            if (camera.id == sideId) {
                return camera.name;
            }
        }
        return {};
    }
    const AudioDevice* line = LineOf(route, {.stream = stream, .device = sideId});
    return line == nullptr ? QString() : line->name;
}

const QString& CurrentIn(const AudioDevices& route, const QString& stream) {
    if (stream == Q(kRouteCam)) {
        return route.camera;
    }
    return stream == Q(kRouteSpk) ? route.speaker : route.mic;
}

const std::optional<StreamVolume>& StreamIn(const AudioDevices& route, const QString& stream) {
    return stream == Q(kRouteSpk) ? route.spkStream : route.micStream;
}

bool RouteLanded(const AudioDevices& route) { return CurrentIn(route, route.wanted.stream) == route.wanted.device; }

bool VolumeLanded(const AudioDevices& route) {
    constexpr double kSame = 1e-3;
    const std::optional<StreamVolume>& stream = StreamIn(route, route.volume.stream);
    return stream.has_value() && std::abs(stream->volume - route.volume.volume) < kSame;
}

void LogLanded(AudioDevices& route, qint64 nowMs) {
    if (route.wantedAtMs != 0 && RouteLanded(route)) {
        qCInfo(lcCalls).noquote() << "route landed:" << route.wanted.stream << "on"
                                  << NameIn(route, route.wanted.stream, route.wanted.device) << "after"
                                  << nowMs - route.wantedAtMs << "ms";
        route.wantedAtMs = 0;
    }
    if (route.volumeAtMs != 0 && VolumeLanded(route)) {
        qCDebug(lcCalls).noquote() << "volume landed:" << route.volume.stream << "at" << route.volume.volume << "after"
                                  << nowMs - route.volumeAtMs << "ms";
        route.volumeAtMs = 0;
    }
}

bool LogLate(AudioDevices& route, qint64 nowMs) {
    bool changed = false;
    if (route.wantedAtMs != 0 && nowMs - route.wantedAtMs > kReadBackMs) {
        qCInfo(lcCalls).noquote() << "route not seen after" << kReadBackMs << "ms:" << route.wanted.stream << "to"
                                  << NameIn(route, route.wanted.stream, route.wanted.device);
        route.wantedAtMs = 0;
        changed = true;
    }
    if (route.volumeAtMs != 0 && nowMs - route.volumeAtMs > kReadBackMs) {
        qCInfo(lcCalls).noquote() << "volume not seen after" << kReadBackMs << "ms:" << route.volume.stream << "at"
                                  << route.volume.volume;
        route.volumeAtMs = 0;
        changed = true;
    }
    return changed;
}

bool FramesInStopped(const StreamSide& side) {
    return side.hasPrev && side.prevFramesIn != 0 && side.framesIn == side.prevFramesIn;
}

bool FramesOutStopped(const StreamSide& side) {
    return side.hasPrev && side.prevFramesOut != 0 && side.framesOut <= side.prevFramesOut;
}

}  

bool IsTerminal(const QString& status) {
    return status == QLatin1StringView("rejected") || status == QLatin1StringView("ended") ||
           status == QLatin1StringView("failed");
}

bool AskStart(Store& store, const QJsonObject& args) {
    const QString chatId = Text(args, "chat_id");
    const QString why = StartRefusal(store, chatId);
    if (why.isEmpty()) {
        qCDebug(lcCalls) << "start: chat" << contacts::ShortId(chatId) << "may call";
        return false;
    }
    qCDebug(lcCalls).noquote() << "start: chat" << contacts::ShortId(chatId) << "refused:" << why;
    return SetError(store.calls, {.callId = {}, .chatId = chatId, .words = why});
}

std::optional<QJsonObject> StartPayload(const Store& store, const QJsonObject& args) {
    const QString chatId = Text(args, "chat_id");
    if (chatId.isEmpty() || !StartRefusal(store, chatId).isEmpty()) {
        return std::nullopt;
    }
    QJsonArray modalities{Q(kModalityAudio)};
    if (args.value(QLatin1StringView("video")).toBool()) {
        modalities.append(Q(kModalityVideo));
    }
    return QJsonObject{{QLatin1StringView("chat_id"), chatId}, {QLatin1StringView("modalities"), modalities}};
}

std::optional<QJsonObject> RespondPayload(const Store& store, const Respond& respond) {
    const CallsPart& part = store.calls;
    if (!part.live.contains(respond.callId)) {
        qCDebug(lcCalls) << "respond: call" << respond.callId << "is not live; nothing sent";
        return std::nullopt;
    }
    if (respond.action == kActionEnd && part.endSent.contains(respond.callId)) {
        qCDebug(lcCalls) << "respond: an end for call" << respond.callId << "is out already; nothing sent";
        return std::nullopt;
    }
    if (respond.action != kActionEnd) {
        const CallEntry& row = *part.live.constFind(respond.callId);
        const bool asked = std::ranges::any_of(part.asks, [&](const CallAsk& ask) { return ask.callId == respond.callId; });
        if (row.direction != QLatin1StringView("in") || row.status != Q(kStatusRinging) || asked) {
            qCDebug(lcCalls).noquote() << "respond:" << Q(respond.action) << "for call" << respond.callId << "status"
                                       << row.status << (asked ? "with a request out" : "") << "; nothing sent";
            return std::nullopt;
        }
    }
    QJsonObject payload{{QLatin1StringView("call_id"), respond.callId},
                        {QLatin1StringView("action"), Q(respond.action)}};
    if (!respond.reason.empty()) {
        payload.insert(QLatin1StringView("reason"), Q(respond.reason));
    }
    return payload;
}

void Sent(Store& store, const Written& written) {
    CallsPart& part = store.calls;
    CallAsk ask;
    ask.callId = Text(written.payload, "call_id");
    ask.action = Text(written.payload, "action");
    ask.automatic = Text(written.payload, "reason") == Q(kReasonAutoHangup);
    ask.chatId = ask.callId.isEmpty() ? Text(written.payload, "chat_id") : part.live.value(ask.callId).chatId;
    if (written.requestId.isEmpty()) {
        qCDebug(lcCalls) << "request for call" << ask.callId << "chat" << contacts::ShortId(ask.chatId)
                         << "not written";
        return;
    }
    qCDebug(lcCalls) << "request" << written.requestId << "action" << (ask.action.isEmpty() ? "start" : ask.action)
                     << "call" << ask.callId;
    if (ask.action == Q(kControlVideoMute) || ask.action == Q(kControlVideoUnmute)) {
        part.reopenFailed.remove(ask.callId);
    }
    if (ask.action == Q(kActionEnd)) {
        part.endSent.insert(ask.callId);
        if (!part.held.verb.isEmpty()) {
            part.held.waits.insert(written.requestId);
        }
    }
    part.asks.insert(written.requestId, ask);
}

bool TakeStarted(Store& store, const QString& requestId, const QJsonObject& body) {
    CallsPart& part = store.calls;
    part.asks.remove(requestId);
    const CallEntry entry = EntryOf(body.value(QLatin1StringView("call")).toObject());
    if (entry.callId.isEmpty()) {
        qCDebug(lcCalls) << "call_started" << requestId << "has no call; dropped";
        return true;
    }
    if (part.live.contains(entry.callId) || part.terminal.contains(entry.callId)) {
        qCDebug(lcCalls) << "call_started" << requestId << "call" << entry.callId << "known already";
        return true;
    }
    if (IsTerminal(entry.status)) {
        qCDebug(lcCalls) << "call_started" << requestId << "call" << entry.callId << "ended:" << entry.status;
        DropCall(part, entry.callId);
        part.terminal.insert(entry.callId);
        return true;
    }
    qCDebug(lcCalls) << "call_started" << requestId << "call" << entry.callId << entry.status;
    part.live.insert(entry.callId, entry);
    return true;
}

bool TakeResponded(Store& store, const QString& requestId) {
    CallsPart& part = store.calls;
    const bool asked = part.asks.remove(requestId) > 0;
    const bool waited = part.held.waits.remove(requestId);
    qCDebug(lcCalls) << "call_responded" << requestId << (waited ? "; the hold waits for it no more" : "");
    return asked || waited;
}

bool TakeState(Store& store, const QJsonObject& body) {
    CallsPart& part = store.calls;
    const CallEntry entry = EntryOf(body.value(QLatin1StringView("call")).toObject());
    if (entry.callId.isEmpty()) {
        qCDebug(lcCalls) << "state push has no call; dropped";
        return false;
    }
    if (part.terminal.contains(entry.callId)) {
        qCDebug(lcCalls) << "state push for ended call" << entry.callId << entry.status << "; dropped";
        return false;
    }
    const bool known = part.live.contains(entry.callId);
    const CallEntry prior = part.live.value(entry.callId);
    qCDebug(lcCalls) << "state call" << entry.callId << "dir" << entry.direction << "status" << entry.status
                     << "prior" << (known ? prior.status : QStringLiteral("none")) << "reason" << entry.failReason;
    if (IsTerminal(entry.status)) {
        part.live.remove(entry.callId);
        DropCall(part, entry.callId);
        part.terminal.insert(entry.callId);
    } else {
        part.live.insert(entry.callId, entry);
    }
    const QString words = StatusWords(entry, known ? &prior : nullptr);
    if (!words.isEmpty()) {
        Status(part, words);
    }
    return true;
}

bool Refused(Store& store, const Refusal& refusal) {
    CallsPart& part = store.calls;
    const auto found = part.asks.constFind(refusal.requestId);
    if (found == part.asks.cend()) {
        return false;
    }
    const CallAsk ask = *found;
    part.asks.erase(found);
    part.held.waits.remove(refusal.requestId);
    const bool start = ask.callId.isEmpty();
    qCDebug(lcCalls) << (start ? "start_call" : "respond_call") << refusal.requestId << "call" << ask.callId
                     << "refused, code" << refusal.code;
    const bool end = ask.action == Q(kActionEnd);
    const bool wordless = end && (ask.automatic || part.terminal.contains(ask.callId));
    const bool illegal = refusal.code == Q(kCodeIllegalState);
    const bool gone = !start && (refusal.code == Q(kCodeUnknownCall) || (illegal && end));
    if (end && !gone) {
        part.endSent.remove(ask.callId);
    }
    QString words;
    if (gone || (!start && illegal)) {
        words = Q(kWordsEnded);
    }
    if (gone) {
        if (part.live.remove(ask.callId) > 0) {
            qCDebug(lcCalls) << "call" << ask.callId << "dropped: haoma has no such live call";
        }
        DropCall(part, ask.callId);
        part.terminal.insert(ask.callId);
    } else if (!words.isEmpty()) {
        qCDebug(lcCalls) << "call" << ask.callId << "kept: illegal_state to" << ask.action;
    } else if (refusal.code == Q(kCodeNotReady)) {
        words = Q(kWordsNotReady);
    } else {
        words = Q(start ? kWordsNoStart : FailWords(ask.action));
    }
    if (wordless) {
        qCDebug(lcCalls) << "call" << ask.callId << (ask.automatic ? "auto end" : "end of an ended call")
                         << "refused; no words";
        return true;
    }
    return SetError(part, {.callId = ask.callId, .chatId = ask.chatId, .words = words});
}

std::optional<QJsonObject> MutePayload(const Store& store, const QJsonObject& args) {
    const CallsPart& part = store.calls;
    const QString callId = Text(args, "call_id");
    const auto found = part.live.constFind(callId);
    if (found == part.live.cend() || found->status != Q(kStatusAccepted)) {
        qCDebug(lcCalls) << "mute: call" << callId << "is not live and accepted; nothing sent";
        return std::nullopt;
    }
    const std::string_view action = part.muted.contains(callId) ? kControlUnmute : kControlMute;
    return QJsonObject{{QLatin1StringView("call_id"), callId}, {QLatin1StringView("action"), Q(action)}};
}

std::optional<QJsonObject> CameraPayload(const Store& store, const QJsonObject& args) {
    const CallsPart& part = store.calls;
    const QString callId = Text(args, "call_id");
    const auto found = part.live.constFind(callId);
    if (found == part.live.cend() || found->status != Q(kStatusAccepted) ||
        !found->modalities.contains(Q(kModalityVideo)) || part.cameraFailed.contains(callId)) {
        qCDebug(lcCalls) << "camera: call" << callId << "is not a live accepted video call with a camera; nothing sent";
        return std::nullopt;
    }
    const std::string_view action = part.videoMuted.contains(callId) ? kControlVideoUnmute : kControlVideoMute;
    return QJsonObject{{QLatin1StringView("call_id"), callId}, {QLatin1StringView("action"), Q(action)}};
}

bool TakeControlled(Store& store, const QString& requestId, const QJsonObject& body) {
    CallsPart& part = store.calls;
    part.asks.remove(requestId);
    const QString callId = Text(body, "call_id");
    const QString action = Text(body, "action");
    if (!part.live.contains(callId)) {
        qCDebug(lcCalls) << "call_controlled" << requestId << "call" << callId << "not live; dropped";
        return false;
    }
    qCDebug(lcCalls) << "call_controlled" << requestId << "call" << callId << action;
    const bool video = action == Q(kControlVideoMute) || action == Q(kControlVideoUnmute);
    QSet<QString>& flags = video ? part.videoMuted : part.muted;
    const bool off = action == Q(video ? kControlVideoMute : kControlMute);
    if (video && !off && part.reopenFailed.remove(callId)) {
        qCDebug(lcCalls) << "call" << callId << "camera-on failed before the reply; camera stays off";
        return false;
    }
    if (off == flags.contains(callId)) {
        return false;
    }
    if (off) {
        flags.insert(callId);
    } else {
        flags.remove(callId);
    }
    return true;
}

bool ControlRefused(Store& store, const Refusal& refusal) {
    CallsPart& part = store.calls;
    const auto found = part.asks.constFind(refusal.requestId);
    if (found == part.asks.cend()) {
        return false;
    }
    const CallAsk ask = *found;
    part.asks.erase(found);
    qCDebug(lcCalls) << "call_control" << refusal.requestId << "call" << ask.callId << ask.action
                     << "refused, code" << refusal.code;
    if (!part.live.contains(ask.callId)) {
        return false;
    }
    QString words;
    if (refusal.code == Q(kCodeUnknownCall)) {
        words = Q(kWordsEnded);
        part.live.remove(ask.callId);
        DropCall(part, ask.callId);
        part.terminal.insert(ask.callId);
        qCDebug(lcCalls) << "call" << ask.callId << "dropped: haoma has no such live call";
    } else if (refusal.code == Q(kCodeNotReady)) {
        words = Q(kWordsNotReady);
    } else {
        words = Q(ControlFailWords(ask.action));
    }
    return SetError(part, {.callId = ask.callId, .chatId = ask.chatId, .words = words});
}

StreamSide Next(const std::optional<StreamSide>& prev, const QJsonObject& body, qint64 nowMs) {
    StreamSide side;
    side.lastSampleMs = nowMs;
    side.framesOut = Number(body, "frames_out");
    side.framesIn = Number(body, "frames_in");
    side.jitterMs = body.value(QLatin1StringView("jitter_ms")).toDouble();
    side.hasPrev = prev.has_value();
    const StreamSide last = prev.value_or(side);
    side.prevFramesOut = last.framesOut;
    side.prevFramesIn = last.framesIn;
    return side;
}

bool TakeStreamEvent(Store& store, const StreamEvent& event) {
    CallsPart& part = store.calls;
    const QString callId = Text(event.body, "call_id");
    const QString side = Text(event.body, "side");
    const QString type = Text(event.body, "type");
    if (!part.live.contains(callId)) {
        qCDebug(lcCalls) << "stream event" << side << type << "for call" << callId << "not live; dropped";
        return false;
    }
    if (side == Q(kSideCam) && (type == Q(kTypeVideoMute) || type == Q(kTypeVideoUnmute))) {
        const bool off = type == Q(kTypeVideoMute);
        if (part.peerCameraOff.contains(callId) == off) {
            return false;
        }
        if (off) {
            part.peerCameraOff.insert(callId);
        } else {
            part.peerCameraOff.remove(callId);
        }
        qCDebug(lcCalls) << "call" << callId << "peer camera" << (off ? "off" : "on");
        return true;
    }
    if (type == Q(kTypeStats)) {
        if (side != Q(kSideMic) && side != Q(kSideSpk)) {
            return false;
        }
        CallStream& stream = part.streams[callId];
        std::optional<StreamSide>& slot = side == Q(kSideMic) ? stream.mic : stream.spk;
        slot = Next(slot, event.body, event.nowMs);
        return false;
    }
    const QString reason = Text(event.body, "reason");
    const bool warning = type == Q(kTypeWarn) || type == Q(kTypeError);
    const bool reopen = reason == Q(kReasonCaptureReopen);
    if (side == Q(kSideCam) && type == Q(kTypeError) && (reopen || reason == Q(kReasonCaptureOpen))) {
        qCDebug(lcCalls) << "stream event call" << callId << side << type << reason;
        if (reopen) {
            part.reopenFailed.insert(callId);
        }
        QSet<QString>& flags = reopen ? part.videoMuted : part.cameraFailed;
        if (flags.contains(callId)) {
            return false;
        }
        flags.insert(callId);
        return true;
    }
    if (!warning) {
        qCDebug(lcCalls) << "stream event call" << callId << side << type << reason;
        return false;
    }
    QSet<QString>& seen = part.warned[callId];
    const QString key = side + QLatin1Char(' ') + reason;
    if (!seen.contains(key)) {
        seen.insert(key);
        const bool known = side == Q(kSideMic) || side == Q(kSideSpk) || side == Q(kSideCam) || side == Q(kSideVid);
        qCWarning(lcCalls).noquote() << "call" << contacts::ShortId(callId) << "streamer"
                                     << (known ? side : QStringLiteral("other")) << type;
    }
    qCDebug(lcCalls) << "stream event call" << callId << side << type << "reason" << reason;
    return false;
}

bool TakeRawTransport(Store& store, const QJsonObject& body) {
    CallsPart& part = store.calls;
    const QString callId = Text(body, "call_id");
    const QString side = Text(body, "side");
    const QString name = Text(body, "raw_unix");
    const bool cam = side == Q(kSideCam);
    QHash<QString, QString>& names = cam ? part.camUnix : part.vidUnix;
    if ((!cam && side != Q(kSideVid)) || name.isEmpty() || part.terminal.contains(callId) || names.contains(callId)) {
        qCDebug(lcCalls) << "raw transport" << side << "for call" << callId << "dropped";
        return false;
    }
    names.insert(callId, name);
    qCDebug(lcCalls) << "raw transport" << side << "for call" << callId << "name" << name;
    return true;
}

bool TakeClockSample(Store& store, const QJsonObject& body) {
    CallsPart& part = store.calls;
    const QString callId = Text(body, "call_id");
    if (!part.live.contains(callId)) {
        qCDebug(lcCalls) << "clock sample for call" << callId << "dropped: not live";
        return false;
    }
    if (!part.clockSamples.contains(callId)) {
        qCDebug(lcCalls) << "first clock sample for call" << callId;
    }
    const auto steady = std::chrono::steady_clock::now().time_since_epoch();
    part.clockSamples.insert(
        callId, ClockSample{.localNs = Number(body, "local_ns"),
                            .senderPtsNs = Number(body, "sender_pts_ns"),
                            .receivedNs = std::chrono::duration_cast<std::chrono::nanoseconds>(steady).count()});
    return false;
}

Health HealthOf(const std::optional<StreamSide>& side, Side which, qint64 nowMs) {
    if (!side.has_value()) {
        return Health::Bad;
    }
    const StreamSide sample = side.value_or(StreamSide{});
    const qint64 age = nowMs - sample.lastSampleMs;
    if (which == Side::Mic) {
        if (age > kSampleBadMs) {
            return Health::Bad;
        }
        return age > kSampleWarnMs || FramesOutStopped(sample) ? Health::Warn : Health::Ok;
    }
    if (age > kSampleBadMs || sample.jitterMs > kJitterBadMs || FramesInStopped(sample)) {
        return Health::Bad;
    }
    return age > kSampleWarnMs || sample.jitterMs > kJitterWarnMs ? Health::Warn : Health::Ok;
}

bool Tick(Store& store, qint64 nowMs) {
    CallsPart& part = store.calls;
    bool changed = LogLate(part.route, nowMs);
    if (!store.session.haomaConnected) {
        return changed;
    }
    const QStringList ids = part.live.keys();
    for (const QString& callId : ids) {
        if (part.endSent.contains(callId) || part.live.value(callId).status != Q(kStatusAccepted)) {
            continue;
        }
        const CallStream stream = part.streams.value(callId);
        if (!stream.mic.has_value() || !stream.spk.has_value()) {
            continue;
        }
        const StreamSide mic = stream.mic.value_or(StreamSide{});
        const StreamSide spk = stream.spk.value_or(StreamSide{});
        const bool stale = nowMs - mic.lastSampleMs > kDeadSampleMs && nowMs - spk.lastSampleMs > kDeadSampleMs;
        const bool silent = FramesInStopped(spk);
        const char* why = silent ? "peer-silent" : "bilateral-stale";
        const auto since = part.deadSince.constFind(callId);
        const bool known = since != part.deadSince.cend();
        if (!stale && !silent) {
            if (known) {
                part.deadSince.erase(since);
                qCInfo(lcCalls).noquote() << "dead call cleared: call" << contacts::ShortId(callId);
                changed = true;
            }
            continue;
        }
        if (!known) {
            part.deadSince.insert(callId, nowMs);
            qCWarning(lcCalls).noquote() << "dead call entered: call" << contacts::ShortId(callId) << "reason" << why;
            changed = true;
        } else if (nowMs - *since > kDeadEndMs) {
            part.deadSince.erase(since);
            part.autoEnds.append(callId);
            qCWarning(lcCalls).noquote() << "dead call over" << kDeadEndMs << "ms: call" << contacts::ShortId(callId)
                                         << "reason" << why << "; ends it";
            changed = true;
        }
    }
    return changed;
}

QStringList TakeAutoEnds(Store& store) {
    QStringList due;
    due.swap(store.calls.autoEnds);
    return due;
}

bool TakeDevices(Store& store, const QJsonObject& body, qint64 nowMs) {
    CallsPart& part = store.calls;
    if (!AcceptedIn(part)) {
        qCDebug(lcCalls) << "audio_devices with no accepted call; dropped";
        return false;
    }
    AudioDevices next = part.route;
    next.devices = LinesOf(body);
    next.speaker = Text(body, "speaker");
    next.mic = Text(body, "mic");
    next.spkStream = StreamOf(body, "spk_stream");
    next.micStream = StreamOf(body, "mic_stream");
    next.cameras = CamerasOf(body);
    next.camera = Text(body, "camera");
    if (next == part.route) {
        return false;
    }
    qCDebug(lcCalls).noquote() << "audio devices:" << next.devices.size() << "lines; speaker"
                               << NameIn(next, Q(kRouteSpk), next.speaker) << ", mic"
                               << NameIn(next, Q(kRouteMic), next.mic) << "; muted in the system: speaker"
                               << SystemMuted(next, Q(kRouteSpk)) << ", mic" << SystemMuted(next, Q(kRouteMic))
                               << "; cameras" << next.cameras.size() << ", camera"
                               << NameIn(next, Q(kRouteCam), next.camera);
    LogLanded(next, nowMs);
    part.route = next;
    return true;
}

bool AskRoute(Store& store, const QJsonObject& args, qint64 nowMs) {
    CallsPart& part = store.calls;
    const QString stream = Text(args, "stream");
    const QString device = Text(args, "device");
    if (!AcceptedIn(part)) {
        qCDebug(lcCalls) << "route: no accepted call; dropped";
        return false;
    }
    if (stream != Q(kRouteSpk) && stream != Q(kRouteMic) && stream != Q(kRouteCam)) {
        qCDebug(lcCalls) << "route: no such stream" << stream << "; dropped";
        return false;
    }
    const QString name = NameIn(part.route, stream, device);
    if (name.isEmpty()) {
        qCDebug(lcCalls) << "route: the device is not in the" << stream << "list; dropped";
        return false;
    }
    if (device == CurrentIn(part.route, stream)) {
        qCDebug(lcCalls).noquote() << "route:" << stream << "is on" << name << "already; dropped";
        return false;
    }
    qCDebug(lcCalls).noquote() << "route:" << stream << "to" << name;
    part.route.wanted = {.stream = stream, .device = device};
    ++part.route.moves;
    part.route.wantedAtMs = nowMs;
    return true;
}

bool AskVolume(Store& store, const QJsonObject& args, qint64 nowMs) {
    CallsPart& part = store.calls;
    const QString stream = Text(args, "stream");
    const QJsonValue value = args.value(QLatin1StringView("volume"));
    if (!AcceptedIn(part)) {
        qCDebug(lcCalls) << "volume: no accepted call; dropped";
        return false;
    }
    if (stream != Q(kRouteSpk) && stream != Q(kRouteMic)) {
        qCDebug(lcCalls) << "volume: no such stream" << stream << "; dropped";
        return false;
    }
    const std::optional<StreamVolume>& current = StreamIn(part.route, stream);
    if (!current.has_value() || !value.isDouble()) {
        qCDebug(lcCalls).noquote() << "volume:" << stream << "is not listed, or no volume; dropped";
        return false;
    }
    const double volume = std::clamp(value.toDouble(), 0.0, kMaxVolume);
    if (volume == current->volume) {
        return false;
    }
    qCDebug(lcCalls).noquote() << "volume:" << stream << "to" << volume;
    part.route.volume = {.stream = stream, .volume = volume};
    ++part.route.volumes;
    part.route.volumeAtMs = nowMs;
    return true;
}

bool SetShowLevels(Store& store, const QJsonObject& args) {
    const bool show = args.value(QLatin1StringView("show")).toBool();
    if (show == store.calls.showLevels) {
        return false;
    }
    qCDebug(lcCalls) << "sound levels" << (show ? "shown" : "hidden");
    store.calls.showLevels = show;
    return true;
}

bool Silence(Store& store, const QJsonObject& args) {
    const QString callId = args.value(QLatin1StringView("call_id")).toString();
    const auto call = store.calls.live.constFind(callId);
    if (call == store.calls.live.cend() || call->direction != QLatin1StringView("in") || call->status != Q(kStatusRinging) ||
        store.calls.silenced.contains(callId)) {
        qCDebug(lcCalls).noquote() << "silence dropped: call" << contacts::ShortId(callId) << "does not ring in";
        return false;
    }
    qCInfo(lcCalls).noquote() << "ringer silenced, call" << contacts::ShortId(callId) << "(no response sent)";
    store.calls.silenced.insert(callId);
    return true;
}

const CallEntry* RingingIn(const CallsPart& part) {
    const CallEntry* ringing = nullptr;
    for (const CallEntry& call : part.live) {
        if (call.direction == QLatin1StringView("in") && call.status == Q(kStatusRinging) &&
            !part.silenced.contains(call.callId) && (ringing == nullptr || call.startedAt > ringing->startedAt)) {
            ringing = &call;
        }
    }
    return ringing;
}

const AudioDevice* LineOf(const AudioDevices& route, const RouteWanted& wanted) {
    const bool spk = wanted.stream == Q(kRouteSpk);
    for (const AudioDevice& line : route.devices) {
        const std::optional<AudioSide>& side = spk ? line.out : line.in;
        if (side.has_value() && side->id == wanted.device) {
            return &line;
        }
    }
    return nullptr;
}

bool SystemMuted(const AudioDevices& route, const QString& stream) {
    const bool spk = stream == Q(kRouteSpk);
    const AudioDevice* line = LineOf(route, {.stream = stream, .device = spk ? route.speaker : route.mic});
    const std::optional<AudioSide> side = line == nullptr ? std::nullopt : (spk ? line->out : line->in);
    const std::optional<StreamVolume>& own = StreamIn(route, stream);
    return (side.has_value() && side->mute) || (own.has_value() && own->mute);
}

bool ConnectionLost(Store& store) {
    CallsPart& part = store.calls;
    const bool watched = !part.deadSince.isEmpty();
    part.deadSince.clear();
    if (part.asks.isEmpty() && part.held.waits.isEmpty()) {
        return watched;
    }
    qCDebug(lcCalls) << "connection lost:" << part.asks.size() << "call requests get no answer; the"
                     << part.live.size() << "rows stay";
    for (const CallAsk& ask : std::as_const(part.asks)) {
        if (ask.action == Q(kActionEnd)) {
            part.endSent.remove(ask.callId);
        }
    }
    part.asks.clear();
    part.held.waits.clear();
    return true;
}

bool Forget(Store& store) {
    CallsPart fresh;
    fresh.held.verb = store.calls.held.verb;
    fresh.held.args = store.calls.held.args;
    fresh.held.serial = store.calls.held.serial;
    fresh.route.moves = store.calls.route.moves;
    fresh.route.volumes = store.calls.route.volumes;
    fresh.showLevels = store.calls.showLevels;
    if (store.calls == fresh) {
        return false;
    }
    qCDebug(lcCalls) << "haoma stopped: the calls part goes," << store.calls.live.size() << "rows";
    store.calls = fresh;
    return true;
}

QStringList EndsDue(const Store& store) {
    QStringList due;
    for (const CallEntry& entry : store.calls.live) {
        if (!store.calls.endSent.contains(entry.callId)) {
            due.append(entry.callId);
        }
    }
    return due;
}

bool StartOut(const Store& store) {
    return std::ranges::any_of(store.calls.asks, [](const CallAsk& ask) { return ask.callId.isEmpty(); });
}

bool HoldDone(const Store& store) { return store.calls.held.waits.isEmpty() && !StartOut(store); }

bool AnyAccepted(const Store& store) { return AcceptedIn(store.calls); }

QSet<QString> InCallPeers(const CallsPart& part) {
    QSet<QString> peers;
    for (const CallEntry& entry : part.live) {
        if (entry.status == Q(kStatusAccepted) && !entry.peerId.isEmpty()) {
            peers.insert(entry.peerId);
        }
    }
    return peers;
}

QHash<QString, PeerCall> PeerCalls(const CallsPart& part) {
    QHash<QString, PeerCall> peers;
    QHash<QString, qint64> started;
    for (const CallEntry& entry : part.live) {
        if (entry.peerId.isEmpty()) {
            continue;
        }
        CallMark mark = CallMark::RingingOut;
        if (entry.status == Q(kStatusAccepted)) {
            mark = CallMark::Accepted;
        } else if (entry.direction == QLatin1StringView("in")) {
            mark = CallMark::RingingIn;
        }
        const bool video = entry.modalities.contains(Q(kModalityVideo));
        const auto held = peers.find(entry.peerId);
        if (held == peers.end()) {
            peers.insert(entry.peerId, {.mark = mark, .callId = entry.callId, .video = video});
            started.insert(entry.peerId, entry.startedAt);
            continue;
        }
        held->mark = std::max(held->mark, mark);
        if (entry.startedAt > started.value(entry.peerId)) {
            held->callId = entry.callId;
            held->video = video;
            started.insert(entry.peerId, entry.startedAt);
        }
    }
    return peers;
}

QString CallElsewhere(const CallsPart& part, const QString& chatId) {
    const CallEntry* oldest = nullptr;
    for (const CallEntry& entry : part.live) {
        if (!entry.chatId.isEmpty() && entry.chatId != chatId && (oldest == nullptr || entry.startedAt < oldest->startedAt)) {
            oldest = &entry;
        }
    }
    return oldest == nullptr ? QString() : oldest->chatId;
}

bool KeepAwakeWanted(const Store& store, qint64 nowMs) {
    if (store.lock.screen != screens::Screen::Messenger || !store.session.haomaConnected) {
        return false;
    }
    const auto fresh = [nowMs](const std::optional<StreamSide>& side) {
        if (!side.has_value()) {
            return false;
        }
        const qint64 age = nowMs - side->lastSampleMs;
        return age >= 0 && age < kSampleBadMs;
    };
    return std::ranges::any_of(store.calls.live, [&](const CallEntry& entry) {
        if (entry.status != Q(kStatusAccepted)) {
            return false;
        }
        const auto stream = store.calls.streams.constFind(entry.callId);
        return stream != store.calls.streams.cend() && (fresh(stream->mic) || fresh(stream->spk));
    });
}

}  
