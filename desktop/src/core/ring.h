
#pragma once

#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace haoma::desktop {
struct Store;
}

namespace haoma::desktop::ring {

struct Plan {
    QString callId;
    bool video = false;
    QString label;
    bool buttons = true;
    bool declineOnly = false;
    bool loop = false;

    bool operator==(const Plan&) const = default;
};

struct Decision {
    QString callId;
    std::optional<Plan> plan;
    const char* skip = nullptr;
};

[[nodiscard]] Decision Decide(const Store& store);

inline constexpr int kToneRate = 48000;
[[nodiscard]] std::vector<std::int16_t> Tone(int rate);

}  
