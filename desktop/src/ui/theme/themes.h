
#pragma once

#include <QColor>
#include <QStringView>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "src/ui/theme/roles.h"

namespace haoma::desktop::theme {

struct Theme {
    std::string_view id{};
    std::string_view name{};
    std::array<std::uint32_t, kRoleCount> values{};

    [[nodiscard]] constexpr std::uint32_t Rgb(Role role) const { return values.at(static_cast<std::size_t>(role)); }
};

[[nodiscard]] std::span<const Theme> Themes();
[[nodiscard]] const Theme& DefaultTheme();
[[nodiscard]] const Theme& FindTheme(QStringView id);

struct TreeHintLook {
    QColor arrow;
    QColor text;
    bool bold = false;
};
[[nodiscard]] TreeHintLook TreeHint(const Theme& theme);

}  
