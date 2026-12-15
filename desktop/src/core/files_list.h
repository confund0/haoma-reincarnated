
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <optional>

#include "src/core/files.h"
#include "src/core/store.h"

namespace haoma::desktop::files {

bool AskList(Store& store, const QString& chatId);
std::optional<QJsonObject> ListFilesBody(const Store& store);
bool ListSent(Store& store, const QString& requestId);
bool TakeList(Store& store, const QString& requestId, const QJsonObject& reply);
bool ListRefused(Store& store, const QString& requestId, const QString& code);
bool DropListed(FilesPart& part, const QString& msgId);

[[nodiscard]] const FileEntry* ListedRow(const Store& store, const FileAt& at);
[[nodiscard]] bool CanOpen(const FileEntry& entry);
[[nodiscard]] bool CanSaveAs(const FileEntry& entry);
[[nodiscard]] bool CanView(const FileEntry& entry);
[[nodiscard]] QString ListedWhen(std::int64_t displayTs, const QDateTime& now);

}  
