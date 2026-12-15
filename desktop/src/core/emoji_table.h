
#pragma once

#include <QList>
#include <QString>

#include <span>
#include <string_view>

namespace haoma::desktop::emoji {

struct Emoji {
    std::string_view glyph;
    std::string_view words;
    std::string_view faces;
};

struct Category {
    std::string_view name;
    std::string_view icon;
    std::span<const Emoji> rows;
};

inline constexpr std::string_view kRecentIcon = "🕐";

[[nodiscard]] std::span<const Category> Categories();

[[nodiscard]] QList<const Emoji*> Search(const QString& query);

}  
