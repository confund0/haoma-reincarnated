
#include "src/ui/toolbar_icons.h"

#include <QFont>
#include <QGuiApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QTransform>

#include <array>

namespace haoma::desktop {
namespace {

// NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)

constexpr double kGrid = 16.0;

struct Glyph {
    QString text;
    double pixelSize = 12;
    bool bold = false;
    bool italic = false;
};

void DrawGlyph(QPainter& p, const Glyph& glyph, QPointF centre) {
    QFont font = QGuiApplication::font();
    font.setPixelSize(100);
    font.setBold(glyph.bold);
    font.setItalic(glyph.italic);
    QPainterPath path;
    path.addText(0, 0, font, glyph.text);
    const QRectF box = path.boundingRect();
    const double scale = glyph.pixelSize / 100;
    QTransform t;
    t.translate(centre.x() - (box.center().x() * scale), centre.y() - (box.center().y() * scale));
    t.scale(scale, scale);
    p.fillPath(t.map(path), p.pen().color());
}

constexpr std::array<double, 3> kRows{3, 8, 13};

void TextLines(QPainter& p, double left) {
    for (const double y : kRows) {
        p.drawLine(QPointF(left, y), QPointF(14.5, y));
    }
}

void Numbers(QPainter& p, double cx) {
    int n = 1;
    for (const double y : kRows) {
        DrawGlyph(p, {.text = QString::number(n++), .pixelSize = 5, .bold = true}, QPointF(cx, y));
    }
}

void CodeMark(QPainter& p) {
    p.drawPolyline(QPolygonF({{5, 4}, {1.5, 8}, {5, 12}}));
    p.drawPolyline(QPolygonF({{11, 4}, {14.5, 8}, {11, 12}}));
    p.drawLine(QPointF(9.5, 3), QPointF(6.5, 13));
}

void Grid(QPainter& p, const QRectF& r, const QColor& c) {
    QColor head = c;
    head.setAlpha(90);
    p.fillRect(QRectF(r.left(), r.top(), r.width(), r.height() / 3), head);
    p.drawRect(r);
    for (int i = 1; i < 3; ++i) {
        const double x = r.left() + (r.width() * i / 3);
        const double y = r.top() + (r.height() * i / 3);
        p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
    }
}

void Draw(QPainter& p, ToolIcon kind, const QColor& c) {
    switch (kind) {
        case ToolIcon::Bold:
            DrawGlyph(p, {.text = QStringLiteral("B"), .bold = true}, QPointF(8, 8));
            break;
        case ToolIcon::Italic:
            DrawGlyph(p, {.text = QStringLiteral("I"), .italic = true}, QPointF(8, 8));
            break;
        case ToolIcon::Strike:
            DrawGlyph(p, {.text = QStringLiteral("S")}, QPointF(8, 8));
            p.drawLine(QPointF(2.5, 8), QPointF(13.5, 8));
            break;
        case ToolIcon::Code:
            CodeMark(p);
            break;
        case ToolIcon::Link:
            p.translate(8, 8);
            p.rotate(-45);
            p.drawRoundedRect(QRectF(-7, -2.5, 8, 5), 2.5, 2.5);
            p.drawRoundedRect(QRectF(-1, -2.5, 8, 5), 2.5, 2.5);
            break;
        case ToolIcon::BulletList:
            p.save();
            p.setBrush(c);
            for (const double y : kRows) {
                p.drawEllipse(QPointF(2.8, y), 1.3, 1.3);
            }
            p.restore();
            TextLines(p, 6.5);
            break;
        case ToolIcon::OrderedList:
            Numbers(p, 2.8);
            TextLines(p, 6.5);
            break;
        case ToolIcon::TaskList:
            p.drawRect(QRectF(1.5, 2, 4.5, 4.5));
            p.drawRect(QRectF(1.5, 9.5, 4.5, 4.5));
            p.drawPolyline(QPolygonF({{2.5, 4.2}, {3.6, 5.3}, {5.2, 3}}));
            p.drawLine(QPointF(8.5, 4.25), QPointF(14.5, 4.25));
            p.drawLine(QPointF(8.5, 11.75), QPointF(14.5, 11.75));
            break;
        case ToolIcon::Quote:
            p.fillRect(QRectF(1.5, 2, 2, 12), c);
            p.drawLine(QPointF(6.5, 4), QPointF(14.5, 4));
            p.drawLine(QPointF(6.5, 8), QPointF(14.5, 8));
            p.drawLine(QPointF(6.5, 12), QPointF(11.5, 12));
            break;
        case ToolIcon::Renumber:
            Numbers(p, 3.5);
            p.drawLine(QPointF(10.5, 2), QPointF(10.5, 13.5));
            p.drawPolyline(QPolygonF({{7.5, 10.5}, {10.5, 13.5}, {13.5, 10.5}}));
            break;
        case ToolIcon::HorizontalLine: {
            QColor faint = c;
            faint.setAlpha(100);
            p.save();
            p.setPen(QPen(faint, 1));
            p.drawLine(QPointF(2, 3.5), QPointF(14, 3.5));
            p.drawLine(QPointF(2, 12.5), QPointF(14, 12.5));
            p.restore();
            p.setPen(QPen(c, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(2, 8), QPointF(14, 8));
            break;
        }
        case ToolIcon::CodeBlock:
            p.drawRoundedRect(QRectF(0.5, 1.5, 15, 13), 2, 2);
            p.translate(3.2, 3.2);
            p.scale(0.6, 0.6);
            CodeMark(p);
            break;
        case ToolIcon::Table:
            Grid(p, QRectF(1.5, 2.5, 13, 11), c);
            break;
        case ToolIcon::FormatTable:
            Grid(p, QRectF(1.5, 1.5, 13, 8), c);
            p.drawLine(QPointF(2, 13), QPointF(14, 13));
            p.drawPolyline(QPolygonF({{4, 11.5}, {2, 13}, {4, 14.5}}));
            p.drawPolyline(QPolygonF({{12, 11.5}, {14, 13}, {12, 14.5}}));
            break;
        case ToolIcon::Attach: {
            QPainterPath clip;
            clip.moveTo(10.5, 4);
            clip.lineTo(10.5, 11);
            clip.arcTo(QRectF(5.5, 8.5, 5, 5), 0, -180);
            clip.lineTo(5.5, 3.5);
            clip.arcTo(QRectF(5.5, 1, 3.5, 3.5), 180, -180);
            clip.lineTo(9, 10.5);
            p.translate(8, 8);
            p.rotate(30);
            p.translate(-8, -8);
            p.drawPath(clip);
            break;
        }
        case ToolIcon::Search:
            p.drawEllipse(QRectF(2.5, 2.5, 8, 8));
            p.drawLine(QPointF(9.5, 9.5), QPointF(13.5, 13.5));
            break;
        case ToolIcon::Eye:
        case ToolIcon::EyeOff: {
            QPainterPath almond;
            almond.moveTo(1, 8);
            almond.cubicTo(3, 3.5, 13, 3.5, 15, 8);
            almond.cubicTo(13, 12.5, 3, 12.5, 1, 8);
            almond.closeSubpath();
            p.drawPath(almond);
            p.setBrush(c);
            p.drawEllipse(QPointF(8, 8), 2.2, 2.2);
            p.setBrush(Qt::NoBrush);
            if (kind == ToolIcon::EyeOff) {
                p.drawLine(QPointF(2.5, 2.5), QPointF(13.5, 13.5));
            }
            break;
        }
        case ToolIcon::Person: {
            QPainterPath person;
            person.addEllipse(QPointF(8, 5.3), 2.7, 2.7);
            QPainterPath shoulders;
            shoulders.moveTo(8, 9.3);
            shoulders.cubicTo(6.2, 9.3, 2.7, 10.2, 2.7, 12);
            shoulders.lineTo(2.7, 13.3);
            shoulders.lineTo(13.3, 13.3);
            shoulders.lineTo(13.3, 12);
            shoulders.cubicTo(13.3, 10.2, 9.8, 9.3, 8, 9.3);
            shoulders.closeSubpath();
            p.fillPath(person.united(shoulders), c);
            break;
        }
        case ToolIcon::Plus: {
            QPainterPath plus;
            plus.addRect(QRectF(3.3, 7.3, 9.4, 1.4));
            plus.addRect(QRectF(7.3, 3.3, 1.4, 9.4));
            p.fillPath(plus.simplified(), c);
            break;
        }
        case ToolIcon::Gear: {
            constexpr int kTeeth = 8;
            QPainterPath gear;
            gear.addEllipse(QPointF(8, 8), 5.2, 5.2);
            for (int tooth = 0; tooth < kTeeth; ++tooth) {
                QPainterPath shape;
                shape.addRoundedRect(QRectF(-1.3, -7.2, 2.6, 3.6), 0.5, 0.5);
                gear = gear.united(QTransform().translate(8, 8).rotate(360.0 * tooth / kTeeth).map(shape));
            }
            QPainterPath hole;
            hole.addEllipse(QPointF(8, 8), 2.2, 2.2);
            p.fillPath(gear.subtracted(hole), c);
            break;
        }
        case ToolIcon::BellOff: {
            QPainterPath bell;
            bell.moveTo(8, 2);
            bell.cubicTo(5.3, 2, 4.2, 4.2, 4.2, 6.5);
            bell.lineTo(4.2, 9.5);
            bell.lineTo(2.8, 11.5);
            bell.lineTo(13.2, 11.5);
            bell.lineTo(11.8, 9.5);
            bell.lineTo(11.8, 6.5);
            bell.cubicTo(11.8, 4.2, 10.7, 2, 8, 2);
            bell.closeSubpath();
            bell.addEllipse(QPointF(8, 13), 1.4, 1.4);
            QPainterPath gap;
            gap.moveTo(1, 3);
            gap.lineTo(3, 1);
            gap.lineTo(15, 13);
            gap.lineTo(13, 15);
            gap.closeSubpath();
            p.fillPath(bell.simplified().subtracted(gap), c);
            p.drawLine(QPointF(2.5, 2.5), QPointF(13.5, 13.5));
            break;
        }
        case ToolIcon::ArrowDown: {
            QPainterPath chevron;
            chevron.moveTo(4.94, 5.73);
            chevron.lineTo(8, 8.78);
            chevron.lineTo(11.06, 5.73);
            chevron.lineTo(12, 6.67);
            chevron.lineTo(8, 10.67);
            chevron.lineTo(4, 6.67);
            chevron.closeSubpath();
            p.fillPath(chevron, c);
            break;
        }
        case ToolIcon::ArrowUp: {
            QPainterPath chevron;
            chevron.moveTo(4.94, 10.27);
            chevron.lineTo(8, 7.22);
            chevron.lineTo(11.06, 10.27);
            chevron.lineTo(12, 9.33);
            chevron.lineTo(8, 5.33);
            chevron.lineTo(4, 9.33);
            chevron.closeSubpath();
            p.fillPath(chevron, c);
            break;
        }
        case ToolIcon::Close: {
            p.drawLine(QPointF(4.5, 4.5), QPointF(11.5, 11.5));
            p.drawLine(QPointF(11.5, 4.5), QPointF(4.5, 11.5));
            break;
        }
        case ToolIcon::StatusLights: {
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            for (const double top : {2.5, 6.8, 11.1}) {
                p.drawRoundedRect(QRectF(3.5, top, 9, 2.4), 0.8, 0.8);
            }
            break;
        }
        case ToolIcon::Pencil: {
            QPainterPath pencil;
            pencil.moveTo(2, 14);
            pencil.lineTo(3, 10.4);
            pencil.lineTo(9.9, 3.5);
            pencil.lineTo(12.5, 6.1);
            pencil.lineTo(5.6, 13);
            pencil.closeSubpath();
            pencil.moveTo(10.9, 2.5);
            pencil.lineTo(11.9, 1.5);
            pencil.lineTo(14.5, 4.1);
            pencil.lineTo(13.5, 5.1);
            pencil.closeSubpath();
            p.fillPath(pencil, c);
            break;
        }
        case ToolIcon::Timer: {
            p.drawEllipse(QPointF(8, 9), 5.5, 5.5);
            p.drawLine(QPointF(8, 9), QPointF(8, 5.5));
            p.drawLine(QPointF(6.5, 1.8), QPointF(9.5, 1.8));
            break;
        }
        case ToolIcon::Copy: {
            p.drawRoundedRect(QRectF(5.5, 5.5, 8, 8.5), 1, 1);
            p.drawLine(QPointF(2.5, 11), QPointF(2.5, 2.5));
            p.drawLine(QPointF(2.5, 2.5), QPointF(10.5, 2.5));
            break;
        }
        case ToolIcon::QrScan: {
            p.setPen(Qt::NoPen);
            QPainterPath glyph;
            constexpr double kUnit = 16.0 / 24.0;
            const auto bracket = [&glyph](const QList<QPointF>& corners) {
                glyph.moveTo(corners.first() * kUnit);
                for (const QPointF& corner : corners.sliced(1)) {
                    glyph.lineTo(corner * kUnit);
                }
                glyph.closeSubpath();
            };
            bracket({{3, 3}, {10, 3}, {10, 5}, {5, 5}, {5, 10}, {3, 10}});
            bracket({{14, 3}, {21, 3}, {21, 10}, {19, 10}, {19, 5}, {14, 5}});
            bracket({{3, 14}, {5, 14}, {5, 19}, {10, 19}, {10, 21}, {3, 21}});
            bracket({{19, 14}, {21, 14}, {21, 21}, {14, 21}, {14, 19}, {19, 19}});
            bracket({{7, 11.25}, {17, 11.25}, {17, 12.75}, {7, 12.75}});
            p.fillPath(glyph, c);
            break;
        }
        case ToolIcon::Info: {
            p.drawEllipse(QPointF(8, 8), 6.5, 6.5);
            p.drawLine(QPointF(8, 7), QPointF(8, 11.5));
            p.setBrush(c);
            p.drawEllipse(QPointF(8, 4.8), 0.9, 0.9);
            p.setBrush(Qt::NoBrush);
            break;
        }
        case ToolIcon::Smile: {
            p.drawEllipse(QPointF(8, 8), 6.5, 6.5);
            p.setBrush(c);
            p.drawEllipse(QPointF(5.7, 6.4), 0.9, 0.9);
            p.drawEllipse(QPointF(10.3, 6.4), 0.9, 0.9);
            p.setBrush(Qt::NoBrush);
            QPainterPath smile;
            smile.moveTo(5, 9.6);
            smile.quadTo(8, 12.8, 11, 9.6);
            p.drawPath(smile);
            break;
        }
        case ToolIcon::Send: {
            QPainterPath plane;
            plane.moveTo(1.34, 14);
            plane.lineTo(15.33, 8);
            plane.lineTo(1.34, 2);
            plane.lineTo(1.33, 6.67);
            plane.lineTo(11.33, 8);
            plane.lineTo(1.33, 9.33);
            plane.closeSubpath();
            p.fillPath(plane, c);
            break;
        }
    }
}

constexpr double kPenWidth = 1.2;

// NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)

class PaintedIcon final : public QIconEngine {
   public:
    explicit PaintedIcon(ToolIcon kind, QColor fixed = {}) : kind_(kind), fixed_(fixed) {}

    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State  ) override {
        const QPalette palette = QGuiApplication::palette();
        const QColor c = fixed_.isValid()
                             ? fixed_
                             : palette.color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active,
                                             QPalette::ButtonText);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(rect.topLeft());
        p->scale(rect.width() / kGrid, rect.height() / kGrid);
        p->setPen(QPen(c, kPenWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        Draw(*p, kind_, c);
        p->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap pm(size * scale);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            paint(&p, QRect(QPoint(0, 0), pm.size()), mode, state);
        }
        pm.setDevicePixelRatio(scale);
        return pm;
    }

    [[nodiscard]] QIconEngine* clone() const override { return new PaintedIcon(kind_, fixed_); }

   private:
    ToolIcon kind_;
    QColor fixed_;
};

}  

QIcon ToolbarIcon(ToolIcon kind) { return QIcon(new PaintedIcon(kind)); }

QIcon ToolbarIcon(ToolIcon kind, const QColor& colour) { return QIcon(new PaintedIcon(kind, colour)); }

}  
