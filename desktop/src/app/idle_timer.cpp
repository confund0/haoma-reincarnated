
#include "src/app/idle_timer.h"

#include <QCoreApplication>
#include <QEvent>
#include <QInputMethodEvent>
#include <QLoggingCategory>

#include <algorithm>
#include <utility>

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcIdle, "haoma.idle")

constexpr std::chrono::milliseconds kLongestWait{std::chrono::hours(1)};

bool IsInput(const QEvent& event) {
    switch (event.type()) {
        case QEvent::InputMethod: {
            const auto* text = dynamic_cast<const QInputMethodEvent*>(&event);
            return text != nullptr && (!text->commitString().isEmpty() || !text->preeditString().isEmpty());
        }
        case QEvent::KeyPress:
        case QEvent::Shortcut:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
            return true;
        default:
            return false;
    }
}

}  

IdleTimer::IdleTimer(QCoreApplication& app, std::function<void()> idle) : app_(app), idle_(std::move(idle)) {
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::CoarseTimer);
    connect(&timer_, &QTimer::timeout, this, &IdleTimer::Check);
    sinceInput_.start();
    app_.installEventFilter(this);
}

IdleTimer::~IdleTimer() { app_.removeEventFilter(this); }

void IdleTimer::SetRunning(bool running) {
    if (running == running_) {
        return;
    }
    running_ = running;
    if (!running) {
        timer_.stop();
        qCDebug(lcIdle) << "idle timer stopped";
        return;
    }
    sinceInput_.restart();
    qCDebug(lcIdle) << "idle timer started," << timeout_.count() << "ms";
    Wait();
}

void IdleTimer::SetTimeout(std::chrono::milliseconds timeout) {
    if (timeout.count() <= 0) {
        qCDebug(lcIdle) << "idle timeout" << timeout.count() << "ms not taken; kept" << timeout_.count() << "ms";
        return;
    }
    if (timeout == timeout_) {
        return;
    }
    timeout_ = timeout;
    qCDebug(lcIdle) << "idle timeout now" << timeout_.count() << "ms";
    if (running_) {
        Wait();
    }
}

bool IdleTimer::eventFilter(QObject* watched, QEvent* event) {
    if (IsInput(*event)) {
        sinceInput_.restart();
    }
    return QObject::eventFilter(watched, event);
}

void IdleTimer::Wait() {
    const std::chrono::milliseconds passed{sinceInput_.elapsed()};
    const std::chrono::milliseconds left = timeout_ - passed;
    timer_.start(std::clamp(left, std::chrono::milliseconds(0), kLongestWait));
}

void IdleTimer::Check() {
    if (!running_) {
        return;
    }
    const std::chrono::milliseconds passed{sinceInput_.elapsed()};
    if (passed < timeout_) {
        qCDebug(lcIdle) << "input" << passed.count() << "ms ago; waits for the rest";
        Wait();
        return;
    }
    qCDebug(lcIdle) << "no input for" << passed.count() << "ms; idle";
    running_ = false;
    idle_();
}

}  
