
#include "src/ui/messenger/status_light.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QLoggingCategory>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QRectF>
#include <QTimer>

#include <array>
#include <utility>

#include "src/core/store.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcLight, "haoma.messenger.light")

constexpr double kLightWidth = 10;
constexpr double kLightHeight = 4;
constexpr double kLightGap = 2;
constexpr double kLightCorner = 1;
constexpr int kLights = 3;
constexpr int kStripWidth = 20;
constexpr double kOutlinePad = 2;
constexpr double kOutlineCorner = 3;
constexpr int kOutlineRoom = 6;
constexpr double kHalfPixel = 0.5;

}  

StatusLight::StatusLight(const StatusPart* status, QWidget* parent)
    : QToolButton(parent), status_(status), theme_(&theme::DefaultTheme()), seenPushes_(status->backendPushes) {
    setObjectName(QStringLiteral("messengerStatusLight"));
    setToolTip(QStringLiteral("Status"));
    setAccessibleName(QStringLiteral("Status"));
    setFocusPolicy(Qt::NoFocus);
    auto* tick = new QTimer(this);
    tick->setInterval(kTick);
    connect(tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    tick->start();
}

StatusLight::Lamp StatusLight::LocalLamp(const StatusPart& status, std::optional<std::chrono::seconds> age) {
    if (status.backend.torUnreachable) {
        return Lamp::Bad;
    }
    if (!age) {
        return Lamp::Expired;
    }
    if (*age <= kLocalFresh) {
        return status.backend.torReady ? Lamp::Ok : Lamp::Warn;
    }
    return *age <= kLocalStale ? Lamp::Warn : Lamp::Expired;
}

StatusLight::Lamp StatusLight::Local() const {
    std::optional<std::chrono::seconds> age;
    if (age_.isValid()) {
        age = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::milliseconds(age_.elapsed()));
    }
    return LocalLamp(*status_, age);
}

StatusLight::Lamp StatusLight::Top() const {
    const QString peer = shownPeer_ ? shownPeer_() : QString();
    return status::ReachLamp(status::TopReach(*status_, peer), QDateTime::currentSecsSinceEpoch());
}

StatusLight::Lamp StatusLight::Middle() const {
    return status::ReachLamp(status::MiddleReach(*status_), QDateTime::currentSecsSinceEpoch());
}

void StatusLight::SetShownPeer(ShownPeer shownPeer) {
    shownPeer_ = std::move(shownPeer);
    update();
}

void StatusLight::Follow() {
    update();
    if (status_->backendPushes == 0) {
        if (age_.isValid()) {
            qCDebug(lcLight) << "push count 0: the age is forgotten";
        }
        seenPushes_ = 0;
        age_.invalidate();
        return;
    }
    if (status_->backendPushes == seenPushes_) {
        return;
    }
    const bool first = !age_.isValid();
    seenPushes_ = status_->backendPushes;
    age_.start();
    if (first) {
        qCDebug(lcLight) << "first backend status seen by the light";
    }
}

void StatusLight::contextMenuEvent(QContextMenuEvent* event) {
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("statusLightMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction* reset = menu->addAction(QStringLiteral("Reset Tor"));
    reset->setObjectName(QStringLiteral("statusLightResetTor"));
    reset->setEnabled(status_->resetId.isEmpty());
    connect(reset, &QAction::triggered, this, &StatusLight::ResetTorWanted);
    qCDebug(lcLight) << "menu; reset tor on" << reset->isEnabled();
    menu->popup(event->globalPos());
}

void StatusLight::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    update();
}

QSize StatusLight::sizeHint() const {
    const int height = static_cast<int>((kLights * kLightHeight) + ((kLights - 1) * kLightGap));
    return {kStripWidth, height + kOutlineRoom};
}

QColor StatusLight::Colour(Lamp lamp) const {
    switch (lamp) {
        case Lamp::Ok:
            return theme::Color(*theme_, theme::Role::COk);
        case Lamp::Warn:
            return theme::Color(*theme_, theme::Role::CWarn);
        case Lamp::Bad:
            return theme::Color(*theme_, theme::Role::CDanger);
        case Lamp::Expired:
            break;
    }
    return theme::Color(*theme_, theme::Role::Divider);
}

void StatusLight::paintEvent(QPaintEvent* event) {
    QToolButton::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const std::array<Lamp, kLights> lamps{Top(), Middle(), Local()};
    if (lamps.at(0) != drawnTop_ || lamps.at(1) != drawnMiddle_) {
        qCDebug(lcLight) << "top lamp" << static_cast<int>(lamps.at(0)) << "middle lamp"
                         << static_cast<int>(lamps.at(1));
        drawnTop_ = lamps.at(0);
        drawnMiddle_ = lamps.at(1);
    }
    const double stripHeight = (kLights * kLightHeight) + ((kLights - 1) * kLightGap);
    const double left = (width() - kLightWidth) / 2;
    const double top = (height() - stripHeight) / 2;
    for (int light = 0; light < kLights; ++light) {
        p.setBrush(Colour(lamps.at(static_cast<std::size_t>(light))));
        p.drawRoundedRect(QRectF(left, top + (light * (kLightHeight + kLightGap)), kLightWidth, kLightHeight),
                          kLightCorner, kLightCorner);
    }
    const std::optional<notices::Severity> outline =
        notices::Outline(notices::Live(*status_, QDateTime::currentMSecsSinceEpoch()));
    if (outline != drawnOutline_) {
        qCDebug(lcLight) << "notice outline" << (outline ? static_cast<int>(*outline) : -1);
        drawnOutline_ = outline;
    }
    if (outline) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Colour(*outline == notices::Severity::Severe ? Lamp::Bad : Lamp::Warn), 1));
        const double edge = kOutlinePad + kHalfPixel;
        p.drawRoundedRect(QRectF(left - edge, top - edge, kLightWidth + (2 * edge), stripHeight + (2 * edge)),
                          kOutlineCorner, kOutlineCorner);
    }
}

}  
