
#include <QtTest/QtTest>

#include <QFont>
#include <QGlyphRun>
#include <QRawFont>
#include <QSet>
#include <QString>
#include <QTextLayout>

#include <string_view>

#include "src/core/emoji_table.h"

namespace {

namespace emoji = haoma::desktop::emoji;

QString Text(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QStringList GlyphsOf(const QList<const emoji::Emoji*>& rows) {
    QStringList glyphs;
    for (const emoji::Emoji* row : rows) {
        glyphs.append(Text(row->glyph));
    }
    return glyphs;
}

QString OneGlyphFault(const QString& text) {
    QFont font;
    font.setFamilies({QStringLiteral("Noto Color Emoji")});
    font.setStyleStrategy(QFont::NoFontMerging);
    QTextLayout layout(text, font);
    layout.beginLayout();
    layout.createLine();
    layout.endLayout();
    const QList<QGlyphRun> runs = layout.glyphRuns();
    if (runs.size() != 1) {
        return QStringLiteral("%1 runs").arg(runs.size());
    }
    const QList<quint32> glyphs = runs.first().glyphIndexes();
    if (glyphs.size() != 1) {
        return QStringLiteral("%1 glyphs").arg(glyphs.size());
    }
    if (glyphs.first() == 0) {
        return QStringLiteral("no glyph");
    }
    const QString family = runs.first().rawFont().familyName();
    if (family != QStringLiteral("Noto Color Emoji")) {
        return QStringLiteral("font ") + family;
    }
    return {};
}

}  

class EmojiTest final : public QObject {
    Q_OBJECT

   private slots:
    void CategoriesInOrder();
    void RowsAreClean();
    void SearchMatchesPartsOfWordsAndFaces();
    void SearchNeedsEveryTerm();
    void BlankSearchFindsNothing();
    void FontDrawsEveryRowAsOneGlyph();
    void OneGlyphCheckRefuses();
};

void EmojiTest::CategoriesInOrder() {
    const QStringList names{
        QStringLiteral("Smileys & Emotion"), QStringLiteral("People & Body"), QStringLiteral("Animals & Nature"),
        QStringLiteral("Food & Drink"),      QStringLiteral("Travel & Places"), QStringLiteral("Activities"),
        QStringLiteral("Objects"),           QStringLiteral("Symbols"),         QStringLiteral("Flags"),
    };
    const QList<qsizetype> counts{166, 113, 152, 134, 218, 86, 260, 223, 50};
    QCOMPARE(emoji::Categories().size(), names.size());
    qsizetype i = 0;
    for (const emoji::Category& category : emoji::Categories()) {
        QCOMPARE(Text(category.name), names.at(i));
        QCOMPARE(static_cast<qsizetype>(category.rows.size()), counts.at(i));
        QVERIFY(!category.icon.empty());
        ++i;
    }
}

void EmojiTest::RowsAreClean() {
    QSet<QString> seen;
    for (const emoji::Category& category : emoji::Categories()) {
        for (const emoji::Emoji& row : category.rows) {
            const QString glyph = Text(row.glyph);
            const QString words = Text(row.words);
            const QString faces = Text(row.faces);
            QVERIFY2(!glyph.isEmpty() && !seen.contains(glyph), qPrintable(glyph));
            seen.insert(glyph);
            QVERIFY2(!words.isEmpty() && words == words.toLower() && words == words.simplified(), qPrintable(glyph));
            QVERIFY2(faces == faces.simplified(), qPrintable(glyph));
        }
    }
    QCOMPARE(seen.size(), 1402);
}

void EmojiTest::SearchMatchesPartsOfWordsAndFaces() {
    QVERIFY(GlyphsOf(emoji::Search(QStringLiteral("grin"))).contains(QStringLiteral("😀")));
    QVERIFY(GlyphsOf(emoji::Search(QStringLiteral("GRIN"))).contains(QStringLiteral("😀")));
    const QStringList smiley = GlyphsOf(emoji::Search(QStringLiteral(":-)")));
    QVERIFY(smiley.contains(QStringLiteral("😃")) && smiley.contains(QStringLiteral("😇")));
    QVERIFY(GlyphsOf(emoji::Search(QStringLiteral(":d"))).contains(QStringLiteral("😀")));
    const QList<const emoji::Emoji*> smiles = emoji::Search(QStringLiteral("smile"));
    QVERIFY(smiles.size() > 1);
    QCOMPARE(Text(smiles.first()->glyph), QStringLiteral("😀"));
}

void EmojiTest::SearchNeedsEveryTerm() {
    const QStringList both = GlyphsOf(emoji::Search(QStringLiteral("  new   zealand ")));
    QCOMPARE(both, QStringList{QStringLiteral("🇳🇿")});
    QVERIFY(emoji::Search(QStringLiteral("zealand grinning")).isEmpty());
}

void EmojiTest::BlankSearchFindsNothing() {
    QVERIFY(emoji::Search(QString()).isEmpty());
    QVERIFY(emoji::Search(QStringLiteral(" \t ")).isEmpty());
}

void EmojiTest::FontDrawsEveryRowAsOneGlyph() {
    QStringList faults;
    if (const QString fault = OneGlyphFault(Text(emoji::kRecentIcon)); !fault.isEmpty()) {
        faults.append(Text(emoji::kRecentIcon) + QLatin1Char(' ') + fault);
    }
    for (const emoji::Category& category : emoji::Categories()) {
        const QString icon = Text(category.icon);
        if (const QString fault = OneGlyphFault(icon); !fault.isEmpty()) {
            faults.append(icon + QLatin1Char(' ') + fault);
        }
        for (const emoji::Emoji& row : category.rows) {
            const QString glyph = Text(row.glyph);
            if (const QString fault = OneGlyphFault(glyph); !fault.isEmpty()) {
                faults.append(glyph + QLatin1Char(' ') + fault);
            }
        }
    }
    QVERIFY2(faults.isEmpty(), qPrintable(QStringLiteral("%1 rows: ").arg(faults.size()) + faults.mid(0, 10).join(QStringLiteral(", "))));
}

void EmojiTest::OneGlyphCheckRefuses() {
    QVERIFY(!OneGlyphFault(QStringLiteral("😀😀")).isEmpty());
    QVERIFY(!OneGlyphFault(QStringLiteral("a")).isEmpty());
    QVERIFY(!OneGlyphFault(QStringLiteral("👨👩👧")).isEmpty());
    QVERIFY(OneGlyphFault(QStringLiteral("👨‍👩‍👧")).isEmpty());
}

QTEST_MAIN(EmojiTest)
#include "emoji_test.moc"
