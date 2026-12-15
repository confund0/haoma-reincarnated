
#include <time.h>

#include <chrono>
#include <cstdint>
#include <utility>

#include "src/app/system_events.h"

namespace haoma::desktop {

std::optional<std::chrono::nanoseconds> SleptSoFar() {
    const std::uint64_t all = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    const std::uint64_t awake = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (all == 0 || awake == 0) {
        return std::nullopt;
    }
    return std::chrono::nanoseconds(static_cast<std::int64_t>(all - awake));
}

std::unique_ptr<SystemEvents> SystemEvents::Start(QGuiApplication& app, Sink sink) {
    return std::unique_ptr<SystemEvents>(new SystemEvents(app, std::move(sink)));
}

}  
