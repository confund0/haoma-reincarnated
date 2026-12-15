
#include <utility>

#include "src/app/audio_route.h"

namespace haoma::desktop {

std::unique_ptr<AudioRoute> AudioRoute::Start(Sink sink) {
    return std::unique_ptr<AudioRoute>(new AudioRoute(std::move(sink)));
}

}  
