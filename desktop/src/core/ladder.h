
#pragma once

#include <QLatin1StringView>
#include <QStringView>

#include <optional>

namespace haoma::desktop::ladder {

inline constexpr QLatin1StringView kPending("pending");
inline constexpr QLatin1StringView kEnqueued("enqueued");
inline constexpr QLatin1StringView kSent("sent");
inline constexpr QLatin1StringView kDelivered("delivered");
inline constexpr QLatin1StringView kRead("read");
inline constexpr QLatin1StringView kFailed("failed");

inline std::optional<int> DeliveryRank(QStringView state) {
    if (state.isEmpty()) {
        return 0;
    }
    if (state == kPending || state == kEnqueued) {
        return 1;
    }
    if (state == kSent) {
        return 2;
    }
    if (state == kDelivered) {
        return 3;
    }
    if (state == kRead) {
        return 4;
    }
    return std::nullopt;
}

inline bool DeliveryOutranks(QStringView cur, QStringView next) {
    const std::optional<int> curRank = DeliveryRank(cur);
    const std::optional<int> nextRank = DeliveryRank(next);
    if (!curRank || !nextRank) {
        return false;
    }
    return *nextRank > *curRank;
}

inline bool DeliveryAdvances(QStringView cur, QStringView next) {
    if (next.isEmpty() || cur == next) {
        return false;
    }
    if (cur.isEmpty()) {
        return true;
    }
    if (next == kFailed) {
        return cur != kDelivered && cur != kRead;
    }
    return DeliveryOutranks(cur, next);
}

}  
