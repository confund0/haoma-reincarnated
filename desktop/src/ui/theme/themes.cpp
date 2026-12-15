
#include "src/ui/theme/themes.h"

#include <QString>

namespace haoma::desktop::theme {
namespace {

// NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
constexpr auto kThemes = std::to_array<Theme>({
    {"gruvbox",
     "Gruvbox",
     {
         0x1D2021,  
         0x282828,  
         0x32302F,  
         0x32302F,  
         0x302E2C,
         0x504945,  
         0x504945,  
         0xEBDBB2,  
         0xEBDBB2,  
         0xBDAE93,  
         0xA89984,  
         0x83A598,  
         0x98971A,  
         0x1D2021,  
         0x5FCC1A,  
         0xFABD2F,  
         0xFE8019,  
         0xFF6B6B,  
         0x1D2021,  
         0x83A598,  
         0x3B4A2F,  
         0x4D3D1F,  
         0x4F2A2A,  
         0xB8BB26,  
         0x353B2D,  
         0x3E302F,  
         0x83A598,  
         0xE094AE,  
         0x5F87FF,  
         0x928374,  
         0x5FCC1A,  
         0xFABD2F,  
         0xFF8080,  
         0x3C3836,  
         0x3C3836,  
         0x4A3D32,  
         0x3F1F1F,  
         0x5FCC1A,  
         0xD3869B,  
         0xFF9494,  
         0xFABD2F,  
         0xD79921,  
         0x3E3A36,
         0xD79921,
         0xA0BDB3,
         0xFE8019,  
         0xD79921,  
         0x5FCC1A,  
         0x48423D,
         0x3D3228,
         0x427B58,  
         0xFBF1C7,  
         0xFB4934,  
         0xFFFFFF,  
         0x8EC07C,  
         0x1D2021,  
         0x1D2021,  
         0xD79921,  
         0xB8BB26,  
         0xFABD2F,  
         0x282828,  
         0xB8BB26,  
         0xFABD2F,  
         0xFB4934,  
         0x5F4850,  
     }},
    {"light_grey",
     "Light grey",
     {
         0xC6C6C6,  
         0xC4C4C4,  
         0xD6D6D6,  
         0xD2D2D2,  
         0xD0D0D0,  
         0x9A9A9A,  
         0x4A4A4A,  
         0xFFFFFF,  
         0x1C1C1C,  
         0x333333,  
         0x4A4A4A,  
         0x1F4F8A,  
         0x38853A,  
         0xFFFFFF,  
         0x4CAF50,  
         0xFF9800,  
         0xF57C00,  
         0xF44336,  
         0x1C1C1C,  
         0x1F4F8A,  
         0xDCEBD6,  
         0xF2E2BE,  
         0xF2D4CE,  
         0x4CAF50,  
         0xD3E3D0,  
         0xE8D3D3,  
         0x1F6FD0,  
         0x6B2A57,  
         0x1F4FBF,  
         0x5E5E5E,  
         0x1F5514,  
         0x5E4100,  
         0x8B1A1A,  
         0xA8A8A8,  
         0xD2D2D2,
         0xE6DCCB,  
         0xF2D4CE,  
         0x1A5E10,  
         0x7A2E6A,  
         0x8B1A1A,  
         0x704B00,
         0xA26A14,
         0xD8D8D8,
         0x704B00,
         0x1F4F8A,  
         0x803E00,
         0x704B00,
         0x1A5E10,
         0xC3C3C3,
         0xD6CDBD,
         0x8FBF88,  
         0x1C1C1C,  
         0x9D0006,  
         0xFFFFFF,  
         0x427B58,  
         0xD8D8D8,  
         0x9A9A9A,  
         0x8A5E00,
         0x79740E,  
         0x8A5E00,  
         0xBCBCBC,  
         0x1A5E10,  
         0x7A4F00,  
         0x9D0006,  
         0xB0A2AC,  
     }},
});
// NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)

}  

std::span<const Theme> Themes() { return kThemes; }

const Theme& DefaultTheme() { return kThemes.front(); }

const Theme& FindTheme(QStringView id) {
    for (const Theme& theme : kThemes) {
        if (id == QLatin1StringView(theme.id.data(), static_cast<qsizetype>(theme.id.size()))) {
            return theme;
        }
    }
    return DefaultTheme();
}

TreeHintLook TreeHint(const Theme& theme) {
    const QColor hint = QColor::fromRgb(theme.Rgb(Role::FgTreeHint));
    return {.arrow = hint, .text = hint, .bold = false};
}

}  
