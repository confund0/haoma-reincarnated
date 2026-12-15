
#pragma once

#include <QProxyStyle>

namespace haoma::desktop::theme {

class Style final : public QProxyStyle {
    Q_OBJECT

   public:
    explicit Style(QObject* parent);

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget = nullptr) const override;

   private:
    static void DrawRadio(const QStyleOption* option, QPainter* painter);
};

[[nodiscard]] QStyle* NewStyle(QObject* parent);

}  
