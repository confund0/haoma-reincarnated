
#include "src/core/styling.h"

#include <QChar>
#include <QRegularExpression>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

namespace haoma::desktop::styling {
namespace {

struct Range {
    char32_t first;
    char32_t last;
};

bool InAny(char32_t cp, std::span<const Range> ranges) {
    return std::ranges::any_of(ranges, [cp](const Range& range) { return cp >= range.first && cp <= range.last; });
}

// NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
constexpr std::array<Range, 2> kControlSpaces = {{{0x09, 0x0D}, {0x1C, 0x1F}}};
constexpr std::array<Range, 3> kNoBreakSpaces = {{{0x00A0, 0x00A0}, {0x2007, 0x2007}, {0x202F, 0x202F}}};
constexpr std::array<Range, 4> kEmojiBases = {{{0x2600, 0x27BF}, {0x2300, 0x23FF}, {0x2B00, 0x2BFF}, {0x1F000, 0x1FAFF}}};
constexpr std::array<Range, 3> kEmojiJoiners = {{{0x200D, 0x200D}, {0xFE0E, 0xFE0F}, {0x20E3, 0x20E3}}};
constexpr std::array<Range, 2> kEmojiModifiers = {{{0x1F3FB, 0x1F3FF}, {0x1F1E6, 0x1F1FF}}};
constexpr std::array<double, 5> kJumbo = {2.3, 2.1, 2.0, 1.6, 1.5};
// NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)

bool IsSpace(QChar c) {
    if (InAny(c.unicode(), kControlSpaces)) {
        return true;
    }
    const QChar::Category category = c.category();
    return category == QChar::Separator_Space || category == QChar::Separator_Line ||
           category == QChar::Separator_Paragraph;
}

bool IsJavaSpace(QChar c) { return IsSpace(c) && !InAny(c.unicode(), kNoBreakSpaces); }

bool IsMarkerChar(QChar c) { return c == u'*' || c == u'_' || c == u'~'; }

bool IsBoundaryPunct(QChar c) {
    static constexpr std::array<char16_t, 19> kPunct = {u'.', u',', u'!', u'?', u';', u':', u'(', u')', u'[', u']',
                                                        u'{', u'}', u'<', u'>', u'"', u'\'', u'*', u'_', u'~'};
    for (const char16_t p : kPunct) {
        if (c == QChar(p)) {
            return true;
        }
    }
    return false;
}

bool IsBoundary(std::optional<QChar> c) { return !c || IsSpace(*c) || IsBoundaryPunct(*c); }

std::optional<QChar> At(const QString& s, qsizetype i) {
    if (i < 0 || i >= s.size()) {
        return std::nullopt;
    }
    return s.at(i);
}

std::optional<Mark> MarkAt(const QString& s, qsizetype i) {
    const QChar c = s.at(i);
    if (c == u'*') {
        return Mark::Bold;
    }
    if (c == u'~') {
        return Mark::Strike;
    }
    if (c == u'_') {
        return (i + 1 < s.size() && s.at(i + 1) == u'_') ? Mark::Underline : Mark::Italic;
    }
    return std::nullopt;
}

qsizetype MarkLength(Mark mark) { return mark == Mark::Underline ? 2 : 1; }

struct OpenMark {
    Mark mark;
    qsizetype outStart;
};

bool ClusterIsEmoji(QStringView cluster) {
    bool hasBase = false;
    for (const char32_t cp : cluster.toUcs4()) {
        if (InAny(cp, kEmojiJoiners)) {
            continue;
        }
        if (InAny(cp, kEmojiModifiers) || InAny(cp, kEmojiBases)) {
            hasBase = true;
            continue;
        }
        return false;
    }
    return hasBase;
}

bool AllSpace(QStringView s) { return std::ranges::all_of(s, [](QChar c) { return IsSpace(c); }); }
bool AllJavaSpace(QStringView s) { return std::ranges::all_of(s, [](QChar c) { return IsJavaSpace(c); }); }

template <typename Take>
void EachCluster(const QString& text, Take take) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    qsizetype start = 0;
    for (qsizetype end = finder.toNextBoundary(); end != -1; end = finder.toNextBoundary()) {
        if (end > start) {
            take(start, end);
        }
        start = end;
    }
}

struct Token {
    qsizetype start = 0;
    qsizetype end = 0;
    Mark mark = Mark::Bold;
};

QList<Token> TokensBefore(const QString& text, qsizetype at) {
    QList<Token> out;
    qsizetype i = at - 1;
    while (i >= 0 && IsMarkerChar(text.at(i))) {
        if (text.at(i) == u'_' && i >= 1 && text.at(i - 1) == u'_') {
            out.append({i - 1, i + 1, Mark::Underline});
            i -= 2;
            continue;
        }
        out.append({i, i + 1, MarkAt(text, i).value_or(Mark::Bold)});
        --i;
    }
    return out;
}

QList<Token> TokensAfter(const QString& text, qsizetype at) {
    QList<Token> out;
    qsizetype i = at;
    while (i < text.size() && IsMarkerChar(text.at(i))) {
        const Mark mark = MarkAt(text, i).value_or(Mark::Bold);
        out.append({i, i + MarkLength(mark), mark});
        i += MarkLength(mark);
    }
    return out;
}

std::optional<qsizetype> IndexOfMark(const QList<Token>& tokens, Mark mark) {
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        if (tokens.at(i).mark == mark) {
            return i;
        }
    }
    return std::nullopt;
}

