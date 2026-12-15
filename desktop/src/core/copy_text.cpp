
#include "src/core/copy_text.h"

#include <QList>
#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>
#include <array>

#include "src/core/styling.h"

namespace haoma::desktop::copy_text {
namespace {

Q_LOGGING_CATEGORY(lcCopyText, "haoma.clipboard")

using styling::Mark;

struct Cut {
    qsizetype start = 0;
    qsizetype end = 0;
    Mark mark = Mark::Bold;
};

styling::Styled ParseRaw(const QString& raw) {
    QString text = raw;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    return styling::Parse(text);
}

QList<Cut> CutSpans(const styling::Styled& styled, Part part) {
    QList<Cut> cuts;
    for (const styling::Span& span : styled.spans) {
        const qsizetype start = std::max(span.start, part.start) - part.start;
        const qsizetype end = std::min(span.end, part.end) - part.start;
        if (start < end) {
            cuts.append({.start = start, .end = end, .mark = span.mark});
        }
    }
    return cuts;
}

QString Markers(const QString& cut, QList<Cut> spans) {
    for (Cut& span : spans) {
        while (span.start < span.end && cut.at(span.start).isSpace()) {
            ++span.start;
        }
        while (span.end > span.start && cut.at(span.end - 1).isSpace()) {
            --span.end;
        }
    }
    spans.removeIf([](const Cut& span) { return span.start >= span.end; });
    std::ranges::stable_sort(spans, [](const Cut& a, const Cut& b) {
        return a.start != b.start ? a.start < b.start : a.end > b.end;
    });
    QString out;
    for (qsizetype at = 0; at <= cut.size(); ++at) {
        for (qsizetype i = spans.size() - 1; i >= 0; --i) {
            if (spans.at(i).end == at) {
                out += styling::MarkerOf(spans.at(i).mark);
            }
        }
        for (const Cut& span : spans) {
            if (span.start == at) {
                out += styling::MarkerOf(span.mark);
            }
        }
        if (at < cut.size()) {
            out += cut.at(at);
        }
    }
    if (styling::Parse(out).text != cut) {
        qCDebug(lcCopyText) << "decided: the markers put back read as other text; the part goes with none";
        return cut;
    }
    return out;
}

QString Escaped(const QString& text) {
    QString out = text.toHtmlEscaped();
    for (const QChar lineBreak :
         {QChar(u'\n'), QChar(u'\r'), QChar(QChar::LineSeparator), QChar(QChar::ParagraphSeparator)}) {
        out.replace(lineBreak, QStringLiteral("<br>"));
    }
    return out;
}

constexpr std::array<Mark, 4> kTagOrder{Mark::Bold, Mark::Italic, Mark::Underline, Mark::Strike};

QString Tag(Mark mark) {
    switch (mark) {
        case Mark::Bold:
            return QStringLiteral("strong");
        case Mark::Italic:
            return QStringLiteral("em");
        case Mark::Underline:
            return QStringLiteral("u");
        case Mark::Strike:
            return QStringLiteral("s");
    }
    return {};
}

QString Html(const styling::Styled& styled, Part part) {
    const QString cut = styled.text.mid(part.start, part.end - part.start);
    const QList<Cut> spans = CutSpans(styled, part);
    struct LinkCut {
        qsizetype start = 0;
        qsizetype end = 0;
        QString url;
    };
    QList<LinkCut> links;
    for (const styling::Link& link : styling::FindLinks(styled.text)) {
        const qsizetype start = std::max(link.start, part.start) - part.start;
        const qsizetype end = std::min(link.end, part.end) - part.start;
        if (start < end) {
            links.append({.start = start, .end = end, .url = link.url});
        }
    }
    QList<qsizetype> bounds{0, cut.size()};
    for (const Cut& span : spans) {
        bounds.append({span.start, span.end});
    }
    for (const LinkCut& link : links) {
        bounds.append({link.start, link.end});
    }
    std::ranges::sort(bounds);
    bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());

    QString out;
    for (qsizetype i = 0; i + 1 < bounds.size(); ++i) {
        const qsizetype start = bounds.at(i);
        const qsizetype end = bounds.at(i + 1);
        QStringList closes;
        for (const LinkCut& link : links) {
            if (link.start <= start && end <= link.end) {
                out += QStringLiteral("<a href=\"%1\">").arg(link.url.toHtmlEscaped());
                closes.prepend(QStringLiteral("</a>"));
            }
        }
        for (const Mark mark : kTagOrder) {
            const bool on = std::ranges::any_of(spans, [&](const Cut& span) {
                return span.mark == mark && span.start <= start && end <= span.end;
            });
            if (on) {
                out += QStringLiteral("<%1>").arg(Tag(mark));
                closes.prepend(QStringLiteral("</%1>").arg(Tag(mark)));
            }
        }
        out += Escaped(cut.mid(start, end - start));
        out += closes.join(QString());
    }
    return out;
}

clipboard::Copy Of(const styling::Styled& styled, Part part, Form form) {
    const QString cut = styled.text.mid(part.start, part.end - part.start);
    switch (form) {
        case Form::Markers:
            return {.text = Markers(cut, CutSpans(styled, part)), .html = {}, .image = {}};
        case Form::Plain:
            return {.text = cut, .html = {}, .image = {}};
        case Form::Html: {
            const QString html = Html(styled, part);
            return {.text = html, .html = html, .image = {}};
        }
    }
    return {};
}

}  

clipboard::Copy Whole(const QString& raw, Form form) {
    qCDebug(lcCopyText) << "decided: copy of a whole message, form" << static_cast<int>(form);
    if (form == Form::Markers) {
        return {.text = raw, .html = {}, .image = {}};
    }
    const styling::Styled styled = ParseRaw(raw);
    return Of(styled, {.start = 0, .end = styled.text.size()}, form);
}

clipboard::Copy OfPart(const QString& raw, Part part, Form form) {
    const styling::Styled styled = ParseRaw(raw);
    if (part.start < 0 || part.end > styled.text.size() || part.start >= part.end) {
        qCDebug(lcCopyText) << "decided: a part out of the text or empty; nothing to copy";
        return {};
    }
    qCDebug(lcCopyText) << "decided: copy of a part of a message, form" << static_cast<int>(form);
    return Of(styled, part, form);
}

}  
