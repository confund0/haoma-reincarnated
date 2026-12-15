
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <cstdint>

#include "src/core/store.h"

namespace haoma::desktop::chats {

inline constexpr int kPageRows = 200;

[[nodiscard]] ChatEntry EntryFromJson(const QJsonObject& chat);

bool TakeList(Store& store, const QJsonArray& chats);
bool TakeUpdated(Store& store, const QJsonObject& chat);
bool TakeActivity(Store& store, const QJsonObject& body);
bool TakeUnread(Store& store, const QJsonObject& body);
bool TakePresence(Store& store, const QJsonObject& body);
bool TakeSettings(Store& store, const QJsonObject& body);
bool Delete(Store& store, const QString& chatId);
bool DeletePeer(Store& store, const QString& peerId);
bool Clear(Store& store, const QString& chatId);

bool Select(Store& store, const QString& chatId);
bool AskOlder(Store& store, const QString& chatId);
bool AskHeadAgain(Store& store);
void PageSent(Store& store, const QString& requestId);
[[nodiscard]] QString ChatOfPage(const Store& store, const QString& requestId);
bool TakePage(Store& store, const QString& chatId, bool hasMore, qsizetype added);
bool ForgetBelowAGap(Store& store, const QString& chatId, std::int64_t oldestTs, bool hasMore);
bool PageRefused(Store& store, const QString& requestId);
bool NoPageOut(Store& store);
bool TakeLock(Store& store, bool unlocked, bool haomaStops);

}  
