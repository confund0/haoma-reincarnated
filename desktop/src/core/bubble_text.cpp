
#include "src/core/bubble_text.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <tuple>

#include "src/core/ladder.h"
#include "src/core/timeline.h"

namespace haoma::desktop::bubble {
namespace {

constexpr QLatin1StringView kKindTimerChange("timer_change");
constexpr QLatin1StringView kKindCallSummary("call_summary");
constexpr QLatin1StringView kKindOnionRotation("onion_rotation");
constexpr QLatin1StringView kVersionMismatch("version_mismatch");

qint64 Int(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toInteger(); }
QString Text(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toString(); }

bool IsOutbound(const TimelineRow& row) { return row.direction == kDirectionOut; }

Tone ToneOf(HeadColour colour) {
    switch (colour) {
        case HeadColour::Green:
            return Tone::Good;
        case HeadColour::Purple:
            return Tone::Purple;
        case HeadColour::Red:
            return Tone::Bad;
        case HeadColour::Grey:
        case HeadColour::None:
            break;
    }
    return Tone::Dim;
}

QString FileStateLabel(const QJsonObject& body) {
    const QString state = Text(body, QLatin1StringView("state"));
    if (state == QLatin1StringView("ready")) {
        return QStringLiteral("ready");
    }
    if (state == QLatin1StringView("downloading")) {
        const qint64 total = Int(body, QLatin1StringView("size"));
        const qint64 received = Int(body, QLatin1StringView("bytes_received"));
        if (total > 0 && received >= 1 && received <= total) {
            constexpr qint64 kPercent = 100;
            return QStringLiteral("downloading %1%").arg(received * kPercent / total);
        }
        return QStringLiteral("downloading");
    }
    if (state == QLatin1StringView("awaiting_key")) {
        return QStringLiteral("awaiting key");
    }
    if (state == QLatin1StringView("failed_transient")) {
        return QStringLiteral("failed (transient)");
    }
    if (state == QLatin1StringView("failed_permanent")) {
        return QStringLiteral("failed");
    }
    return state;
}

Tone FileStateTone(const QString& state) {
    if (state == QLatin1StringView("downloading") || state == QLatin1StringView("awaiting_key") ||
        state == QLatin1StringView("pending")) {
        return Tone::Accent;
    }
    if (state == QLatin1StringView("failed_transient") || state == QLatin1StringView("failed_permanent") ||
        state == QLatin1StringView("expired")) {
        return Tone::Bad;
    }
    return Tone::Dim;
}

QString CallDuration(qint64 seconds) {
    if (seconds <= 0) {
        return QStringLiteral("0s");
    }
    constexpr qint64 kMinute = 60;
    constexpr qint64 kHour = 60 * kMinute;
    const qint64 hours = seconds / kHour;
    const qint64 minutes = (seconds % kHour) / kMinute;
    const qint64 rest = seconds % kMinute;
    if (hours > 0) {
        return QStringLiteral("%1h%2m%3s").arg(hours).arg(minutes).arg(rest);
    }
    if (minutes > 0) {
        return QStringLiteral("%1m%2s").arg(minutes).arg(rest);
    }
    return QStringLiteral("%1s").arg(rest);
}

bool CallNoAnswer(const QJsonObject& body) {
    return Text(body, QLatin1StringView("outcome")) == QLatin1StringView("failed") &&
           Text(body, QLatin1StringView("fail_reason")) == QLatin1StringView("no_answer");
}

SystemLine CallSummary(const QJsonObject& body) {
    const QString outcome = Text(body, QLatin1StringView("outcome"));
    bool video = false;
    for (const QJsonValue& modality : body.value(QLatin1StringView("modalities")).toArray()) {
        video = video || modality.toString() == QLatin1StringView("video");
    }
    const QString arrow = Text(body, QLatin1StringView("direction")) == QLatin1StringView("in") ? QStringLiteral("↓")
                                                                                                : QStringLiteral("↑");
    QString tail;
    if (outcome == QLatin1StringView("completed")) {
        tail = CallDuration(Int(body, QLatin1StringView("duration_seconds")));
    } else if (outcome == QLatin1StringView("missed") || outcome == QLatin1StringView("cancelled") ||
               outcome == QLatin1StringView("disrupted")) {
        tail = outcome;
    } else if (outcome == QLatin1StringView("rejected")) {
        tail = QStringLiteral("declined");
    } else if (outcome == QLatin1StringView("failed")) {
        tail = CallNoAnswer(body) ? QStringLiteral("no answer") : QStringLiteral("failed");
    } else if (outcome == QLatin1StringView("answered_elsewhere")) {
        tail = QStringLiteral("answered on another device");
    }
    SystemLine line;
    line.text = arrow + QLatin1Char(' ') + (video ? QStringLiteral("video") : QStringLiteral("audio"));
    if (!tail.isEmpty()) {
        line.text += QStringLiteral(" · ") + tail;
    }
    if (outcome == QLatin1StringView("completed") || outcome == QLatin1StringView("answered_elsewhere")) {
        line.tone = Tone::Good;
    } else if (CallNoAnswer(body)) {
        line.tone = Tone::Dim;
    } else {
        line.tone = Tone::Bad;
    }
    return line;
}

SystemLine OnionRotation(const TimelineRow& row) {
    const bool mine = IsOutbound(row);
    const QString stage = Text(row.body, QLatin1StringView("stage"));
    const QString arrow = mine ? QStringLiteral("↑ ") : QStringLiteral("↓ ");
    SystemLine line;
    line.tone = Tone::Purple;
    if (stage == QLatin1StringView("started")) {
        line.text = arrow + (mine ? QStringLiteral("rotating our Tor address")
                                  : QStringLiteral("they're rotating their Tor address"));
    } else if (stage == QLatin1StringView("succeeded")) {
        line.text =
            arrow + (mine ? QStringLiteral("rotated our Tor address") : QStringLiteral("they rotated their Tor address"));
    } else if (stage == QLatin1StringView("failed")) {
        QString reason = Text(row.body, QLatin1StringView("reason"));
        if (reason.isEmpty()) {
            reason = QStringLiteral("unknown");
        }
        line.text = arrow + QStringLiteral("rotation failed: ") + reason;
        line.tone = Tone::Accent;
    } else {
        line.text = arrow + QStringLiteral("rotation ") + stage;
    }
    return line;
}

}  

Look LookOf(const TimelineRow& row) {
    if (row.kind == kKindReaction) {
        return Look::None;
    }
    const bool message = row.kind == kKindText || row.kind == kKindFile;
    if (message && row.deletedAt > 0) {
        return Look::Deleted;
    }
    if (row.decryptFailed) {
        return row.failReason == kVersionMismatch ? Look::PeerTooOld : Look::DecryptFailed;
    }
    if (row.kind == kKindText) {
        return Look::Text;
    }
    if (row.kind == kKindFile) {
        return Look::File;
    }
    return Look::System;
}

TimelineRow RowOfPending(const PendingText& text) {
    TimelineRow row;
    row.chatId = text.chatId;
    row.direction = kDirectionOut;
    row.kind = kKindText;
    row.displayTs = text.at;
    row.msgId = text.msgId;
    row.deliveryState = text.failReason.isEmpty() ? ladder::kPending : ladder::kFailed;
    row.body.insert(QLatin1StringView("text"), text.text);
    return row;
}

QString FailedLine(const PendingText& text) {
    return text.failReason.isEmpty() ? QString() : QStringLiteral("Failed: ") + text.failReason;
}

TimelineRow RowOfPendingFile(const PendingFile& file) {
    const bool failed = !file.failReason.isEmpty();
    TimelineRow row;
    row.chatId = file.chatId;
    row.direction = kDirectionOut;
    row.kind = kKindFile;
    row.displayTs = file.at;
    row.deliveryState = failed ? ladder::kFailed : ladder::kPending;
    row.body.insert(QLatin1StringView("name"),
                    HumanBytes(file.size) + (failed ? QStringLiteral(" · failed") : QStringLiteral(" · sending")));
    return row;
}

QString FailedLine(const PendingFile& file) {
    return file.failReason.isEmpty() ? QString() : QStringLiteral("Failed: ") + file.failReason;
}

QString BodyText(const TimelineRow& row) {
    QString text = Text(row.body, QLatin1StringView("text"));
    return text.isEmpty() ? QStringLiteral("(empty)") : text;
}

QString NoticeText(Look look, const TimelineRow& row) {
    switch (look) {
        case Look::Deleted:
            return row.kind == kKindFile ? QStringLiteral("[file deleted]") : QStringLiteral("[message deleted]");
        case Look::DecryptFailed:
            return QStringLiteral("[decrypt failed]");
        case Look::PeerTooOld:
            return QStringLiteral("peer too old, please upgrade");
        case Look::Text:
        case Look::File:
        case Look::System:
        case Look::None:
            break;
    }
    return {};
}

QString TimeOfDay(qint64 unixSeconds) {
    if (unixSeconds <= 0) {
        return {};
    }
    return QDateTime::fromSecsSinceEpoch(unixSeconds).toString(QStringLiteral("HH:mm"));
}

QString HumanBytes(qint64 bytes) {
    constexpr qint64 kStep = 1024;
    if (bytes < kStep) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    constexpr auto kUnits = std::to_array<const char*>({"KB", "MB", "GB"});
    double value = static_cast<double>(bytes) / kStep;
    std::size_t unit = 0;
    while (value >= kStep && unit + 1 < kUnits.size()) {
        value /= kStep;
        ++unit;
    }
    constexpr double kWhole = 10.0;
    const QString number =
        value >= kWhole ? QString::number(static_cast<qint64>(value)) : QString::number(value, 'f', 1);
    return number + QLatin1Char(' ') + QLatin1StringView(kUnits.at(unit));
}

FileStrip FileStripOf(const TimelineRow& row) {
    FileStrip strip;
    strip.name = Text(row.body, QLatin1StringView("name"));
    if (strip.name.isEmpty()) {
        strip.name = QStringLiteral("(unnamed)");
    }
    QStringList parts;
    const qint64 size = Int(row.body, QLatin1StringView("size"));
    if (size > 0) {
        parts.append(HumanBytes(size));
    }
    const QString mime = Text(row.body, QLatin1StringView("mime"));
    if (!mime.isEmpty()) {
        parts.append(mime);
    }
    const QString state = FileStateLabel(row.body);
    if (!state.isEmpty()) {
        parts.append(state);
    }
    strip.details = parts.join(QStringLiteral(" · "));
    strip.tone = FileStateTone(Text(row.body, QLatin1StringView("state")));
    return strip;
}

QList<GlyphPiece> DeliveryGlyph(const TimelineRow& row) {
    const HeadColour head = DeliveryHeadColour(row);
    if (head == HeadColour::None) {
        return {};
    }
    const QString& state = row.deliveryState;
    const Tone mine = ToneOf(head);
    if (state == ladder::kFailed) {
        return {{QStringLiteral("✗"), mine}};
    }
    if (state == ladder::kRead) {
        return {{QStringLiteral("✓"), mine}, {QStringLiteral("✓"), Tone::Good}};
    }
    const bool notOut = state.isEmpty() || state == ladder::kPending || state == ladder::kEnqueued;
    if (row.kind == kKindFile && notOut) {
        return {{QStringLiteral("…"), mine}};
    }
    return {{QStringLiteral("✓"), mine}};
}

SystemLine SystemLineOf(const TimelineRow& row) {
    if (row.body.isEmpty()) {
        return {.text = QStringLiteral("* ") + row.kind};
    }
    const QString time = TimeOfDay(row.displayTs);
    const QString prefix = time.isEmpty() ? QStringLiteral("* ") : QStringLiteral("* ") + time + QLatin1Char(' ');
    if (row.kind == kKindTimerChange) {
        const qint64 to = Int(row.body, QLatin1StringView("to"));
        const QString label = to <= 0 ? QStringLiteral("off") : QStringLiteral("%1s").arg(to);
        return {.text = prefix + QStringLiteral("retention → ") + label};
    }
    const Side side = IsOutbound(row) ? Side::Mine : Side::Theirs;
    if (row.kind == kKindCallSummary) {
        SystemLine line = CallSummary(row.body);
        line.text = prefix + line.text;
        line.side = side;
        return line;
    }
    if (row.kind == kKindOnionRotation) {
        SystemLine line = OnionRotation(row);
        line.text = prefix + line.text;
        line.side = side;
        return line;
    }
    return {.text = prefix + row.kind};
}

QList<Pill> PillsOf(const Reactions& reactions, const QString& msgId) {
    const auto byPeer = reactions.constFind(msgId);
    if (byPeer == reactions.cend()) {
        return {};
    }
    struct Group {
        Pill pill;
        std::int64_t first = 0;
    };
    QList<Group> groups;
    for (auto it = byPeer->cbegin(); it != byPeer->cend(); ++it) {
        const Reaction& reaction = it.value();
        auto group = std::ranges::find_if(groups, [&reaction](const Group& g) { return g.pill.emoji == reaction.emoji; });
        if (group == groups.end()) {
            groups.append({.pill = {.emoji = reaction.emoji}, .first = reaction.at});
            group = std::prev(groups.end());
        }
        ++group->pill.count;
        group->pill.mine = group->pill.mine || it.key().isEmpty();
        group->first = std::min(group->first, reaction.at);
    }
    std::ranges::sort(groups, {}, [](const Group& g) { return std::tie(g.first, g.pill.emoji); });
    QList<Pill> pills;
    for (const Group& group : groups) {
        pills.append(group.pill);
    }
    return pills;
}

QString PillText(const Pill& pill) {
    return pill.count > 1 ? pill.emoji + QLatin1Char(' ') + QString::number(pill.count) : pill.emoji;
}

}  
