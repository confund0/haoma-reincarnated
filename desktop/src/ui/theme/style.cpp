
#include "src/ui/theme/style.h"

#include <QCheckBox>
#include <QPainter>
#include <QRadioButton>
#include <QPainterPath>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleOption>

#include <array>

namespace haoma::desktop::theme {
namespace {

constexpr qreal kCorner = 2.5;
constexpr qreal kInset = 0.5;
constexpr qreal kMarkStroke = 0.14;
constexpr qreal kDotInset = 0.27;
constexpr std::array kTick{QPointF(0.22, 0.52), QPointF(0.42, 0.72), QPointF(0.78, 0.30)};
constexpr std::array kDash{QPointF(0.25, 0.5), QPointF(0.75, 0.5)};
}  

Style::Style(QObject* parent) : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) { setParent(parent); }

QStyle* NewStyle(QObject* parent) { return new Style(parent); }

void Style::drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                          const QWidget* widget) const {
    if (element == PE_IndicatorRadioButton && qobject_cast<const QRadioButton*>(widget) != nullptr) {
        DrawRadio(option, painter);
        return;
    }
    if (element != PE_IndicatorCheckBox || qobject_cast<const QCheckBox*>(widget) == nullptr) {
        QProxyStyle::drawPrimitive(element, option, painter, widget);
        return;
    }
    const QPalette& palette = option->palette;
    const bool enabled = (option->state & State_Enabled) != 0U;
    const bool on = (option->state & State_On) != 0U;
    const bool partly = (option->state & State_NoChange) != 0U;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF box = QRectF(option->rect).adjusted(kInset, kInset, -kInset, -kInset);
    const QColor frame = enabled ? palette.color(QPalette::PlaceholderText) : palette.color(QPalette::Mid);
    const QColor fill = enabled ? palette.color(QPalette::Link) : palette.color(QPalette::Mid);
    painter->setPen(QPen((on || partly) ? fill : frame, 1));
    painter->setBrush((on || partly) ? fill : palette.color(QPalette::Base));
    painter->drawRoundedRect(box, kCorner, kCorner);
    if (on || partly) {
        const qreal side = box.width();
        QPen mark(palette.color(QPalette::Window), side * kMarkStroke);
        mark.setCapStyle(Qt::RoundCap);
        mark.setJoinStyle(Qt::RoundJoin);
        painter->setPen(mark);
        painter->setBrush(Qt::NoBrush);
        const QPointF origin = box.topLeft();
        const auto at = [&origin, side](const QPointF& part) { return origin + (part * side); };
        if (partly) {
            painter->drawLine(at(kDash.front()), at(kDash.back()));
        } else {
            QPainterPath tick;
            tick.moveTo(at(kTick.at(0)));
            tick.lineTo(at(kTick.at(1)));
            tick.lineTo(at(kTick.at(2)));
            painter->drawPath(tick);
        }
    }
    painter->restore();
}

void Style::DrawRadio(const QStyleOption* option, QPainter* painter) {
    const QPalette& palette = option->palette;
    const bool enabled = (option->state & State_Enabled) != 0U;
    const bool on = (option->state & State_On) != 0U;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF ring = QRectF(option->rect).adjusted(kInset, kInset, -kInset, -kInset);
    const QColor off = enabled ? palette.color(QPalette::PlaceholderText) : palette.color(QPalette::Mid);
    const QColor ink = enabled ? palette.color(QPalette::Link) : palette.color(QPalette::Mid);
    painter->setPen(QPen(on ? ink : off, 1));
    painter->setBrush(palette.color(QPalette::Base));
    painter->drawEllipse(ring);
    if (on) {
        const qreal inset = ring.width() * kDotInset;
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(ring.adjusted(inset, inset, -inset, -inset));
    }
    painter->restore();
}

}  
