
#include "src/ui/notes/notes_ask.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>

namespace haoma::desktop {

std::optional<QString> DialogAsk::Name(QWidget* parent, NotesQuestion question, const QString& current) {
    const QString title = question == NotesQuestion::Rename ? QStringLiteral("Rename folder") : QStringLiteral("New folder");
    bool ok = false;
    const QString name = QInputDialog::getText(parent, title, QStringLiteral("Name:"), QLineEdit::Normal, current, &ok);
    if (!ok) {
        return std::nullopt;
    }
    return name;
}

bool DialogAsk::Confirm(QWidget* parent, NotesQuestion question) {
    const bool all = question == NotesQuestion::EmptyTrash;
    const QString title = all ? QStringLiteral("Empty trash") : QStringLiteral("Delete forever");
    const QString text = all ? QStringLiteral("Delete every item in the trash forever?")
                             : QStringLiteral("Delete this item forever?");
    return QMessageBox::question(parent, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) ==
           QMessageBox::Yes;
}

}  
