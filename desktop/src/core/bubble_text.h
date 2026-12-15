
#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <cstdint>

#include "src/core/store.h"

namespace haoma::desktop::bubble {

enum class Look : std::uint8_t {
    Text,
    File,
    Deleted,
    DecryptFailed,
    PeerTooOld,
    System,
    None,
};

[[nodiscard]] Look LookOf(const TimelineRow& row);

enum class Tone : std::uint8_t {
    Plain,
    Dim,
    Accent,  
    Good,
    Purple,  
    Bad,
};

[[nodiscard]] TimelineRow RowOfPending(const PendingText& text);
[[nodiscard]] QString FailedLine(const PendingText& text);
[[nodiscard]] TimelineRow RowOfPendingFile(const PendingFile& file);
[[nodiscard]] QString FailedLine(const PendingFile& file);

[[nodiscard]] QString BodyText(const TimelineRow& row);

[[nodiscard]] QString NoticeText(Look look, const TimelineRow& row);

[[nodiscard]] QString TimeOfDay(qint64 unixSeconds);

[[nodiscard]] QString HumanBytes(qint64 bytes);

struct FileStrip {
    QString name;
    QString details;
    Tone tone = Tone::Dim;
};
[[nodiscard]] FileStrip FileStripOf(const TimelineRow& row);

struct GlyphPiece {
    QString text;
    Tone tone = Tone::Dim;
};
[[nodiscard]] QList<GlyphPiece> DeliveryGlyph(const TimelineRow& row);

enum class Side : std::uint8_t {
    Centre,
    Mine,
    Theirs,
};
struct SystemLine {
    QString text;
    Tone tone = Tone::Dim;
    Side side = Side::Centre;
};
[[nodiscard]] SystemLine SystemLineOf(const TimelineRow& row);

struct Pill {
    QString emoji;
    int count = 0;
    bool mine = false;
};
[[nodiscard]] QList<Pill> PillsOf(const Reactions& reactions, const QString& msgId);
[[nodiscard]] QString PillText(const Pill& pill);

}  
