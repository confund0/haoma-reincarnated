
#pragma once

#include <QByteArrayView>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <string_view>

namespace haoma::desktop::missing_parts {

struct Found {
    bool pipewire = true;
    bool sessionManager = true;
    bool notificationServer = true;
    QStringList missingTools;
    bool emojiFont = true;
    QString osId;
};

[[nodiscard]] Found Check(bool emojiFont);

[[nodiscard]] QStringList MissingTools(const QStringList& dirs);
[[nodiscard]] bool HasEmojiFont(const QStringList& families);
[[nodiscard]] QString OsId(QByteArrayView osRelease);

inline constexpr std::string_view kMetadataType = "PipeWire:Interface:Metadata";
[[nodiscard]] bool IsDefaultMetadata(std::string_view type, std::string_view metadataName);

[[nodiscard]] QJsonObject Body(const Found& found);

}  