struct Hugged {
    qsizetype start = 0;
    qsizetype end = 0;
};

std::optional<Hugged> Hug(const QString& text, qsizetype start, qsizetype end) {
    start = qBound(qsizetype{0}, start, text.size());
    end = qBound(qsizetype{0}, end, text.size());
    if (end < start) {
        std::swap(start, end);
    }
    while (start < end && IsSpace(text.at(start))) {
        ++start;
    }
    while (end > start && IsSpace(text.at(end - 1))) {
        --end;
    }
    qsizetype in = start;
    qsizetype out = end;
    while (in < out && IsMarkerChar(text.at(in))) {
        ++in;
    }
    while (out > in && IsMarkerChar(text.at(out - 1))) {
        --out;
    }
    if (in < out && in > start && out < end) {
        start = in;
        end = out;
    }
    if (start == end || AllSpace(QStringView(text).sliced(start, end - start))) {
        return std::nullopt;
    }
    return Hugged{start, end};
}

struct Place {
    qsizetype open = 0;
    qsizetype close = 0;
};

std::optional<Place> PlaceFor(const QString& text, const Hugged& sel, Mark mark) {
    const QList<Token> before = TokensBefore(text, sel.start);
    const QList<Token> after = TokensAfter(text, sel.end);
    const bool underscore = mark == Mark::Italic || mark == Mark::Underline;
    const qsizetype depths = std::min(before.size(), after.size());
    for (qsizetype d = 0; d <= depths; ++d) {
        const qsizetype open = d == 0 ? sel.start : before.at(d - 1).start;
        const qsizetype close = d == 0 ? sel.end : after.at(d - 1).end;
        if (!IsBoundary(At(text, open - 1)) || !IsBoundary(At(text, close))) {
            continue;
        }
        if (underscore && (At(text, open - 1) == QChar(u'_') || At(text, open) == QChar(u'_') ||
                           At(text, close - 1) == QChar(u'_') || At(text, close) == QChar(u'_'))) {
            continue;
        }
        return Place{open, close};
    }
    return std::nullopt;
}

Edit WithMarkers(QString text, qsizetype start, qsizetype end) {
    while (start > 0 && IsMarkerChar(text.at(start - 1))) {
        --start;
    }
    while (end < text.size() && IsMarkerChar(text.at(end))) {
        ++end;
    }
    return Edit{std::move(text), start, end};
}

}  

Styled Parse(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    QList<Span> spans;
    QList<OpenMark> stack;

    qsizetype i = 0;
    while (i < raw.size()) {
        const std::optional<Mark> mark = MarkAt(raw, i);
        if (!mark) {
            out.append(raw.at(i));
            ++i;
            continue;
        }
        const qsizetype len = MarkLength(*mark);
        const std::optional<QChar> prev = At(raw, i - 1);
        const std::optional<QChar> next = At(raw, i + len);
        const bool canOpen = IsBoundary(prev) && next && !IsSpace(*next);
        const bool canClose = prev && !IsSpace(*prev) && IsBoundary(next);
        const bool topMatches = !stack.isEmpty() && stack.last().mark == *mark;

        if (canClose && topMatches) {
            const OpenMark open = stack.takeLast();
            if (out.size() > open.outStart) {
                spans.append({open.outStart, out.size(), *mark});
            }
        } else if (canOpen) {
            stack.append({*mark, out.size()});
        } else {
            out.append(MarkerOf(*mark));
        }
        i += len;
    }

    while (!stack.isEmpty()) {
        const OpenMark open = stack.takeLast();
        const QString literal = MarkerOf(open.mark);
        out.insert(open.outStart, literal);
        const qsizetype n = literal.size();
        for (Span& span : spans) {
            if (span.start >= open.outStart) {
                span.start += n;
            }
            if (span.end > open.outStart) {
                span.end += n;
            }
        }
        for (OpenMark& other : stack) {
            if (other.outStart >= open.outStart) {
                other.outStart += n;
            }
        }
    }
    return Styled{out, spans};
}

QString MarkerOf(Mark mark) {
    switch (mark) {
        case Mark::Bold:
            return QStringLiteral("*");
        case Mark::Italic:
            return QStringLiteral("_");
        case Mark::Underline:
            return QStringLiteral("__");
        case Mark::Strike:
            return QStringLiteral("~");
    }
    return {};
}

