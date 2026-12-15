
#include "src/app/panic_keys.h"

#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMetaObject>

#include <cstddef>
#include <utility>

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcPanic, "haoma.panic")

Qt::KeyboardModifiers Modifiers(const QKeyEvent& key) { return key.modifiers() & ~Qt::KeypadModifier; }

bool IsPanicCombo(const QKeyEvent& key) {
    return key.key() == Qt::Key_P && Modifiers(key) == (Qt::ControlModifier | Qt::ShiftModifier);
}

bool IsModifierKey(int key) {
    switch (key) {
        case Qt::Key_Shift:
        case Qt::Key_Control:
        case Qt::Key_Meta:
        case Qt::Key_Alt:
        case Qt::Key_AltGr:
        case Qt::Key_Super_L:
        case Qt::Key_Super_R:
        case Qt::Key_Hyper_L:
        case Qt::Key_Hyper_R:
            return true;
        default:
            return false;
    }
}

}  

PanicKeys::PanicKeys(QCoreApplication& app, std::function<void()> panic) : app_(app), panic_(std::move(panic)) {
    clock_.start();
    app_.installEventFilter(this);
}

PanicKeys::~PanicKeys() { app_.removeEventFilter(this); }

bool PanicKeys::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress) {
        return QObject::eventFilter(watched, event);
    }
    const auto* key = dynamic_cast<const QKeyEvent*>(event);
    if (key == nullptr) {
        return QObject::eventFilter(watched, event);
    }
    const bool first = watched->isWindowType();
    if (first && type == QEvent::ShortcutOverride) {
        OnPress(*key);
    }
    if (IsPanicCombo(*key)) {
        event->accept();
        return true;
    }
    return QObject::eventFilter(watched, event);
}

void PanicKeys::OnPress(const QKeyEvent& key) {
    if (key.isAutoRepeat() || IsModifierKey(key.key())) {
        return;
    }
    if (IsPanicCombo(key)) {
        counted_ = 0;
        qCDebug(lcPanic) << "Ctrl+Shift+P; panic";
        QMetaObject::invokeMethod(this, &PanicKeys::Panic, Qt::QueuedConnection);
        return;
    }
    if (key.key() == Qt::Key_Escape && Modifiers(key) == Qt::NoModifier) {
        CountEscape();
        return;
    }
    if (counted_ > 0) {
        qCDebug(lcPanic) << "Escape count dropped: another key";
        counted_ = 0;
    }
}

void PanicKeys::CountEscape() {
    const qint64 now = clock_.elapsed();
    while (counted_ > 0 && now - escapes_[0] > kEscapeWindow.count()) {
        escapes_[0] = escapes_[1];
        --counted_;
        qCDebug(lcPanic) << "an Escape older than" << kEscapeWindow.count() << "ms counts no more";
    }
    if (counted_ == 2) {
        counted_ = 0;
        qCDebug(lcPanic) << "Escape 3 of 3; panic";
        QMetaObject::invokeMethod(this, &PanicKeys::Panic, Qt::QueuedConnection);
        return;
    }
    escapes_.at(static_cast<std::size_t>(counted_)) = now;
    ++counted_;
    qCDebug(lcPanic) << "Escape" << counted_ << "of 3";
}

void PanicKeys::Panic() { panic_(); }

}  
