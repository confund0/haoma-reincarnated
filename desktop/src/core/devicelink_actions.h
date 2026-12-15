
#pragma once

#include <QJsonObject>
#include <QString>
#include <QtGlobal>

#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::devicelink {

struct ErrorAnswer;

bool ActionWritten(Store& store, std::string_view request, const QString& requestId, qint64 nowMs);
[[nodiscard]] bool ActionWants(const LinkedDevicesPart& part, std::string_view request);
bool ActionVerified(Store& store, const QString& requestId, const QJsonObject& body);
bool ActionRefused(Store& store, const ErrorAnswer& answer);
bool ActionTick(Store& store, qint64 nowMs);
bool ActionConnectionLost(Store& store);
bool ActionLock(Store& store, bool haomaStops);
void ForgetActionNote(LinkedAction& action);

}  
