
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstdint>
#include <optional>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::calls {

inline constexpr std::string_view kWordsEnded = "The call has already ended.";
inline constexpr std::string_view kWordsNotReady = "haoma is not ready for calls yet.";
inline constexpr std::string_view kWordsNoStart = "The call could not start.";
inline constexpr std::string_view kWordsNoAnswer = "The call could not be answered.";
inline constexpr std::string_view kWordsNoDecline = "The call could not be declined.";
inline constexpr std::string_view kWordsNoEnd = "The call could not be ended.";
inline constexpr std::string_view kWordsBusyChat = "Already on a call.";
inline constexpr std::string_view kWordsRetired = "This contact is retired.";
inline constexpr std::string_view kWordsNoMute = "The microphone could not be muted.";
inline constexpr std::string_view kWordsNoUnmute = "The microphone could not be unmuted.";
inline constexpr std::string_view kWordsNoCameraOff = "The camera could not be turned off.";
inline constexpr std::string_view kWordsNoCameraOn = "The camera could not be turned on.";

inline constexpr std::string_view kActionAccept = "accept";
inline constexpr std::string_view kActionReject = "reject";
inline constexpr std::string_view kActionEnd = "end";
inline constexpr std::string_view kModalityAudio = "audio";
inline constexpr std::string_view kModalityVideo = "video";
inline constexpr std::string_view kStatusRinging = "ringing";
inline constexpr std::string_view kStatusAccepted = "accepted";
inline constexpr std::string_view kControlMute = "mute";
inline constexpr std::string_view kControlUnmute = "unmute";
inline constexpr std::string_view kControlVideoMute = "video_mute";
inline constexpr std::string_view kControlVideoUnmute = "video_unmute";
inline constexpr std::string_view kReasonAutoHangup = "auto-hangup";

inline constexpr std::string_view kRouteSpk = "spk";
inline constexpr std::string_view kRouteMic = "mic";
inline constexpr std::string_view kRouteCam = "cam";
inline constexpr std::string_view kKindSpeaker = "speaker";
inline constexpr std::string_view kKindHeadphones = "headphones";
inline constexpr std::string_view kKindBluetooth = "bluetooth";
inline constexpr std::string_view kKindMicrophone = "microphone";
inline constexpr std::string_view kKindHeadset = "headset";
inline constexpr double kMaxVolume = 3.375;
inline constexpr qint64 kReadBackMs = 2000;

inline constexpr qint64 kWatchTickMs = 1000;

enum class Health { Ok, Warn, Bad };
enum class Side { Mic, Spk };

struct Written {
    QString requestId;
    QJsonObject payload;
};

struct Refusal {
    QString requestId;
    QString code;
};

struct Respond {
    QString callId;
    std::string_view action;
    std::string_view reason;
};

struct StreamEvent {
    QJsonObject body;
    qint64 nowMs = 0;
};

[[nodiscard]] bool IsTerminal(const QString& status);

bool AskStart(Store& store, const QJsonObject& args);
[[nodiscard]] std::optional<QJsonObject> StartPayload(const Store& store, const QJsonObject& args);
[[nodiscard]] std::optional<QJsonObject> RespondPayload(const Store& store, const Respond& respond);
void Sent(Store& store, const Written& written);

bool TakeStarted(Store& store, const QString& requestId, const QJsonObject& body);
bool TakeResponded(Store& store, const QString& requestId);
bool TakeState(Store& store, const QJsonObject& body);
bool Refused(Store& store, const Refusal& refusal);

[[nodiscard]] std::optional<QJsonObject> MutePayload(const Store& store, const QJsonObject& args);
[[nodiscard]] std::optional<QJsonObject> CameraPayload(const Store& store, const QJsonObject& args);
bool TakeControlled(Store& store, const QString& requestId, const QJsonObject& body);
bool ControlRefused(Store& store, const Refusal& refusal);

[[nodiscard]] StreamSide Next(const std::optional<StreamSide>& prev, const QJsonObject& body, qint64 nowMs);
bool TakeStreamEvent(Store& store, const StreamEvent& event);
bool TakeRawTransport(Store& store, const QJsonObject& body);
bool TakeClockSample(Store& store, const QJsonObject& body);
[[nodiscard]] Health HealthOf(const std::optional<StreamSide>& side, Side which, qint64 nowMs);
bool Tick(Store& store, qint64 nowMs);
[[nodiscard]] QStringList TakeAutoEnds(Store& store);

bool TakeDevices(Store& store, const QJsonObject& body, qint64 nowMs);
bool AskRoute(Store& store, const QJsonObject& args, qint64 nowMs);
bool AskVolume(Store& store, const QJsonObject& args, qint64 nowMs);
bool SetShowLevels(Store& store, const QJsonObject& args);
bool Silence(Store& store, const QJsonObject& args);
[[nodiscard]] const CallEntry* RingingIn(const CallsPart& part);
[[nodiscard]] const AudioDevice* LineOf(const AudioDevices& route, const RouteWanted& wanted);
[[nodiscard]] bool SystemMuted(const AudioDevices& route, const QString& stream);

bool ConnectionLost(Store& store);
bool Forget(Store& store);

[[nodiscard]] QStringList EndsDue(const Store& store);
[[nodiscard]] bool StartOut(const Store& store);
[[nodiscard]] bool HoldDone(const Store& store);
[[nodiscard]] bool AnyAccepted(const Store& store);

[[nodiscard]] QSet<QString> InCallPeers(const CallsPart& part);
enum class CallMark : std::uint8_t { RingingOut, RingingIn, Accepted };
struct PeerCall {
    CallMark mark = CallMark::RingingOut;
    QString callId;
    bool video = false;

    bool operator==(const PeerCall&) const = default;
};
[[nodiscard]] QHash<QString, PeerCall> PeerCalls(const CallsPart& part);
[[nodiscard]] QString CallElsewhere(const CallsPart& part, const QString& chatId);
[[nodiscard]] bool KeepAwakeWanted(const Store& store, qint64 nowMs);

}  
