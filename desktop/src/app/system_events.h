
#pragma once

#include <QObject>
#include <QTimer>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

class QGuiApplication;

namespace haoma::desktop {

class SystemEvents : public QObject {
   public:
    using Sink = std::function<void(std::string_view event)>;

    static constexpr std::chrono::seconds kClockTick{2};
    static constexpr std::chrono::seconds kSleptAtLeast{1};
    static constexpr int kSuspendCoversTicks = 5;

    struct ClockStep {
        std::optional<int> ticks;
        bool suspend = false;
    };
    [[nodiscard]] static constexpr ClockStep StepClock(std::optional<int> ticks, std::chrono::nanoseconds before,
                                                       std::chrono::nanoseconds now) {
        if (now - before >= kSleptAtLeast) {
            return {.ticks = std::nullopt, .suspend = !ticks.has_value()};
        }
        if (!ticks || *ticks + 1 >= kSuspendCoversTicks) {
            return {.ticks = std::nullopt, .suspend = false};
        }
        return {.ticks = *ticks + 1, .suspend = false};
    }

    static std::unique_ptr<SystemEvents> Start(QGuiApplication& app, Sink sink);

    ~SystemEvents() override = default;
    SystemEvents(const SystemEvents&) = delete;
    SystemEvents& operator=(const SystemEvents&) = delete;
    SystemEvents(SystemEvents&&) = delete;
    SystemEvents& operator=(SystemEvents&&) = delete;

    virtual void SleepReady() {}
    virtual void KeepAwake(bool  ) {}

   protected:
    SystemEvents(QGuiApplication& app, Sink sink);
    void Emit(std::string_view event);

   private:
    void Send(std::string_view event);
    void Tick();

    Sink sink_;
    QTimer clock_;
    std::chrono::nanoseconds slept_{};
    std::optional<int> ticksSinceSuspend_;
};

std::optional<std::chrono::nanoseconds> SleptSoFar();

}  
