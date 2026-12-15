
#include "src/ui/messenger/file_dialogs.h"

#include <QPushButton>

#include "src/ui/forgetful_file_dialog.h"

namespace haoma::desktop {

namespace {

QString MimeOrUnknown(const QString& mime) { return mime.isEmpty() ? QStringLiteral("?") : mime; }

}  

QString OpenQuestion::MismatchWords(const Ask& ask) {
    return QStringLiteral("Sender claimed %1, bytes look like %2. Open anyway?")
        .arg(MimeOrUnknown(ask.declaredMime), MimeOrUnknown(ask.sniffedMime));
}

OpenQuestion::OpenQuestion(const Ask& ask, QWidget* parent)
    : QMessageBox(parent), chatId_(ask.chatId), msgId_(ask.msgId) {
    setObjectName(ask.mismatch ? QStringLiteral("fileTypeMismatch") : QStringLiteral("fileOpenConfirm"));
    const QString title = ask.mismatch ? QStringLiteral("Type mismatch") : QStringLiteral("Open in another app?");
    setWindowTitle(title);
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_DeleteOnClose);
    setIcon(QMessageBox::NoIcon);
    setTextFormat(Qt::PlainText);
    setText(title);
    setInformativeText(ask.mismatch ? MismatchWords(ask)
                                    : QStringLiteral("The file opens in the system's app for its type. That app "
                                                     "may keep it in its recent files."));
    QPushButton* cancel = addButton(QMessageBox::Cancel);
    cancel->setObjectName(QStringLiteral("fileOpenCancel"));
    QPushButton* open = addButton(QStringLiteral("Open"),
                                  ask.mismatch ? QMessageBox::DestructiveRole : QMessageBox::AcceptRole);
    open->setObjectName(QStringLiteral("fileOpenOpen"));
    setDefaultButton(cancel);
    setEscapeButton(cancel);
    connect(open, &QPushButton::clicked, this, &OpenQuestion::OpenConfirmed);
    connect(cancel, &QPushButton::clicked, this, &OpenQuestion::OpenCancelled);
}

ForgetfulFileDialog* NewSaveDialog(const SaveStart& start, QWidget* parent) {
    auto* dialog = new ForgetfulFileDialog(parent, QStringLiteral("Save as"), start.folder);
    dialog->setObjectName(QStringLiteral("fileSaveAsDialog"));
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setFileMode(QFileDialog::AnyFile);
    dialog->setOptions(QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->selectFile(start.name);
    return dialog;
}

}  
