
#include "src/app/missing_parts.h"

#include <QByteArray>
#include <QJsonArray>
#include <QLoggingCategory>
#include <QStandardPaths>

#include "src/core/missing_parts.h"

namespace haoma::desktop::missing_parts {
namespace {

Q_LOGGING_CATEGORY(lcParts, "haoma.parts")

constexpr std::string_view kDefaultMetadata = "default";

}  

QStringList MissingTools(const QStringList& dirs) {
    QStringList missing;
    for (const QLatin1StringView tool : {kNotifySend, kGdbus, kXdgOpen}) {
        if (QStandardPaths::findExecutable(tool, dirs).isEmpty()) {
            missing.append(tool);
        }
    }
    return missing;
}

bool HasEmojiFont(const QStringList& families) { return families.contains(kEmojiFamily, Qt::CaseInsensitive); }

QString OsId(QByteArrayView osRelease) {
    for (const QByteArray& line : osRelease.toByteArray().split('\n')) {
        if (!line.startsWith("ID=")) {
            continue;
        }
        QByteArray value = line.sliced(3).trimmed();
        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) {
            value = value.sliced(1, value.size() - 2);
        }
        return QString::fromUtf8(value);
    }
    return {};
}

bool IsDefaultMetadata(std::string_view type, std::string_view metadataName) {
    return type == kMetadataType && metadataName == kDefaultMetadata;
}

QJsonObject Body(const Found& found) {
    QStringList parts;
    if (!found.pipewire) {
        parts.append(kPipeWire);
    } else if (!found.sessionManager) {
        parts.append(kSessionManager);
    }
    for (const QLatin1StringView tool : {kNotifySend, kGdbus, kXdgOpen}) {
        if (found.missingTools.contains(tool)) {
            parts.append(tool);
        }
    }
    if (!found.notificationServer) {
        parts.append(kNotificationServer);
    }
    if (!found.emojiFont) {
        parts.append(kEmojiFont);
    }
    for (const QString& part : parts) {
        qCInfo(lcParts) << "missing part:" << part;
    }
    qCDebug(lcParts) << "check done:" << parts.size() << "missing; os" << found.osId;
    return {{QStringLiteral("parts"), QJsonArray::fromStringList(parts)}, {QStringLiteral("os"), found.osId}};
}

}  
