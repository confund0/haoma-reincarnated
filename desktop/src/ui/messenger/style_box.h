
#pragma once

#include <QWidget>

#include <array>

#include "src/core/styling.h"

class QToolButton;

namespace haoma::desktop {

class StyleBox final : public QWidget {
    Q_OBJECT

   public:
    explicit StyleBox(QWidget* parent);

    void SetToggles(const std::array<styling::Toggle, 4>& toggles);
    void PlaceAbove(const QRect& anchor);

   signals:
    void Toggled(styling::Mark mark);

   private:
    std::array<QToolButton*, 4> buttons_{};
};

}  
