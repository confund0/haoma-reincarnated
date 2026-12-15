
#include <QFile>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

#include "src/core/invites.h"

namespace haoma::desktop::invites {
namespace {

Q_LOGGING_CATEGORY(lcInviteWords, "haoma.invites")

constexpr QLatin1StringView kWordListPath{":/words/effshort_words.txt"};
constexpr qsizetype kWordsInAnInvite = 7;
constexpr qsizetype kShortLength = 8;
constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 60 * kMinute;
constexpr qint64 kDay = 24 * kHour;
constexpr qint64 kSecondMs = 1000;

QSet<QString> LoadWordList() {
    QSet<QString> words;
    QFile file{QString(kWordListPath)};
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qCWarning(lcInviteWords) << "the word list did not open; no words look valid";
        return words;
    }
    while (!file.atEnd()) {
        const QString word = QString::fromUtf8(file.readLine()).trimmed().toLower();
        if (!word.isEmpty()) {
            words.insert(word);
        }
    }
    qCDebug(lcInviteWords) << "word list:" << words.size() << "words";
    return words;
}

const QSet<QString>& WordList() {
    static const QSet<QString> words = LoadWordList();
    return words;
}

}  

QStringList SplitWords(const QString& text) {
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    return text.trimmed().split(whitespace, Qt::SkipEmptyParts);
}

bool LooksValid(const QStringList& words) {
    if (words.size() != kWordsInAnInvite) {
        return false;
    }
    const QSet<QString>& list = WordList();
    return std::ranges::all_of(words, [&list](const QString& word) { return list.contains(word.trimmed().toLower()); });
}

QString DefaultNickBanner(const QString& nick) {
    return QStringLiteral(
               "Heads-up — your nick is still '%1'. Set it via Settings → Profile before pairing for real (the "
               "joiner sees it as your label).")
        .arg(nick.isEmpty() ? QStringLiteral("(unset)") : nick);
}

QString ActiveTitle(int count) { return QStringLiteral("Active invites (%1)").arg(count); }

Pill PillOf(const LiveInvite& invite) {
    if (!invite.ready) {
        return Pill::Publishing;
    }
    return invite.probeNote.isEmpty() ? Pill::Ready : Pill::ReadySlow;
}

QString PillWords(Pill pill) {
    switch (pill) {
        case Pill::Publishing:
            return QStringLiteral("publishing");
        case Pill::ReadySlow:
            return QStringLiteral("ready (slow)");
        case Pill::Ready:
            break;
    }
    return QStringLiteral("ready");
}

QString HandleLine(const LiveInvite& invite, qint64 now) {
    return QStringLiteral("Handle %1 · expires %2")
        .arg(invite.handleId.left(kShortLength), Remaining(now, invite.expiresAt));
}

QString Remaining(qint64 now, qint64 expiresAt) {
    if (expiresAt <= 0) {
        return QStringLiteral("—");
    }
    const qint64 diff = expiresAt - now;
    if (diff <= 0) {
        return QStringLiteral("expired");
    }
    const qint64 mins = diff / kMinute;
    const qint64 hours = mins / kMinute;
    if (hours > 0) {
        return QStringLiteral("in %1h%2m").arg(hours).arg(mins % kMinute);
    }
    if (mins > 0) {
        return QStringLiteral("in %1m").arg(mins);
    }
    return QStringLiteral("in <1m");
}

QString EndedGlyph(InviteOutcome outcome) {
    switch (outcome) {
        case InviteOutcome::Paired:
            return QStringLiteral("✓");
        case InviteOutcome::Failed:
            return QStringLiteral("✗");
        case InviteOutcome::Cancelled:
            break;
    }
    return QStringLiteral("○");
}

QString EndedName(const EndedInvite& ended) {
    return ended.alias.isEmpty() ? QString::fromUtf8(kUntitled) : ended.alias;
}

QString EndedDetail(const EndedInvite& ended) {
    switch (ended.outcome) {
        case InviteOutcome::Paired:
            return QStringLiteral("paired with %1 · %2")
                .arg(ended.nick.isEmpty() ? QStringLiteral("(no nick)") : ended.nick,
                     ended.peerId.left(kShortLength));
        case InviteOutcome::Failed:
            return QStringLiteral("failed: %1").arg(ended.reason.isEmpty() ? QStringLiteral("unknown") : ended.reason);
        case InviteOutcome::Cancelled:
            break;
    }
    return QStringLiteral("cancelled");
}

QString EndedAgo(qint64 now, qint64 at) {
    if (at <= 0) {
        return QStringLiteral("—");
    }
    const qint64 diff = now - at;
    if (diff < kMinute) {
        return QStringLiteral("now");
    }
    if (diff < kHour) {
        return QStringLiteral("%1m").arg(diff / kMinute);
    }
    if (diff < kDay) {
        return QStringLiteral("%1h").arg(diff / kHour);
    }
    return QStringLiteral("%1d").arg(diff / kDay);
}

qint64 JoinSecondsLeft(qint64 startedMs, qint64 nowMs) {
    const qint64 leftMs = (kJoinerDialSeconds * kSecondMs) - (nowMs - startedMs);
    if (leftMs <= 0) {
        return 0;
    }
    return (leftMs + kSecondMs - 1) / kSecondMs;
}

QString JoinWaitLine(qint64 startedMs, qint64 nowMs) {
    const qint64 left = JoinSecondsLeft(startedMs, nowMs);
    if (left == 0) {
        return QString::fromUtf8(kJoinWaitNoAnswer);
    }
    if (left == 1) {
        return QStringLiteral("Waiting for Tor: 1 second left.");
    }
    return QStringLiteral("Waiting for Tor: %1 seconds left.").arg(left);
}

std::optional<QString> JoinFailureLine(const QString& code) {
    if (code == QLatin1StringView("onion_accept_failed") || code == QLatin1StringView("backend_unavailable")) {
        return QString::fromUtf8(kJoinTorSlow);
    }
    if (code == QLatin1StringView("join_words_invalid")) {
        return QString::fromUtf8(kJoinWordsWrong);
    }
    if (code == QLatin1StringView("join_invitation_spent")) {
        return QString::fromUtf8(kJoinInvitationSpent);
    }
    return std::nullopt;
}

bool TorSlow(const QString& error) { return error == QString::fromUtf8(kJoinTorSlow); }

}  
