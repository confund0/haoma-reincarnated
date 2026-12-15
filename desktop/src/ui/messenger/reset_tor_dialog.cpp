
#include "src/ui/messenger/reset_tor_dialog.h"

#include <QPushButton>
#include <QString>

namespace haoma::desktop {

ResetTorDialog::ResetTorDialog(QWidget* parent) : QMessageBox(parent) {
    setObjectName(QStringLiteral("resetTorDialog"));
    setWindowTitle(QStringLiteral("Reset Tor?"));
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_DeleteOnClose);
    setIcon(QMessageBox::NoIcon);
    setTextFormat(Qt::PlainText);
    setText(QStringLiteral("Reset Tor?"));
    setInformativeText(
        QStringLiteral("This device's tor and daemons restart. Contacts cannot reach it for a short while, "
                       "and calls and file transfers in progress end."));
    QPushButton* cancel = addButton(QMessageBox::Cancel);
    cancel->setObjectName(QStringLiteral("resetTorCancel"));
    QPushButton* reset = addButton(QStringLiteral("Reset"), QMessageBox::DestructiveRole);
    reset->setObjectName(QStringLiteral("resetTorReset"));
    setDefaultButton(cancel);
    setEscapeButton(cancel);
    connect(reset, &QPushButton::clicked, this, &ResetTorDialog::Confirmed);
}

}  
