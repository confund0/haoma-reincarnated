
#pragma once

#include <QLatin1StringView>
#include <QString>

namespace haoma::desktop::missing_parts {

inline constexpr QLatin1StringView kPipeWire{"pipewire"};
inline constexpr QLatin1StringView kSessionManager{"session_manager"};
inline constexpr QLatin1StringView kNotifySend{"notify-send"};
inline constexpr QLatin1StringView kGdbus{"gdbus"};
inline constexpr QLatin1StringView kXdgOpen{"xdg-open"};
inline constexpr QLatin1StringView kNotificationServer{"notification_server"};
inline constexpr QLatin1StringView kEmojiFont{"emoji_font"};

inline constexpr QLatin1StringView kEmojiFamily{"Noto Color Emoji"};

inline constexpr QLatin1StringView kOsAlpine{"alpine"};
inline constexpr QLatin1StringView kOsDebian{"debian"};

struct Words {
    QString name;
    QString without;
    QString install;
};
[[nodiscard]] Words WordsOf(const QString& part, const QString& osId);

}  
