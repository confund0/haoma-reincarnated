
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
#include <cstdint>
#include <utility>

#include "src/app/system_events.h"

namespace haoma::desktop {

std::optional<std::chrono::nanoseconds> SleptSoFar() {
    ULONGLONG awake = 0;
    if (QueryUnbiasedInterruptTime(&awake) == FALSE) {
        return std::nullopt;
    }
    const ULONGLONG all = GetTickCount64();
    constexpr std::int64_t kNanosPerUnit = 100;
    return std::chrono::milliseconds(static_cast<std::int64_t>(all)) -
           std::chrono::nanoseconds(static_cast<std::int64_t>(awake) * kNanosPerUnit);
}

std::unique_ptr<SystemEvents> SystemEvents::Start(QGuiApplication& app, Sink sink) {
    return std::unique_ptr<SystemEvents>(new SystemEvents(app, std::move(sink)));
}

}  
