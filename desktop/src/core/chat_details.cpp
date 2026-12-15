
#include "src/core/chat_details.h"

#include <QLatin1StringView>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>

namespace haoma::desktop::chatdetails {
namespace {

constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 60 * kMinute;
constexpr qint64 kDay = 24 * kHour;
constexpr char16_t kFirstPrintable = 0x20;
constexpr char16_t kDelete = 0x7f;

}  

Settings Of(const ChatEntry& chat) {
    return {chat.retentionTtl, chat.disableReadReceipts, chat.notificationsMuted, chat.nickOverride};
}

QJsonObject SaveArgs(const QString& chatId, const Settings& draft) {
    return {{QLatin1StringView("chat_id"), chatId},
            {QLatin1StringView("retention_ttl"), draft.retentionTtl},
            {QLatin1StringView("disable_read_receipts"), draft.disableReadReceipts},
            {QLatin1StringView("notifications_muted"), draft.notificationsMuted},
            {QLatin1StringView("nick_override"), draft.nickOverride.trimmed()}};
}

int LevelIndex(qint64 seconds) {
    const auto found = std::ranges::find(kLevels, seconds, &Level::seconds);
    return found == kLevels.end() ? -1 : static_cast<int>(std::distance(kLevels.begin(), found));
}

QString RetentionLabel(qint64 seconds) {
    const int index = LevelIndex(seconds);
    if (index >= 0) {
        return QLatin1StringView(kLevels.at(static_cast<std::size_t>(index)).label);
    }
    if (seconds < 0) {
        return QString::number(seconds) + QLatin1StringView("s");
    }
    struct Unit {
        qint64 seconds;
        const char* word;
    };
    constexpr std::array kUnits{Unit{kDay, "d"}, Unit{kHour, "h"}, Unit{kMinute, "m"}, Unit{1, "s"}};
    QStringList parts;
    qint64 left = seconds;
    for (const Unit& unit : kUnits) {
        const qint64 count = left / unit.seconds;
        left %= unit.seconds;
        if (count > 0) {
            parts.append(QString::number(count) + QLatin1StringView(unit.word));
        }
    }
    return parts.join(QLatin1Char(' '));
}

QString WithoutControls(const QString& nick) {
    QString out;
    out.reserve(nick.size());
    for (const QChar c : nick) {
        if (c.unicode() >= kFirstPrintable && c.unicode() != kDelete) {
            out.append(c);
        }
    }
    return out;
}

bool NickFits(const QString& nick) { return nick.toUtf8().size() <= kNickMaxBytes; }

bool Changed(const Settings& draft, const Settings& saved) { return !ChangedFields(draft, saved).isEmpty(); }

QStringList ChangedFields(const Settings& draft, const Settings& saved) {
    QStringList fields;
    if (draft.nickOverride.trimmed() != saved.nickOverride) {
        fields.append(QLatin1StringView(kNickWord));
    }
    if (draft.retentionTtl != saved.retentionTtl) {
        fields.append(QLatin1StringView(kRetentionWord));
    }
    if (draft.disableReadReceipts != saved.disableReadReceipts) {
        fields.append(QLatin1StringView(kReceiptsWord));
    }
    if (draft.notificationsMuted != saved.notificationsMuted) {
        fields.append(QLatin1StringView(kMuteWord));
    }
    return fields;
}

Settings Follow(const Settings& draft, const Settings& was, const Settings& now) {
    Settings out = draft;
    if (draft.nickOverride == was.nickOverride) {
        out.nickOverride = now.nickOverride;
    }
    if (draft.retentionTtl == was.retentionTtl) {
        out.retentionTtl = now.retentionTtl;
    }
    if (draft.disableReadReceipts == was.disableReadReceipts) {
        out.disableReadReceipts = now.disableReadReceipts;
    }
    if (draft.notificationsMuted == was.notificationsMuted) {
        out.notificationsMuted = now.notificationsMuted;
    }
    return out;
}

}  
