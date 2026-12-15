
#include "src/ui/messenger/chat_marks.h"

#include <algorithm>

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QStringView>

#include "src/core/chat_list.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop::chatmarks {
namespace {

using theme::Role;

constexpr QStringView kCallGlyph(u"☎");
constexpr QStringView kOutlineGlyph(u"☏");
constexpr double kCallGlyphScale = 1.4;
constexpr double kVideoGlyphFill = 0.8;

QFont CallGlyphFont(const QFont& name) {
    QFont font = name;
    font.setBold(true);
    font.setItalic(false);
    if (name.pointSizeF() > 0) {
        font.setPointSizeF(name.pointSizeF() * kCallGlyphScale);
    } else {
        font.setPixelSize(std::max(1, qRound(name.pixelSize() * kCallGlyphScale)));
    }
    return font;
}

QPainterPath Arrow(double left, double top, bool up) {
    const double mid = left + (kArrowWidth / 2);
    const double head = kArrowHeight * 0.45;
    const double stem = kArrowWidth * 0.3;
    QPainterPath path;
    if (up) {
        path.moveTo(mid, top);
        path.lineTo(left + kArrowWidth, top + head);
        path.lineTo(mid + (stem / 2), top + head);
        path.lineTo(mid + (stem / 2), top + kArrowHeight);
        path.lineTo(mid - (stem / 2), top + kArrowHeight);
        path.lineTo(mid - (stem / 2), top + head);
        path.lineTo(left, top + head);
    } else {
        const double bottom = top + kArrowHeight;
        path.moveTo(mid, bottom);
        path.lineTo(left + kArrowWidth, bottom - head);
        path.lineTo(mid + (stem / 2), bottom - head);
        path.lineTo(mid + (stem / 2), top);
        path.lineTo(mid - (stem / 2), top);
        path.lineTo(mid - (stem / 2), bottom - head);
        path.lineTo(left, bottom - head);
    }
    path.closeSubpath();
    return path;
}

}  

void PaintArrows(QPainter* painter, const QPointF& leftMiddle, const ChatEntry& chat, const theme::Theme& colours) {
    if (chat.kind != ChatKind::Direct) {
        return;
    }
    PaintArrows(painter, leftMiddle, chat.accepting, chat.sending, colours);
}

void PaintArrows(QPainter* painter, const QPointF& leftMiddle, bool accepting, bool sending,
                 const theme::Theme& colours) {
    const double left = leftMiddle.x();
    const double top = leftMiddle.y() - (kArrowHeight / 2);
    painter->fillPath(Arrow(left, top, true),
                      theme::Color(colours, accepting ? Role::CPresenceArrowOn : Role::CPresenceArrowOff));
    painter->fillPath(Arrow(left + kArrowWidth + kArrowSpace, top, false),
                      theme::Color(colours, sending ? Role::CPresenceArrowOn : Role::CPresenceArrowOff));
}

QFont NameFont(const QFont& base, bool italic) {
    QFont font = base;
    font.setWeight(QFont::Medium);
    font.setItalic(italic);
    return font;
}

Role ChattyRole(const ChatEntry& chat, Role otherwise) {
    if (chat.kind != ChatKind::Direct) {
        return otherwise;
    }
    switch (chatlist::ChattyOf(chat.chatty)) {
        case chatlist::Chatty::Available:
            return Role::CPresenceAvailable;
        case chatlist::Chatty::Away:
            return Role::CPresenceAway;
        case chatlist::Chatty::Busy:
            return Role::CPresenceBusy;
        case chatlist::Chatty::None:
            break;
    }
    return otherwise;
}

int CallGlyphWidth(const QFont& name) {
    return QFontMetrics(CallGlyphFont(name)).horizontalAdvance(kCallGlyph.toString());
}

int CallGlyphRoom(const QFont& name) { return kCallGap + CallGlyphWidth(name); }

void PaintCallGlyph(QPainter* painter, QPoint leftMiddle, const QFont& name, const QColor& colour, CallGlyph glyph) {
    const QFont font = CallGlyphFont(name);
    const QFontMetrics metrics(font);
    const QRect box(leftMiddle.x(), leftMiddle.y() - (metrics.height() / 2),
                    metrics.horizontalAdvance(kCallGlyph.toString()), metrics.height());
    painter->setPen(colour);
    if (glyph == CallGlyph::Video) {
        QFont icon = font;
        icon.setFamily(callwidgets::IconFamily());
        icon.setWeight(QFont::Black);
        icon.setPixelSize(std::max(1, qRound(box.width() * kVideoGlyphFill)));
        painter->setFont(icon);
        painter->drawText(box, Qt::AlignCenter, QString(QChar(callwidgets::kVideo)));
        return;
    }
    painter->setFont(font);
    painter->drawText(box, Qt::AlignCenter, (glyph == CallGlyph::Idle ? kOutlineGlyph : kCallGlyph).toString());
}

}  
