
#include "src/ui/armed_search.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMouseEvent>

#include "src/ui/toolbar_icons.h"
#include "src/ui/typed_key.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcArmed, "haoma.notes.armed")

constexpr Qt::InputMethodHints kArmedHints =
    Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase;

bool InWindowOf(const QObject* watched, const QWidget* field) {
    const auto* widget = qobject_cast<const QWidget*>(watched);
    return widget != nullptr && widget->window() == field->window();
}

}  

ArmedSearch::ArmedSearch(QLineEdit* field, Hooks hooks, QObject* parent)
    : QObject(parent),
      field_(field),
      hooks_(std::move(hooks)),
      plainGlass_(ToolbarIcon(ToolIcon::Search)),
      hints_(field->inputMethodHints()) {
    glass_ = field_->addAction(plainGlass_, QLineEdit::LeadingPosition);
    idle_.setSingleShot(true);
    idle_.setInterval(kDisarmAfter);
    connect(&idle_, &QTimer::timeout, this, [this] {
        qCDebug(lcArmed) << "no key for" << kDisarmAfter.count() << "s";
        Leave();
    });
}

void ArmedSearch::Leave() {
    if (hooks_.leave) {
        hooks_.leave();
    }
}

void ArmedSearch::Arm(const QColor& colour) {
    if (armed_) {
        return;
    }
    armed_ = true;
    field_->setAttribute(Qt::WA_InputMethodEnabled, false);
    field_->setInputMethodHints(kArmedHints);
    glass_->setIcon(ToolbarIcon(ToolIcon::Search, colour));
    field_->setFocus(Qt::ShortcutFocusReason);
    QCoreApplication::instance()->installEventFilter(this);
    focusWatch_ = connect(qApp, &QApplication::focusChanged, this, [this](QWidget*  , QWidget* now) {
        if (armed_ && now != nullptr && now != field_ && now->window() == field_->window()) {
            qCDebug(lcArmed) << "the focus moved while armed; back to the field";
            field_->setFocus(Qt::OtherFocusReason);
        }
    });
    idle_.start();
    qCDebug(lcArmed) << "armed";
}

void ArmedSearch::Disarm() {
    if (!armed_) {
        return;
    }
    armed_ = false;
    idle_.stop();
    QCoreApplication::instance()->removeEventFilter(this);
    disconnect(focusWatch_);
    if (!submitting_) {
        pin_.Clear();
    }
    field_->setInputMethodHints(hints_);
    field_->setAttribute(Qt::WA_InputMethodEnabled, true);
    glass_->setIcon(plainGlass_);
    qCDebug(lcArmed) << "disarmed";
}

bool ArmedSearch::eventFilter(QObject* watched, QEvent* event) {
    if (!armed_ || !InWindowOf(watched, field_)) {
        return QObject::eventFilter(watched, event);
    }
    const bool atField = watched == field_ || field_->isAncestorOf(qobject_cast<const QWidget*>(watched));
    switch (event->type()) {
        case QEvent::ShortcutOverride: {
            const auto* key = dynamic_cast<const QKeyEvent*>(event);
            if (key != nullptr && (key->modifiers() & Qt::AltModifier) != 0 &&
                (key->modifiers() & Qt::ControlModifier) == 0 && !key->text().isEmpty()) {
                event->accept();
                return true;
            }
            return false;
        }
        case QEvent::KeyPress: {
            const auto* key = dynamic_cast<const QKeyEvent*>(event);
            if (key != nullptr && key->key() == Qt::Key_Escape) {
                return false;
            }
            if (key != nullptr) {
                TakeKey(*key);
            }
            event->accept();
            return true;
        }
        case QEvent::KeyRelease:
            event->accept();
            return true;
        case QEvent::InputMethod:
            return true;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick: {
            const auto* mouse = dynamic_cast<const QMouseEvent*>(event);
            if (!atField) {
                if (event->type() == QEvent::MouseButtonPress) {
                    qCDebug(lcArmed) << "a click outside the field";
                    Leave();
                }
                return false;
            }
            return mouse != nullptr && mouse->button() == Qt::MiddleButton;
        }
        case QEvent::ContextMenu:
        case QEvent::DragEnter:
        case QEvent::DragMove:
        case QEvent::Drop:
            return atField;
        default:
            return QObject::eventFilter(watched, event);
    }
}

void ArmedSearch::TakeKey(const QKeyEvent& key) {
    if (key.key() == Qt::Key_Return || key.key() == Qt::Key_Enter) {
        Submit();
        return;
    }
    idle_.start();
    if (key.key() == Qt::Key_Backspace) {
        pin_.RemoveLast();
        return;
    }
    if (TypesText(key) && !pin_.Append(key.text())) {
        qCDebug(lcArmed) << "a key past" << SecretText::kPinBytes << "bytes; dropped";
    }
}

void ArmedSearch::Submit() {
    submitting_ = true;
    if (hooks_.submit) {
        hooks_.submit(pin_);
    }
    submitting_ = false;
    pin_.Clear();
    Disarm();
}

}  
