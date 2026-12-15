
#include "src/app/system_events.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#if QT_CONFIG(sessionmanager)
#include <QSessionManager>
#endif

#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcSystem, "haoma.system")

}  

SystemEvents::SystemEvents(QGuiApplication& app, Sink sink) : sink_(std::move(sink)) {
#if QT_CONFIG(sessionmanager)
    connect(&app, &QGuiApplication::commitDataRequest, this,
            [this](QSessionManager&  ) { Emit(system_events::kSessionEnding); });
#else
    Q_UNUSED(app);
    qCDebug(lcSystem) << "this Qt has no session manager; no session_ending";
#endif
    const std::optional<std::chrono::nanoseconds> slept = SleptSoFar();
    if (!slept) {
        qCDebug(lcSystem) << "no clock for the time slept; no clock check";
        return;
    }
    slept_ = *slept;
    clock_.setTimerType(Qt::CoarseTimer);
    clock_.setInterval(kClockTick);
    connect(&clock_, &QTimer::timeout, this, [this] { Tick(); });
    clock_.start();
}

void SystemEvents::Emit(std::string_view event) {
    if (event == system_events::kSuspend) {
        ticksSinceSuspend_ = 0;
    }
    Send(event);
}

void SystemEvents::Send(std::string_view event) {
    qCDebug(lcSystem).noquote() << "system event" << QLatin1StringView(event.data(), static_cast<qsizetype>(event.size()));
    sink_(event);
}

void SystemEvents::Tick() {
    const std::optional<std::chrono::nanoseconds> now = SleptSoFar();
    if (!now) {
        qCDebug(lcSystem) << "the clock for the time slept failed; this tick checks nothing";
        return;
    }
    const std::chrono::nanoseconds before = std::exchange(slept_, *now);
    const ClockStep step = StepClock(ticksSinceSuspend_, before, *now);
    const bool slept = *now - before >= kSleptAtLeast;
    if (!slept && ticksSinceSuspend_ && !step.ticks) {
        qCDebug(lcSystem) << "no sleep followed the last suspend";
    }
    ticksSinceSuspend_ = step.ticks;
    if (!slept) {
        return;
    }
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(*now - before).count();
    if (!step.suspend) {
        qCDebug(lcSystem) << "slept" << seconds << "s; its suspend went out before the sleep";
        return;
    }
    qCDebug(lcSystem) << "slept" << seconds << "s with no suspend; suspend after the wake";
    Send(system_events::kSuspend);
}

}  