QList<Link> FindLinks(const QString& text) {
    static const QRegularExpression kUrl(QStringLiteral(R"(https?://[^ \t\n\x0B\f\r<>"'`)\]]+)"));
    QList<Link> out;
    QRegularExpressionMatchIterator it = kUrl.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        QString url = match.captured(0);
        while (!url.isEmpty() && QStringLiteral(".,;:!?)").contains(url.back())) {
            url.chop(1);
        }
        if (!url.isEmpty()) {
            out.append({match.capturedStart(0), match.capturedStart(0) + url.size(), url});
        }
    }
    return out;
}

bool IsLink(const QString& url) {
    const QList<Link> links = FindLinks(url);
    return links.size() == 1 && links.first().start == 0 && links.first().end == url.size();
}

double JumboScale(const QString& text) {
    qsizetype first = 0;
    qsizetype last = text.size();
    while (first < last && IsSpace(text.at(first))) {
        ++first;
    }
    while (last > first && IsSpace(text.at(last - 1))) {
        --last;
    }
    const QString trimmed = text.sliced(first, last - first);
    if (trimmed.isEmpty()) {
        return 0;
    }
    qsizetype count = 0;
    bool other = false;
    EachCluster(trimmed, [&](qsizetype start, qsizetype end) {
        const QStringView cluster = QStringView(trimmed).sliced(start, end - start);
        if (other || AllJavaSpace(cluster)) {
            return;
        }
        if (!ClusterIsEmoji(cluster)) {
            other = true;
            return;
        }
        ++count;
    });
    if (other || count < 1 || count > static_cast<qsizetype>(kJumbo.size())) {
        return 0;
    }
    return kJumbo.at(static_cast<std::size_t>(count - 1));
}

QList<Run> EmojiRuns(const QString& text) {
    QList<Run> out;
    EachCluster(text, [&](qsizetype start, qsizetype end) {
        if (!ClusterIsEmoji(QStringView(text).sliced(start, end - start))) {
            return;
        }
        if (!out.isEmpty() && out.last().end == start) {
            out.last().end = end;
        } else {
            out.append({start, end});
        }
    });
    return out;
}

namespace {

struct SpanLists {
    QList<Span> more;
    QList<Span> fewer;
};

std::optional<Span> OneMore(SpanLists lists) {
    QList<Span>& more = lists.more;
    for (const Span& span : lists.fewer) {
        const qsizetype at = more.indexOf(span);
        if (at < 0) {
            return std::nullopt;
        }
        more.removeAt(at);
    }
    if (more.size() != 1) {
        return std::nullopt;
    }
    return more.first();
}

bool OneSpanApart(const Styled& was, const QString& text, bool added) {
    const Styled now = Parse(text);
    if (now.text != was.text) {
        return false;
    }
    return (added ? OneMore({.more = now.spans, .fewer = was.spans}) : OneMore({.more = was.spans, .fewer = now.spans}))
        .has_value();
}

std::optional<Edit> Removed(const QString& text, const Hugged& sel, Mark mark) {
    const QList<Token> before = TokensBefore(text, sel.start);
    const QList<Token> after = TokensAfter(text, sel.end);
    const std::optional<qsizetype> b = IndexOfMark(before, mark);
    const std::optional<qsizetype> a = IndexOfMark(after, mark);
    if (!b || !a) {
        return std::nullopt;
    }
    const Token open = before.at(b.value_or(0));
    const Token close = after.at(a.value_or(0));
    QString out = text;
    out.remove(close.start, close.end - close.start);
    out.remove(open.start, open.end - open.start);
    const qsizetype n = open.end - open.start;
    if (!OneSpanApart(Parse(text), out, false)) {
        return std::nullopt;
    }
    return WithMarkers(std::move(out), sel.start - n, sel.end - n);
}

std::optional<Edit> Added(const QString& text, const Hugged& sel, Mark mark) {
    const std::optional<Place> place = PlaceFor(text, sel, mark);
    if (!place) {
        return std::nullopt;
    }
    const QString marker = MarkerOf(mark);
    QString out = text;
    out.insert(place->close, marker);
    out.insert(place->open, marker);
    const qsizetype n = marker.size();
    if (!OneSpanApart(Parse(text), out, true)) {
        return std::nullopt;
    }
    return WithMarkers(std::move(out), sel.start + n, sel.end + n);
}

}  

Toggle ToggleOf(const QString& text, qsizetype start, qsizetype end, Mark mark) {
    const std::optional<Hugged> sel = Hug(text, start, end);
    if (!sel) {
        return Toggle::None;
    }
    if (Removed(text, *sel, mark)) {
        return Toggle::Remove;
    }
    return Added(text, *sel, mark) ? Toggle::Add : Toggle::Refused;
}

Edit ApplyToggle(const QString& text, qsizetype start, qsizetype end, Mark mark) {
    const std::optional<Hugged> sel = Hug(text, start, end);
    if (!sel) {
        return Edit{text, start, end};
    }
    if (std::optional<Edit> removed = Removed(text, *sel, mark)) {
        return std::move(removed).value_or(Edit{});
    }
    return Added(text, *sel, mark).value_or(Edit{text, start, end});
}

}  
