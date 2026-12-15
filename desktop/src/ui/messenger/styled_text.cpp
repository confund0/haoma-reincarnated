
#include "src/ui/messenger/styled_text.h"

#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>

#include "src/core/styling.h"

namespace haoma::desktop::styled_text {
namespace {

QTextCharFormat MarkFormat(styling::Mark mark) {
    QTextCharFormat format;
    switch (mark) {
        case styling::Mark::Bold:
            format.setFontWeight(QFont::Bold);
            break;
        case styling::Mark::Italic:
            format.setFontItalic(true);
            break;
        case styling::Mark::Underline:
            format.setFontUnderline(true);
            break;
        case styling::Mark::Strike:
            format.setFontStrikeOut(true);
            break;
    }
    return format;
}

void Merge(QTextCursor& cursor, qsizetype start, qsizetype end, const QTextCharFormat& format) {
    cursor.setPosition(static_cast<int>(start));
    cursor.setPosition(static_cast<int>(end), QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(format);
}

}  

QString EmojiFamily() { return QStringLiteral("Noto Color Emoji"); }

QTextCharFormat EmojiFormat(const QFont& base, double scale) {
    QTextCharFormat format;
    format.setFontFamilies(QStringList{EmojiFamily()});
    if (base.pointSizeF() > 0) {
        format.setFontPointSize(base.pointSizeF() * scale);
    } else {
        format.setProperty(QTextFormat::FontPixelSize, std::max(1, qRound(base.pixelSize() * scale)));
    }
    return format;
}

void Build(QTextDocument& document, const QString& raw, const QFont& font, const QColor& link) {
    QString text = raw;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    const styling::Styled styled = styling::Parse(text);
    QTextCursor cursor(&document);
    cursor.insertText(styled.text, QTextCharFormat());
    for (const styling::Span& span : styled.spans) {
        Merge(cursor, span.start, span.end, MarkFormat(span.mark));
    }
    for (const styling::Link& found : styling::FindLinks(styled.text)) {
        QTextCharFormat format;
        format.setAnchor(true);
        format.setAnchorHref(found.url);
        format.setForeground(link);
        format.setFontUnderline(true);
        Merge(cursor, found.start, found.end, format);
    }
    const double jumbo = styling::JumboScale(styled.text);
    const QTextCharFormat emoji = EmojiFormat(font, jumbo > 0 ? jumbo : kEmojiScale);
    for (const styling::Run& run : styling::EmojiRuns(styled.text)) {
        Merge(cursor, run.start, run.end, emoji);
    }
}

}  
