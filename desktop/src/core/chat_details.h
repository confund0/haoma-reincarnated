
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <array>

#include "src/core/store.h"

namespace haoma::desktop::chatdetails {

struct Settings {
    qint64 retentionTtl = 0;
    bool disableReadReceipts = false;
    bool notificationsMuted = false;
    QString nickOverride;

    bool operator==(const Settings&) const = default;
};

[[nodiscard]] Settings Of(const ChatEntry& chat);

[[nodiscard]] QJsonObject SaveArgs(const QString& chatId, const Settings& draft);

struct Level {
    qint64 seconds;
    const char* label;
};

// NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
inline constexpr std::array kLevels{
    Level{0, "Off"},          Level{60, "1m"},          Level{600, "10m"},         Level{3600, "1h"},
    Level{6 * 3600, "6h"},    Level{24 * 3600, "1d"},   Level{3 * 24 * 3600, "3d"}, Level{7 * 24 * 3600, "1w"},
    Level{14 * 24 * 3600, "2w"}, Level{28 * 24 * 3600, "4w"},
};
// NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)

[[nodiscard]] int LevelIndex(qint64 seconds);

[[nodiscard]] QString RetentionLabel(qint64 seconds);

inline constexpr qsizetype kNickMaxBytes = 32;

[[nodiscard]] QString WithoutControls(const QString& nick);

[[nodiscard]] bool NickFits(const QString& nick);

[[nodiscard]] bool Changed(const Settings& draft, const Settings& saved);

[[nodiscard]] QStringList ChangedFields(const Settings& draft, const Settings& saved);

inline constexpr const char* kNickWord = "Your nick in this chat";
inline constexpr const char* kRetentionWord = "Disappearing messages";
inline constexpr const char* kReceiptsWord = "Send read receipts";
inline constexpr const char* kMuteWord = "Mute notifications";

[[nodiscard]] Settings Follow(const Settings& draft, const Settings& was, const Settings& now);

}  
