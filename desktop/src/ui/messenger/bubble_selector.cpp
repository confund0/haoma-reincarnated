
#include "src/ui/messenger/bubble_selector.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMimeData>
#include <QMouseEvent>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QWheelEvent>

#include <cmath>
#include <utility>

#include "src/app/clipboard_owner.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcSelector, "haoma.messenger.timeline")

}  

BubbleSelector::BubbleSelector(QWidget* list) : QTextEdit(list) {
    setObjectName(QStringLiteral("bubbleSelector"));
    setReadOnly(true);
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setUndoRedoEnabled(false);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setViewportMargins(0, 0, 0, 0);
    setLineWrapMode(QTextEdit::FixedPixelWidth);
    setAutoFillBackground(false);
    viewport()->setAutoFillBackground(false);
    viewport()->setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    connect(this, &QTextEdit::selectionChanged, this, &BubbleSelector::FollowSelection);
    hide();
}

void BubbleSelector::Take(const QString& key, const QTextDocument& source) {
    setting_ = true;
    key_ = key;
    QTextDocument* old = document();
    const bool ours = old != nullptr && old->parent() == this;
    QTextDocument* copy = source.clone(this);
    copy->setDocumentMargin(source.documentMargin());
    setDocument(copy);
    if (ours) {
        delete old;
    }
    font_ = source.defaultFont();
    copy->setDefaultFont(font_);
    setLineWrapColumnOrWidth(static_cast<int>(std::ceil(source.textWidth())));
    setting_ = false;
}

void BubbleSelector::Select(int start, int end) {
    setting_ = true;
    QTextCursor cursor(document());
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    setTextCursor(cursor);
    setting_ = false;
}

void BubbleSelector::FollowSelection() {
    if (setting_) {
        return;
    }
    const QTextCursor cursor = textCursor();
    emit Selected(key_, cursor.selectionStart(), cursor.selectionEnd());
}

void BubbleSelector::paintEvent(QPaintEvent*  ) {
}

void BubbleSelector::keyPressEvent(QKeyEvent* event) {
    if (event->matches(QKeySequence::Copy)) {
        qCDebug(lcSelector) << "the copy key in a bubble";
        emit CopyWanted();
        event->accept();
        return;
    }
    const Qt::KeyboardModifiers held = event->modifiers() & ~(Qt::KeypadModifier | Qt::ControlModifier);
    const bool plain = held == Qt::NoModifier;
    switch (event->key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
        case Qt::Key_Home:
        case Qt::Key_End:
            if (plain) {
                emit ScrollKey(event->key());
                event->accept();
                return;
            }
            break;
        default:
            break;
    }
    QTextEdit::keyPressEvent(event);
}

void BubbleSelector::mousePressEvent(QMouseEvent* event) {
    pressedLink_ = event->button() == Qt::LeftButton ? anchorAt(event->position().toPoint()) : QString();
    QTextEdit::mousePressEvent(event);
}

void BubbleSelector::mouseMoveEvent(QMouseEvent* event) {
    QTextEdit::mouseMoveEvent(event);
    viewport()->setCursor(anchorAt(event->position().toPoint()).isEmpty() ? Qt::IBeamCursor
                                                                          : Qt::PointingHandCursor);
}

void BubbleSelector::mouseReleaseEvent(QMouseEvent* event) {
    QTextEdit::mouseReleaseEvent(event);
    const QString pressed = std::exchange(pressedLink_, QString());
    if (event->button() != Qt::LeftButton || pressed.isEmpty() || textCursor().hasSelection() ||
        anchorAt(event->position().toPoint()) != pressed) {
        return;
    }
    qCDebug(lcSelector) << "a link clicked through the selector";
    emit LinkClicked(pressed);
}

void BubbleSelector::wheelEvent(QWheelEvent* event) {
    QWheelEvent moved(mapToParent(event->position()), event->globalPosition(), event->pixelDelta(),
                      event->angleDelta(), event->buttons(), event->modifiers(), event->phase(), event->inverted(),
                      event->source());
    QCoreApplication::sendEvent(parentWidget(), &moved);
    event->setAccepted(moved.isAccepted());
}

void BubbleSelector::contextMenuEvent(QContextMenuEvent* event) {
    emit MenuWanted(event->pos(), event->globalPos());
    event->accept();
}

void BubbleSelector::changeEvent(QEvent* event) {
    QTextEdit::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        document()->setDefaultFont(font_);
    }
}

QMimeData* BubbleSelector::createMimeDataFromSelection() const {
    auto* mime = new QMimeData;
    mime->setText(textCursor().selection().toPlainText());
    MarkHidden(*mime);
    return mime;
}

}  
