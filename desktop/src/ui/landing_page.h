
#pragma once

#include <QWidget>

namespace haoma::desktop {

class LandingPage final : public QWidget {
    Q_OBJECT

   public:
    explicit LandingPage(QWidget* parent = nullptr);

    [[nodiscard]] static QString Statement();
};

}  
