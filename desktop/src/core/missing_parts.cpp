
#include "src/core/missing_parts.h"

#include <array>

namespace haoma::desktop::missing_parts {
namespace {

struct Row {
    QLatin1StringView key;
    const char* name;
    const char* without;
    const char* alpine;
    const char* debian;
};

constexpr auto kRows = std::to_array<Row>({
    {kPipeWire, "PipeWire", "Calls have no sound and no camera.", "pipewire", "pipewire"},
    {kSessionManager, "WirePlumber", "Calls have no sound: nothing links them to your devices.", "wireplumber",
     "wireplumber"},
    {kNotifySend, "notify-send", "No banners for new messages.", "libnotify", "libnotify-bin"},
    {kGdbus, "gdbus", "A message banner may stay after its chat is read.", "glib", "libglib2.0-bin"},
    {kXdgOpen, "xdg-open", "Files and links do not open in other apps.", "xdg-utils", "xdg-utils"},
    {kNotificationServer, "Notification service", "No banners for calls or new messages.", nullptr, nullptr},
    {kEmojiFont, "Noto Color Emoji", "Emoji show as empty boxes.", "font-noto-emoji", "fonts-noto-color-emoji"},
});

}  

Words WordsOf(const QString& part, const QString& osId) {
    for (const Row& row : kRows) {
        if (row.key != part) {
            continue;
        }
        const char* package = osId == kOsAlpine ? row.alpine : osId == kOsDebian ? row.debian : nullptr;
        QString install;
        if (package != nullptr) {
            install = QStringLiteral("Install: %1").arg(QLatin1StringView(package));
        } else if (row.alpine == nullptr) {
            install = QStringLiteral("Install a notification service for your desktop.");
        } else {
            install = QStringLiteral("Install: %1").arg(QLatin1StringView(row.name));
        }
        return Words{.name = QLatin1StringView(row.name).toString(),
                     .without = QLatin1StringView(row.without).toString(),
                     .install = install};
    }
    return Words{.name = part, .without = {}, .install = {}};
}

}  
