
#pragma once

#include <QMessageBox>

class QWidget;

namespace haoma::desktop {

class ResetTorDialog final : public QMessageBox {
    Q_OBJECT

   public:
    explicit ResetTorDialog(QWidget* parent);

   signals:
    void Confirmed();
};

}  
