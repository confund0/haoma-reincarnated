
#pragma once

#include <QComboBox>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPolygonF>

namespace haoma::desktop {

class RetentionBox final : public QComboBox {
   public:
    using QComboBox::QComboBox;

   protected:
    void paintEvent(QPaintEvent* event) override {
        QComboBox::paintEvent(event);
        constexpr qreal kWidth = 8;
        constexpr qreal kHeight = 4.5;
        constexpr qreal kStroke = 1.5;
        constexpr qreal kFromRight = 12;
        const QPointF middle(width() - kFromRight, height() / 2.0);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPen pen(palette().color(isEnabled() ? QPalette::Link : QPalette::PlaceholderText), kStroke);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        painter.drawPolyline(QPolygonF({middle + QPointF(-kWidth / 2, -kHeight / 2), middle + QPointF(0, kHeight / 2),
                                        middle + QPointF(kWidth / 2, -kHeight / 2)}));
    }
};

}  
