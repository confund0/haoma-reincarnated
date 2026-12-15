
#include <utility>

#include "src/app/system_events.h"

namespace haoma::desktop {

std::optional<std::chrono::nanoseconds> SleptSoFar() { return std::nullopt; }

std::unique_ptr<SystemEvents> SystemEvents::Start(QGuiApplication& app, Sink sink) {
    return std::unique_ptr<SystemEvents>(new SystemEvents(app, std::move(sink)));
}

}  
