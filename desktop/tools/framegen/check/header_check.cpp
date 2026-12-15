
#include <cstddef>

#include "build/generated/haoma_wire_frames.h"

namespace {

constexpr bool AllWiresAreUnique() {
    for (std::size_t i = 0; i < haoma::wire::kFrames.size(); ++i) {
        for (std::size_t j = i + 1; j < haoma::wire::kFrames.size(); ++j) {
            if (haoma::wire::kFrames[i].wire == haoma::wire::kFrames[j].wire) {
                return false;
            }
        }
    }
    return true;
}

}  

static_assert(haoma::wire::kFrames.size() > 0, "kFrames must not be empty");
static_assert(AllWiresAreUnique(), "two frames share one wire string");

int main() { return 0; }
