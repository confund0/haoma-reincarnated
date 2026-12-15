
#pragma once

#include <QJsonObject>

#include <optional>

#include "src/core/dispatcher.h"
#include "src/core/store.h"

namespace haoma::desktop::dispatcher_calls {

bool OnCall(Store& store, const Incoming& in);
bool OnCallStarted(Store& store, const Incoming& in);
bool OnCallResponded(Store& store, const Incoming& in);
bool OnCallStateChanged(Store& store, const Incoming& in);
bool OnCallControlled(Store& store, const Incoming& in);
bool OnCallStreamEvent(Store& store, const Incoming& in);
bool OnCallStreamRawTransport(Store& store, const Incoming& in);
bool OnCallClockSample(Store& store, const Incoming& in);
bool OnCallWatchTick(Store& store, const Incoming& in);
bool OnAudioDevices(Store& store, const Incoming& in);
bool OnRoute(Store& store, const Incoming& in);
bool OnAudioVolume(Store& store, const Incoming& in);
bool OnSoundLevels(Store& store, const Incoming& in);
bool OnSilence(Store& store, const Incoming& in);

std::optional<QJsonObject> BuildStartCall(const Store& store, const Incoming& trigger);
std::optional<QJsonObject> BuildRespondCall(const Store& store, const Incoming& trigger);
std::optional<QJsonObject> BuildCallControl(const Store& store, const Incoming& trigger);

}  
