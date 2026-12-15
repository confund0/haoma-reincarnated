
#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <cstdint>

namespace haoma::desktop::styling {

enum class Mark : std::uint8_t {
    Bold,
    Italic,
    Underline,
    Strike,
};

struct Span {
    qsizetype start = 0;
    qsizetype end = 0;
    Mark mark = Mark::Bold;

    bool operator==(const Span&) const = default;
};

struct Styled {
    QString text;
    QList<Span> spans;

    bool operator==(const Styled&) const = default;
};

[[nodiscard]] Styled Parse(const QString& raw);

[[nodiscard]] QString MarkerOf(Mark mark);

struct Link {
    qsizetype start = 0;
    qsizetype end = 0;
    QString url;

    bool operator==(const Link&) const = default;
};

[[nodiscard]] QList<Link> FindLinks(const QString& text);

[[nodiscard]] bool IsLink(const QString& url);

[[nodiscard]] double JumboScale(const QString& text);

struct Run {
    qsizetype start = 0;
    qsizetype end = 0;

    bool operator==(const Run&) const = default;
};

[[nodiscard]] QList<Run> EmojiRuns(const QString& text);

struct Edit {
    QString text;
    qsizetype selectionStart = 0;
    qsizetype selectionEnd = 0;

    bool operator==(const Edit&) const = default;
};

enum class Toggle : std::uint8_t {
    None,
    Add,
    Remove,
    Refused,
};

[[nodiscard]] Toggle ToggleOf(const QString& text, qsizetype start, qsizetype end, Mark mark);

[[nodiscard]] Edit ApplyToggle(const QString& text, qsizetype start, qsizetype end, Mark mark);

}  
