#include "src/ui/messenger/in_window_popup.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>

#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcMessenger, "haoma.messenger")

constexpr double kPopupRadius = 12;
constexpr double kHalfPen = 0.5;
constexpr float kScrimAlpha = 0.6F;

}  

using theme::Role;

InWindowPopup::InWindowPopup(const theme::Theme& theme, QWidget* parent)
    : QWidget(parent), theme_(&theme), panel_(new QWidget(this)) {
    panel_->setObjectName(QStringLiteral("inWindowPopupPanel"));
    panel_->setAttribute(Qt::WA_TranslucentBackground);
    panel_->installEventFilter(this);
    hide();
    if (parent != nullptr) {
        parent->installEventFilter(this);
    }
}

QSize InWindowPopup::PanelSize(const QSize&  ) const { return panel_->sizeHint(); }

void InWindowPopup::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    update();
}

void InWindowPopup::Open(QWidget* focus) {
    focusBack_ = QApplication::focusWidget();
    show();
    raise();
    Place();
    if (focus != nullptr) {
        focus->setFocus(Qt::PopupFocusReason);
    } else {
        panel_->setFocus(Qt::PopupFocusReason);
    }
    qCDebug(lcMessenger) << "in-window popup" << objectName() << "opens";
}

void InWindowPopup::Close() {
    if (closed_) {
        return;
    }
    closed_ = true;
    hide();
    if (!focusBack_.isNull() && focusBack_->isVisible()) {
        focusBack_->setFocus(Qt::PopupFocusReason);
    }
    qCDebug(lcMessenger) << "in-window popup" << objectName() << "closes";
    emit Closed();
    deleteLater();
}

void InWindowPopup::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    QColor scrim = theme::Color(*theme_, Role::BgBase);
    scrim.setAlphaF(kScrimAlpha);
    painter.fillRect(rect(), scrim);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgBar));
    painter.drawRoundedRect(QRectF(panel_->geometry()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen),
                            kPopupRadius, kPopupRadius);
}

void InWindowPopup::SetDefaultButton(QPushButton* button) { default_ = button; }

bool InWindowPopup::Covers(const QWidget* widget) {
    for (const QWidget* at = widget; at != nullptr; at = at->parentWidget()) {
        for (const InWindowPopup* popup : at->findChildren<InWindowPopup*>(Qt::FindDirectChildrenOnly)) {
            if (!popup->closed_ && popup->isVisible()) {
                return true;
            }
        }
    }
    return false;
}

void InWindowPopup::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        Close();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        auto* focused = qobject_cast<QAbstractButton*>(QApplication::focusWidget());
        if (focused != nullptr && panel_->isAncestorOf(focused)) {
            focused->click();
            return;
        }
        if (!default_.isNull() && default_->isEnabled() && default_->isVisibleTo(this)) {
            default_->click();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void InWindowPopup::mousePressEvent(QMouseEvent* event) {
    if (!panel_->geometry().contains(event->position().toPoint())) {
        Close();
    }
    event->accept();
}

bool InWindowPopup::focusNextPrevChild(bool next) {
    if (closed_) {
        return QWidget::focusNextPrevChild(next);
    }
    QWidget* at = QApplication::focusWidget();
    if (at == nullptr || !panel_->isAncestorOf(at)) {
        at = panel_;
    }
    const auto following = [next](QWidget* from) {
        return next ? from->nextInFocusChain() : from->previousInFocusChain();
    };
    for (QWidget* step = following(at); ; step = following(step)) {
        if (panel_->isAncestorOf(step) && step->isVisibleTo(panel_) && step->isEnabled() &&
            (step->focusPolicy() & Qt::TabFocus) != 0) {
            step->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
            return true;
        }
        if (step == at) {
            break;
        }
    }
    return true;
}

bool InWindowPopup::eventFilter(QObject* watched, QEvent* event) {
    if ((watched == parentWidget() && event->type() == QEvent::Resize) ||
        (watched == panel_ && event->type() == QEvent::LayoutRequest)) {
        Place();
    }
    return QWidget::eventFilter(watched, event);
}

void InWindowPopup::Place() {
    if (parentWidget() == nullptr) {
        return;
    }
    setGeometry(parentWidget()->rect());
    const QSize size = PanelSize(parentWidget()->size()).boundedTo(this->size());
    QRect place(QPoint(), size);
    place.moveCenter(rect().center());
    panel_->setGeometry(place);
    update();
}

}  
