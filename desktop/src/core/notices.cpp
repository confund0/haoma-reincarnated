
#include "src/core/notices.h"

#include <QDateTime>

#include <algorithm>
#include <chrono>

#include "src/core/missing_parts.h"

namespace haoma::desktop::notices {
namespace {

constexpr qint64 kMsPerDay = std::chrono::milliseconds(std::chrono::days(1)).count();

int NextStep(const StatusPart& status, const QString& id) {
    const auto found = status.noticeSnooze.constFind(id);
    const int prior = found == status.noticeSnooze.cend() ? -1 : found->step;
    return std::clamp(prior + 1, 0, static_cast<int>(kSnoozeDays.size()) - 1);
}

int CardStep(const StatusPart& status, const QList<Notice>& live) {
    int step = static_cast<int>(kSnoozeDays.size()) - 1;
    for (const Notice& notice : live) {
        step = std::min(step, NextStep(status, notice.id));
    }
    return step;
}

qint64 UntilOf(const StatusPart& status, const QString& id) {
    return status.noticeSnooze.value(id).until;
}

}  

QList<Notice> All(const StatusPart& status) {
    QList<Notice> out;
    if (!status.noticeSnoozeRead) {
        return out;
    }
    if (status.passphraseIsDefault && status.saysPassphraseIsDefault) {
        const QString id = kPassphraseIsDefault;
        out.append(Notice{.id = id,
                          .severity = Severity::Severe,
                          .title = QStringLiteral("Default passphrase in use"),
                          .body = QStringLiteral("Your vault opens with the install-shipped passphrase. "
                                                 "Anyone at this computer can unlock Haoma. "
                                                 "Set a custom passphrase in Settings → Security."),
                          .snoozeUntil = UntilOf(status, id)});
    }
    if (status.destroyAttempts.has_value() && status.destroyAttempts->count > 0) {
        const QString id = kDestroyAttempts;
        out.append(Notice{.id = id,
                          .severity = Severity::Warn,
                          .title = QStringLiteral("Failed destroy attempts"),
                          .body = DestroyAttemptsBody(*status.destroyAttempts),
                          .snoozeUntil = UntilOf(status, id)});
    }
    for (const QString& part : status.missingParts) {
        const QString id = kMissingPartPrefix + part;
        const missing_parts::Words words = missing_parts::WordsOf(part, status.osId);
        out.append(Notice{.id = id,
                          .severity = Severity::Warn,
                          .title = QStringLiteral("%1 missing").arg(words.name),
                          .body = words.without + QLatin1Char(' ') + words.install,
                          .snoozeUntil = UntilOf(status, id)});
    }
    return out;
}

QList<Notice> Live(const StatusPart& status, qint64 nowMs) {
    QList<Notice> out = All(status);
    out.removeIf([nowMs](const Notice& notice) { return notice.snoozeUntil > nowMs; });
    return out;
}

std::optional<Severity> Outline(const QList<Notice>& live) {
    if (live.isEmpty()) {
        return std::nullopt;
    }
    const bool severe =
        std::ranges::any_of(live, [](const Notice& notice) { return notice.severity == Severity::Severe; });
    return severe ? Severity::Severe : Severity::Warn;
}

NoticeSnooze NextSnooze(const StatusPart& status, const QList<Notice>& live, qint64 nowMs) {
    const int step = CardStep(status, live);
    return NoticeSnooze{.until = nowMs + (kSnoozeDays.at(static_cast<std::size_t>(step)) * kMsPerDay), .step = step};
}

QString SnoozeLabel(const StatusPart& status, const QList<Notice>& live) {
    return QStringLiteral("Snooze %1d").arg(kSnoozeDays.at(static_cast<std::size_t>(CardStep(status, live))));
}

QString DestroyAttemptsBody(const DestroyAttempts& attempts) {
    const bool one = attempts.count == 1;
    const QString many = one ? QStringLiteral("One wrong attempt.") : QStringLiteral("%1 wrong attempts.").arg(attempts.count);
    const QString head = QStringLiteral("Somebody tried the destroy PIN on this device. %1").arg(many);
    if (attempts.lastAt <= 0) {
        return head;
    }
    const QString when = QDateTime::fromSecsSinceEpoch(attempts.lastAt).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    const QString tail = one ? QStringLiteral("It was at %1.").arg(when) : QStringLiteral("The last one was at %1.").arg(when);
    return head + QLatin1Char(' ') + tail;
}

}  
