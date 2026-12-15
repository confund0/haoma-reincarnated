
#include "src/ui/messenger/copy_route.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMenu>
#include <QMimeData>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QUrl>

#include "src/app/clipboard_owner.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcCopyRoute, "haoma.messenger.copy")

}  

CopyRoute::CopyRoute(QWidget* field, QLineEdit* line, QPlainTextEdit* box)
    : QObject(field), line_(line), box_(box) {
    setObjectName(QStringLiteral("copyRoute"));
    field->installEventFilter(this);
    if (box_ != nullptr) {
        box_->viewport()->installEventFilter(this);
    }
}

CopyRoute* CopyRoute::Install(QLineEdit* field) { return new CopyRoute(field, field, nullptr); }

CopyRoute* CopyRoute::Install(QPlainTextEdit* field) { return new CopyRoute(field, nullptr, field); }

CopyRoute* CopyRoute::Of(QWidget* widget) {
    if (widget == nullptr) {
        return nullptr;
    }
    return widget->findChild<CopyRoute*>(QStringLiteral("copyRoute"), Qt::FindDirectChildrenOnly);
}

QString CopyRoute::Selected() const {
    if (line_ != nullptr) {
        return line_->selectedText();
    }
    return box_->textCursor().selection().toPlainText();
}

void CopyRoute::Copy() {
    const QString text = Selected();
    if (text.isEmpty()) {
        qCDebug(lcCopyRoute) << "decided: copy with no selection; nothing sent";
        return;
    }
    qCDebug(lcCopyRoute) << "a field's selection goes to copy";
    emit Wanted(text);
}

void CopyRoute::Cut() {
    if (Selected().isEmpty()) {
        qCDebug(lcCopyRoute) << "decided: cut with no selection; nothing sent";
        return;
    }
    const bool readOnly = line_ != nullptr ? line_->isReadOnly() : box_->isReadOnly();
    if (readOnly) {
        qCDebug(lcCopyRoute) << "decided: cut in a read-only field; nothing sent";
        return;
    }
    Copy();
    if (line_ != nullptr) {
        line_->del();
        return;
    }
    QTextCursor cursor = box_->textCursor();
    cursor.removeSelectedText();
    box_->setTextCursor(cursor);
}

void CopyRoute::ShowMenu(const QPoint& globalPos) {
    QMenu* menu = line_ != nullptr ? line_->createStandardContextMenu() : box_->createStandardContextMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (QAction* action : menu->actions()) {
        if (action->objectName() == QLatin1StringView("edit-copy")) {
            disconnect(action, &QAction::triggered, nullptr, nullptr);
            connect(action, &QAction::triggered, this, &CopyRoute::Copy);
        } else if (action->objectName() == QLatin1StringView("edit-cut")) {
            disconnect(action, &QAction::triggered, nullptr, nullptr);
            connect(action, &QAction::triggered, this, &CopyRoute::Cut);
        }
    }
    menu->popup(globalPos);
}

bool CopyRoute::eventFilter(QObject* watched, QEvent* event) {
    if (const auto* key = dynamic_cast<const QKeyEvent*>(event); key != nullptr && event->type() == QEvent::KeyPress) {
        if (key->matches(QKeySequence::Copy)) {
            Copy();
            return true;
        }
        if (key->matches(QKeySequence::Cut)) {
            Cut();
            return true;
        }
    }
    if (const auto* menu = dynamic_cast<const QContextMenuEvent*>(event)) {
        ShowMenu(menu->globalPos());
        return true;
    }
    return QObject::eventFilter(watched, event);
}

QMimeData* MarkedTextBox::createMimeDataFromSelection() const {
    auto* mime = new QMimeData;
    mime->setText(textCursor().selection().toPlainText());
    MarkHidden(*mime);
    return mime;
}

namespace {

QString FirstLocalFile(const QMimeData& source) {
    for (const QUrl& url : source.urls()) {
        if (url.isLocalFile()) {
            return url.toLocalFile();
        }
    }
    return {};
}

}  

bool MarkedTextBox::canInsertFromMimeData(const QMimeData* source) const {
    return source->hasImage() || !FirstLocalFile(*source).isEmpty() || QPlainTextEdit::canInsertFromMimeData(source);
}

void MarkedTextBox::insertFromMimeData(const QMimeData* source) {
    if (!TakeFile(*source)) {
        QPlainTextEdit::insertFromMimeData(source);
    }
}

void MarkedTextBox::dropEvent(QDropEvent* event) {
    if (TakeFile(*event->mimeData())) {
        QDragLeaveEvent leave;
        QPlainTextEdit::dragLeaveEvent(&leave);
        event->setDropAction(Qt::CopyAction);
        event->accept();
        return;
    }
    QPlainTextEdit::dropEvent(event);
}

bool MarkedTextBox::TakeFile(const QMimeData& source) {
    if (const QString path = FirstLocalFile(source); !path.isEmpty()) {
        qCDebug(lcCopyRoute) << "a local file pasted or dropped: the attach popup";
        emit FilePasted(path);
        return true;
    }
    if (source.hasImage() && source.text().isEmpty()) {
        qCDebug(lcCopyRoute) << "an image pasted or dropped: the attach popup";
        emit ImagePasted(qvariant_cast<QImage>(source.imageData()));
        return true;
    }
    return false;
}

}  
