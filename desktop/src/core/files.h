
#pragma once

#include <QJsonObject>
#include <QLatin1StringView>
#include <QString>

#include <optional>

#include "src/core/store.h"

namespace haoma::desktop::files {

[[nodiscard]] bool CanOpen(const TimelineRow& row);
[[nodiscard]] bool CanSaveAs(const TimelineRow& row);
[[nodiscard]] bool CanRetry(const TimelineRow& row);
[[nodiscard]] bool ImageMime(const QString& mime);

[[nodiscard]] QString SafeName(const QString& senderName);

struct FileAt {
    QString chatId;
    QString msgId;
};

struct SaveAt {
    QString chatId;
    QString msgId;
    QString destDir;
    QString name;
};

std::optional<QJsonObject> OpenFileBody(const Store& store, const FileAt& at);
std::optional<QJsonObject> SaveFileBody(const Store& store, const SaveAt& at);
std::optional<QJsonObject> RetryFilesBody(const Store& store, const FileAt& at);
std::optional<QJsonObject> WipeBody(const Store& store);

void OpenSent(Store& store, const FileAt& at, const QString& requestId);
void SaveSent(Store& store, const SaveAt& at, const QString& requestId);
bool WipeSent(Store& store, const QString& requestId);

void NewVisit(Store& store);
bool LeaveChat(Store& store, const QString& leftChat);
bool RowGone(Store& store, const QString& msgId);
bool CancelOpen(Store& store, const QString& msgId);
bool TakeLock(Store& store, bool haomaStops);

bool TakeOpenReady(Store& store, const QString& requestId, const QJsonObject& reply);
bool TakeSaved(Store& store, const QString& requestId, const QJsonObject& reply);
void TakeRetried(const QString& requestId, const QJsonObject& reply);

struct Refusal {
    QString request;
    QString requestId;
    QString code;
};
bool Refused(Store& store, const Refusal& refusal);
[[nodiscard]] QString RefusalWords(const QString& code);

inline constexpr int kInlineImageSide = 800;
inline constexpr int kMaxHeldImages = 48;

[[nodiscard]] bool WantsImage(const Store& store, const TimelineRow& row);
bool TakeInView(Store& store, const QString& chatId, const QStringList& msgIds);
struct ViewAt {
    QString chatId;
    QString msgId;
    int maxSide = 0;
};
bool OpenView(Store& store, const ViewAt& at);
bool CloseView(Store& store);
[[nodiscard]] bool IsImage(const TimelineRow& row);
[[nodiscard]] bool CanCopyImage(const TimelineRow& row);
inline constexpr int kCopyImageSide = 4096;
bool CopyImage(Store& store, const FileAt& at);
std::optional<QJsonObject> ImageStreamBody(const Store& store);
bool ImageSent(Store& store, const FileAt& at, const QString& requestId);
bool TakeImage(Store& store, const QString& requestId, const QJsonObject& reply);
bool ImageRefused(Store& store, const QString& requestId, const QString& code);
bool ConnectionLost(Store& store);

inline constexpr qint64 kMaxSendBytes = 10LL * 1024 * 1024;
inline constexpr QLatin1StringView kTooLarge("The file is too large (10 MB at most).");
inline constexpr QLatin1StringView kNotReadable("The file could not be read.");
inline constexpr QLatin1StringView kLinkedDeviceChat("A linked device has no chat.");

struct SendAt {
    QString chatId;
    QString path;
    QString caption;
    bool compressed = true;
};
bool AskSend(Store& store, const SendAt& at);
std::optional<QJsonObject> SendFileBody(const Store& store);
bool FileOut(Store& store, const QString& requestId);
bool TakeFileSent(Store& store, const QString& requestId, const QJsonObject& reply);
bool SendRefused(Store& store, const Refusal& refusal);

}  
