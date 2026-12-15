
#pragma once

#include <QLatin1StringView>
#include <QList>
#include <QString>

#include <array>
#include <cstdint>
#include <optional>

#include "src/core/store.h"

namespace haoma::desktop::notices {

enum class Severity : std::uint8_t {
    Info,
    Warn,
    Severe,
};

inline constexpr QLatin1StringView kPassphraseIsDefault{"passphrase_is_default"};
inline constexpr QLatin1StringView kDestroyAttempts{"destroy_attempts_seen"};
inline constexpr QLatin1StringView kMissingPartPrefix{"missing_part_"};

inline constexpr std::array<int, 5> kSnoozeDays{1, 2, 3, 7, 7};

struct Notice {
    QString id;
    Severity severity = Severity::Info;
    QString title;
    QString body;
    qint64 snoozeUntil = 0;

    bool operator==(const Notice&) const = default;
};

[[nodiscard]] QList<Notice> All(const StatusPart& status);
[[nodiscard]] QList<Notice> Live(const StatusPart& status, qint64 nowMs);
[[nodiscard]] std::optional<Severity> Outline(const QList<Notice>& live);
[[nodiscard]] NoticeSnooze NextSnooze(const StatusPart& status, const QList<Notice>& live, qint64 nowMs);
[[nodiscard]] QString SnoozeLabel(const StatusPart& status, const QList<Notice>& live);
[[nodiscard]] QString DestroyAttemptsBody(const DestroyAttempts& attempts);

}  
