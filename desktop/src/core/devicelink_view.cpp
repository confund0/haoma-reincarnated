
#include <QChar>
#include <QLatin1StringView>

#include "src/core/devicelink.h"
#include "src/core/invites.h"

namespace haoma::desktop::devicelink {
namespace {

constexpr qsizetype kFourDigits = 4;
constexpr qsizetype kShortLength = 8;
constexpr qint64 kSecondsPerDay = qint64{24} * 60 * 60;

}  

View ViewOf(const LinkedDevicesPart& part) {
    if (part.guard && part.guard->waiting) {
        return View::Waiting;
    }
    if (part.run) {
        return View::Run;
    }
    if (part.devices && !part.devices->isEmpty()) {
        return View::Linked;
    }
    return View::Form;
}

bool JoinOffered(const Store& store) { return store.contacts.rows.isEmpty() && store.chats.rows.isEmpty(); }

QString PinNote(const QString& mine, const QString& other) {
    const QString a = mine.trimmed();
    const QString b = other.trimmed();
    if (!FourDigits(a) || !FourDigits(b)) {
        return {};
    }
    return a == b ? QString::fromUtf8(kPinMustDiffer) : QString();
}

bool FourDigits(const QString& pin) {
    if (pin.size() != kFourDigits) {
        return false;
    }
    for (const QChar& c : pin) {
        if (c < QChar(u'0') || c > QChar(u'9')) {
            return false;
        }
    }
    return true;
}

QString RunTitle(LinkMode mode) {
    switch (mode) {
        case LinkMode::Inviting:
            return QString::fromUtf8(kTabInvite);
        case LinkMode::Joining:
            return QString::fromUtf8(kTabJoin);
        case LinkMode::GuardOnly:
            break;
    }
    return QString::fromUtf8(kActionSetDestroyPin);
}

QString RunAction(LinkMode mode) {
    switch (mode) {
        case LinkMode::Inviting:
            return QString::fromUtf8(kActionInvite);
        case LinkMode::Joining:
            return QString::fromUtf8(kActionJoin);
        case LinkMode::GuardOnly:
            break;
    }
    return QString::fromUtf8(kActionSetDestroyPin);
}

QString ProbeStillWaiting(int attempt) {
    return QStringLiteral("still publishing this device's rendezvous (attempt %1). No answer yet.").arg(attempt);
}

QList<LogRow> LogRows(const LinkRun& run) {
    qsizetype spinAt = -1;
    if (run.busy) {
        for (qsizetype i = run.log.size() - 1; i >= 0; --i) {
            if (!run.log[i].aside && run.log[i].outcome == LinkOutcome::None) {
                spinAt = i;
                break;
            }
        }
    }
    QList<LogRow> rows;
    rows.reserve(run.log.size());
    for (qsizetype i = 0; i < run.log.size(); ++i) {
        const LinkLogLine& line = run.log[i];
        QString mark;
        if (!line.aside) {
            switch (line.outcome) {
                case LinkOutcome::Done:
                    mark = QString::fromUtf8(kMarkDone);
                    break;
                case LinkOutcome::Warning:
                    mark = QString::fromUtf8(kMarkWarning);
                    break;
                case LinkOutcome::Failed:
                    mark = QString::fromUtf8(kMarkFailed);
                    break;
                case LinkOutcome::None:
                    break;
            }
        }
        rows.append(LogRow{.text = line.text, .mark = mark, .aside = line.aside, .spinner = i == spinAt,
                           .torSlow = line.torSlow});
    }
    return rows;
}

QString JoinWaitLine(qint64 startedMs, qint64 nowMs) {
    const qint64 left = invites::JoinSecondsLeft(startedMs, nowMs);
    if (left == 0) {
        return QString::fromUtf8(kJoinWaitLinkNoAnswer);
    }
    if (left == 1) {
        return QStringLiteral("Waiting for Tor: 1 second left.");
    }
    return QStringLiteral("Waiting for Tor: %1 seconds left.").arg(left);
}

QString ShortPeerId(const QString& peerId) { return peerId.left(kShortLength); }

QString LinkedAtLine(qint64 linkedAt, qint64 now) {
    if (linkedAt <= 0) {
        return QStringLiteral("at an unknown time");
    }
    const qint64 days = (now - linkedAt) / kSecondsPerDay;
    if (days <= 0) {
        return QStringLiteral("today");
    }
    if (days == 1) {
        return QStringLiteral("yesterday");
    }
    return QStringLiteral("%1 days ago").arg(days);
}

bool SaltHeld(const LinkedDevicesPart& part, const QString& peerId) {
    return part.guard.has_value() && part.guard->saltHeld.contains(peerId);
}

bool GuardOnlyOffered(const LinkedDevicesPart& part) {
    return part.devices && !part.devices->isEmpty() && part.guard && !part.guard->set;
}

}  
