
#include "src/core/chat_list.h"

#include <algorithm>
#include <array>

namespace haoma::desktop::chatlist {
namespace {

constexpr qsizetype kShortId = 8;

constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 60 * kMinute;
constexpr qint64 kDay = 24 * kHour;
constexpr qint64 kMonth = 30 * kDay;
constexpr qint64 kYear = 365 * kDay;

QString ShortId(const QString& id) { return id.left(kShortId); }

QString Pair(qint64 big, const char* bigUnit, qint64 small, const char* smallUnit) {
    return QString::number(big) + QLatin1StringView(bigUnit) + QString::number(small) + QLatin1StringView(smallUnit);
}

}  

QString Label(const ChatEntry& chat) {
    if (!chat.label.isEmpty()) {
        return chat.label;
    }
    if (chat.kind == ChatKind::Group) {
        if (!chat.groupAlias.isEmpty()) {
            return chat.groupAlias;
        }
        if (!chat.groupName.isEmpty()) {
            return chat.groupName;
        }
        return ShortId(chat.chatId);
    }
    return ShortId(chat.peerId.isEmpty() ? chat.chatId : chat.peerId);
}

bool LabelIsAnId(const ChatEntry& chat) {
    return chat.label.isEmpty() && chat.groupAlias.isEmpty() && chat.groupName.isEmpty();
}

QString RelativeTime(qint64 now, qint64 at) {
    if (at <= 0) {
        return QStringLiteral("—");
    }
    const qint64 gap = now - at;
    if (gap < kMinute) {
        return QStringLiteral("now");
    }
    if (gap < kHour) {
        return QString::number(gap / kMinute) + QStringLiteral("min");
    }
    if (gap < kDay) {
        return QString::number(gap / kHour) + QStringLiteral("h");
    }
    if (gap < kMonth) {
        return Pair(gap / kDay, "d", (gap % kDay) / kHour, "h");
    }
    if (gap < kYear) {
        return Pair(gap / kMonth, "m", (gap % kMonth) / kDay, "d");
    }
    return Pair(gap / kYear, "y", (gap % kYear) / kMonth, "m");
}

Chatty ChattyOf(const QString& chatty) {
    if (chatty == QLatin1StringView("available")) {
        return Chatty::Available;
    }
    if (chatty == QLatin1StringView("away")) {
        return Chatty::Away;
    }
    if (chatty == QLatin1StringView("busy")) {
        return Chatty::Busy;
    }
    return Chatty::None;
}

QList<ChatEntry> Sorted(const QList<ChatEntry>& rows) {
    QList<ChatEntry> sorted = rows;
    std::ranges::stable_sort(sorted, [](const ChatEntry& a, const ChatEntry& b) {
        return a.lastActivityAt > b.lastActivityAt;
    });
    return sorted;
}

QString RetentionWord(qint64 seconds) {
    struct Level {
        qint64 seconds;
        const char* word;
    };
    constexpr qint64 kWeek = 7 * kDay;
    // NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    constexpr std::array kLevels{
        Level{kMinute, "1m"}, Level{10 * kMinute, "10m"}, Level{kHour, "1h"},    Level{6 * kHour, "6h"},
        Level{kDay, "1d"},    Level{3 * kDay, "3d"},      Level{kWeek, "1w"},    Level{2 * kWeek, "2w"},
        Level{4 * kWeek, "4w"},
    };
    // NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    if (seconds == 0) {
        return {};
    }
    const auto found = std::ranges::find(kLevels, seconds, &Level::seconds);
    return QString::fromLatin1(found == kLevels.end() ? "custom" : found->word);
}

QString OwnNick(const ChatEntry& chat, const QString& globalNick) {
    return chat.nickOverride.isEmpty() ? globalNick : chat.nickOverride;
}

QString RenamedFrom(const PeerEntry& peer) {
    if (peer.alias.isEmpty() || peer.nick.isEmpty() || peer.nick == peer.label) {
        return {};
    }
    return peer.nick;
}

}  
