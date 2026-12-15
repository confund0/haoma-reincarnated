
#pragma once

#include <QJsonArray>
#include <QJsonObject>

#include "src/core/store.h"

namespace haoma::desktop::peers {

[[nodiscard]] PeerEntry EntryFromJson(const QJsonObject& peer);

bool TakeList(Store& store, const QJsonArray& peers);
bool TakeUpdated(Store& store, const QJsonObject& peer);
bool Delete(Store& store, const QString& peerId);
bool TakePresence(Store& store, const QJsonObject& body);
bool TakeLastSeen(Store& store, const QJsonObject& body);
bool TakeLock(Store& store, bool haomaStops);
[[nodiscard]] const PeerEntry* Find(const Store& store, const QString& peerId);

}  
