
#pragma once

#include <QColor>
#include <QFont>
#include <QPoint>
#include <QPointF>
#include <QRect>

#include "src/core/store.h"
#include "src/ui/theme/roles.h"

class QPainter;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

namespace chatmarks {

inline constexpr double kArrowWidth = 6.0;
inline constexpr double kArrowHeight = 11.0;
inline constexpr double kArrowSpace = 2.0;
inline constexpr int kArrowsWidth = static_cast<int>((2 * kArrowWidth) + kArrowSpace);

void PaintArrows(QPainter* painter, const QPointF& leftMiddle, const ChatEntry& chat, const theme::Theme& colours);
void PaintArrows(QPainter* painter, const QPointF& leftMiddle, bool accepting, bool sending,
                 const theme::Theme& colours);

[[nodiscard]] QFont NameFont(const QFont& base, bool italic);

[[nodiscard]] theme::Role ChattyRole(const ChatEntry& chat, theme::Role otherwise);

inline constexpr int kCallGap = 16;

[[nodiscard]] int CallGlyphWidth(const QFont& name);

[[nodiscard]] int CallGlyphRoom(const QFont& name);

enum class CallGlyph : std::uint8_t { Call, Idle, Video };

void PaintCallGlyph(QPainter* painter, QPoint leftMiddle, const QFont& name, const QColor& colour, CallGlyph glyph);

}  
}  
