
#include <QtTest/QtTest>

#include <QList>
#include <QString>
#include <QStringList>

#include "src/core/styling.h"

namespace {

namespace styling = haoma::desktop::styling;
using styling::Mark;

QString Letter(Mark mark) {
    switch (mark) {
        case Mark::Bold:
            return QStringLiteral("B");
        case Mark::Italic:
            return QStringLiteral("I");
        case Mark::Underline:
            return QStringLiteral("U");
        case Mark::Strike:
            return QStringLiteral("S");
    }
    return {};
}

QString Spans(const QList<styling::Span>& spans) {
    QStringList out;
    for (const styling::Span& span : spans) {
        out.append(QStringLiteral("%1%2-%3").arg(Letter(span.mark)).arg(span.start).arg(span.end));
    }
    return out.join(u' ');
}

QString Links(const QList<styling::Link>& links) {
    QStringList out;
    for (const styling::Link& link : links) {
        out.append(QStringLiteral("%1-%2 %3").arg(link.start).arg(link.end).arg(link.url));
    }
    return out.join(QStringLiteral(", "));
}

QString Runs(const QList<styling::Run>& runs) {
    QStringList out;
    for (const styling::Run& run : runs) {
        out.append(QStringLiteral("%1-%2").arg(run.start).arg(run.end));
    }
    return out.join(u' ');
}

}  

class StylingTest : public QObject {
    Q_OBJECT

   private slots:
    void Parse_data();
    void Parse();
    void FindLinks_data();
    void FindLinks();
    void IsLink_data();
    void IsLink();
    void JumboScale_data();
    void JumboScale();
    void EmojiRuns();
    void Toggle_data();
    void Toggle();
    void ToggleStylesWhatTheParserReads();
};

void StylingTest::Parse_data() {
    QTest::addColumn<QString>("raw");
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("spans");
    QTest::newRow("plainTextUntouched") << "hello world" << "hello world" << "";
    QTest::newRow("bold") << "*bold*" << "bold" << "B0-4";
    QTest::newRow("italic") << "_italic_" << "italic" << "I0-6";
    QTest::newRow("strike") << "~strike~" << "strike" << "S0-6";
    QTest::newRow("underlineDoubled") << "__under__" << "under" << "U0-5";
    QTest::newRow("styledPhraseInSentence") << "a *b c* d" << "a b c d" << "B2-5";
    QTest::newRow("twoRuns") << "*a* _b_" << "a b" << "B0-1 I2-3";
    QTest::newRow("nestedBoldItalic") << "*_x_*" << "x" << "I0-1 B0-1";
    QTest::newRow("boldContainingItalic") << "*bold _both_ end*" << "bold both end" << "I5-9 B0-13";
    QTest::newRow("underlineAroundBold") << "__*x*__" << "x" << "B0-1 U0-1";
    QTest::newRow("unbalancedOpenIsLiteral") << "*hello" << "*hello" << "";
    QTest::newRow("unbalancedCloseIsLiteral") << "hello*" << "hello*" << "";
    QTest::newRow("mathAsterisksNotStyled") << "2*3*4" << "2*3*4" << "";
    QTest::newRow("midWordUnderscoresNotStyled") << "foo_bar_baz" << "foo_bar_baz" << "";
    QTest::newRow("whitespaceInsideNotStyled") << "* x*" << "* x*" << "";
    QTest::newRow("emptyMarkersDropped") << "**" << "" << "";
    QTest::newRow("improperOverlapDegradesGracefully") << "*_x*_" << "*x*" << "I1-3";
    QTest::newRow("markerAtSentenceEndWithPunctuation") << "say *hi*!" << "say hi!" << "B4-6";
    QTest::newRow("spaced math") << "2 * 3 * 4" << "2 * 3 * 4" << "";
    QTest::newRow("closes before a letter: literal") << "*a*b" << "*a*b" << "";
    QTest::newRow("strike and underline") << "~a~ __b__" << "a b" << "S0-1 U2-3";
    QTest::newRow("in brackets") << "say (*hi*)" << "say (hi)" << "B5-7";
    QTest::newRow("over a new line") << "*a\nb*" << "a\nb" << "B0-3";
    QTest::newRow("lone underscore") << "_" << "_" << "";
    QTest::newRow("empty strike dropped") << "~~" << "" << "";
    QTest::newRow("Cyrillic") << QStringLiteral("*привет*") << QStringLiteral("привет") << "B0-6";
    QTest::newRow("emoji: two code units") << QStringLiteral("*😀*") << QStringLiteral("😀") << "B0-2";
    QTest::newRow("no-break space is a space") << QStringLiteral("* x*") << QStringLiteral("* x*") << "";
    QTest::newRow("address with underscores")
        << "https://x.org/a_b_c" << "https://x.org/a_b_c" << "";
    QTest::newRow("unclosed outer, closed inner") << "*a _b_" << "*a b" << "I3-4";
}

void StylingTest::Parse() {
    QFETCH(QString, raw);
    QFETCH(QString, text);
    QFETCH(QString, spans);
    const styling::Styled styled = styling::Parse(raw);
    QCOMPARE(styled.text, text);
    QCOMPARE(Spans(styled.spans), spans);
}

void StylingTest::FindLinks_data() {
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("links");
    QTest::newRow("a full stop after") << "see https://x.com." << "4-17 https://x.com";
    QTest::newRow("a query") << "http://a.b/c?d=1&e=2" << "0-20 http://a.b/c?d=1&e=2";
    QTest::newRow("in brackets") << "(https://x.com)" << "1-14 https://x.com";
    QTest::newRow("several marks after") << "a https://x.com/p?q=1!?" << "2-21 https://x.com/p?q=1";
    QTest::newRow("a quote ends it") << "https://x.com\"y" << "0-13 https://x.com";
    QTest::newRow("two") << "https://a.com and http://b.org" << "0-13 https://a.com, 18-30 http://b.org";
    QTest::newRow("comma between") << "https://a.com,https://b.com" << "0-27 https://a.com,https://b.com";
    QTest::newRow("ftp") << "ftp://x.org" << "";
    QTest::newRow("capitals") << "HTTPS://X.ORG" << "";
    QTest::newRow("no scheme") << "www.x.com" << "";
    QTest::newRow("scheme alone") << "https://" << "";
    QTest::newRow("a tab ends it") << "https://x.com\tz" << "0-13 https://x.com";
}

void StylingTest::FindLinks() {
    QFETCH(QString, text);
    QFETCH(QString, links);
    QCOMPARE(Links(styling::FindLinks(text)), links);
}

void StylingTest::IsLink_data() {
    QTest::addColumn<QString>("url");
    QTest::addColumn<bool>("link");
    QTest::newRow("https") << "https://x.com" << true;
    QTest::newRow("http with a path") << "http://x.com/a?b=c" << true;
    QTest::newRow("a full stop after") << "https://x.com." << false;
    QTest::newRow("javascript") << "javascript:alert(1)" << false;
    QTest::newRow("file") << "file:///etc/passwd" << false;
    QTest::newRow("a space") << "https://x.com y" << false;
    QTest::newRow("text before") << "a https://x.com" << false;
    QTest::newRow("empty") << "" << false;
}

void StylingTest::IsLink() {
    QFETCH(QString, url);
    QFETCH(bool, link);
    QCOMPARE(styling::IsLink(url), link);
}

// NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers): tables of cases.
void StylingTest::JumboScale_data() {
    QTest::addColumn<QString>("text");
    QTest::addColumn<double>("scale");
    QTest::newRow("one") << QStringLiteral("😀") << 2.3;
    QTest::newRow("two") << QStringLiteral("😀😀") << 2.1;
    QTest::newRow("three with spaces") << QStringLiteral("😀 😀 😀") << 2.0;
    QTest::newRow("four") << QStringLiteral("😀😀😀😀") << 1.6;
    QTest::newRow("five") << QStringLiteral("😀😀😀😀😀") << 1.5;
    QTest::newRow("six") << QStringLiteral("😀😀😀😀😀😀") << 0.0;
    QTest::newRow("with a word") << QStringLiteral("hi 😀") << 0.0;
    QTest::newRow("empty") << QString() << 0.0;
    QTest::newRow("spaces") << QStringLiteral("   ") << 0.0;
    QTest::newRow("spaces around") << QStringLiteral(" 😀\n") << 2.3;
    QTest::newRow("skin tone") << QStringLiteral("👍🏽") << 2.3;
    QTest::newRow("flag") << QStringLiteral("🇩🇪") << 2.3;
    QTest::newRow("family, joined") << QStringLiteral("👨‍👩‍👧") << 2.3;
    QTest::newRow("heart with selector") << QStringLiteral("❤️") << 2.3;
    QTest::newRow("keycap") << QStringLiteral("1️⃣") << 0.0;
    QTest::newRow("no-break space between") << QStringLiteral("😀 😀") << 0.0;
    QTest::newRow("no-break space around") << QStringLiteral(" 😀 ") << 2.3;
}

void StylingTest::JumboScale() {
    QFETCH(QString, text);
    QFETCH(double, scale);
    QCOMPARE(styling::JumboScale(text), scale);
}

void StylingTest::EmojiRuns() {
    QCOMPARE(Runs(styling::EmojiRuns(QStringLiteral("a😀😀b😀"))), QStringLiteral("1-5 6-8"));
    QCOMPARE(Runs(styling::EmojiRuns(QStringLiteral("👍🏽 ok"))), QStringLiteral("0-4"));
    QCOMPARE(Runs(styling::EmojiRuns(QStringLiteral("plain"))), QString());
}

void StylingTest::Toggle_data() {
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("start");
    QTest::addColumn<int>("end");
    QTest::addColumn<int>("mark");
    QTest::addColumn<int>("toggle");
    QTest::addColumn<QString>("after");
    QTest::addColumn<int>("afterStart");
    QTest::addColumn<int>("afterEnd");
    const auto b = static_cast<int>(Mark::Bold);
    const auto i = static_cast<int>(Mark::Italic);
    const auto u = static_cast<int>(Mark::Underline);
    const auto s = static_cast<int>(Mark::Strike);
    const auto none = static_cast<int>(styling::Toggle::None);
    const auto add = static_cast<int>(styling::Toggle::Add);
    const auto remove = static_cast<int>(styling::Toggle::Remove);
    const auto refused = static_cast<int>(styling::Toggle::Refused);
    QTest::newRow("bold") << "hello" << 0 << 5 << b << add << "*hello*" << 0 << 7;
    QTest::newRow("hugs the text") << " hello " << 0 << 7 << b << add << " *hello* " << 1 << 8;
    QTest::newRow("reversed selection") << "hello" << 5 << 0 << b << add << "*hello*" << 0 << 7;
    QTest::newRow("bold off") << "*hello*" << 1 << 6 << b << remove << "hello" << 0 << 5;
    QTest::newRow("bold off, markers selected") << "*hello*" << 0 << 7 << b << remove << "hello" << 0 << 5;
    QTest::newRow("underline") << "hello" << 0 << 5 << u << add << "__hello__" << 0 << 9;
    QTest::newRow("underline off") << "__hello__" << 2 << 7 << u << remove << "hello" << 0 << 5;
    QTest::newRow("italic beside underline") << "__hello__" << 2 << 7 << i << refused << "__hello__" << 2 << 7;
    QTest::newRow("underline beside italic") << "_x_" << 1 << 2 << u << refused << "_x_" << 1 << 2;
    QTest::newRow("italic goes outside bold") << "*__x__*" << 3 << 4 << i << add << "_*__x__*_" << 0 << 9;
    QTest::newRow("italic inside bold") << "*x*" << 1 << 2 << i << add << "*_x_*" << 0 << 5;
    QTest::newRow("bold inside italic") << "_x_" << 1 << 2 << b << add << "_*x*_" << 0 << 5;
    QTest::newRow("second button") << "*word*" << 0 << 6 << i << add << "*_word_*" << 0 << 8;
    QTest::newRow("italic off inside bold") << "*_x_*" << 2 << 3 << i << remove << "*x*" << 0 << 3;
    QTest::newRow("bold off outside italic") << "*_x_*" << 2 << 3 << b << remove << "_x_" << 0 << 3;
    QTest::newRow("mid word") << "foobar" << 3 << 6 << b << refused << "foobar" << 3 << 6;
    QTest::newRow("two words") << "a b" << 0 << 3 << b << add << "*a b*" << 0 << 5;
    QTest::newRow("spaces only") << "a   b" << 1 << 4 << b << none << "a   b" << 1 << 4;
    QTest::newRow("empty") << "" << 0 << 0 << b << none << "" << 0 << 0;
    QTest::newRow("strike one of two") << "*a* *b*" << 1 << 2 << s << add << "*~a~* *b*" << 0 << 5;
    QTest::newRow("in a sentence") << "say hi now" << 4 << 6 << s << add << "say ~hi~ now" << 4 << 8;
    QTest::newRow("before a full stop") << "say hi." << 4 << 6 << b << add << "say *hi*." << 4 << 8;
    QTest::newRow("literal underscores") << "x_y_z" << 2 << 3 << i << refused << "x_y_z" << 2 << 3;
    QTest::newRow("two spans selected") << "*a* *b*" << 0 << 7 << b << add << "**a* *b**" << 0 << 9;
    QTest::newRow("across a span's end") << "*ab* cd" << 1 << 7 << i << refused << "*ab* cd" << 1 << 7;
    QTest::newRow("between two spans") << "*a*(b)*c*" << 3 << 6 << b << add << "*a**(b)**c*" << 2 << 9;
    QTest::newRow("the second of two") << "*hi* hi" << 5 << 7 << b << add << "*hi* *hi*" << 5 << 9;
    QTest::newRow("an unpaired star beside") << "a *b" << 3 << 4 << b << add << "a **b*" << 2 << 6;
}
// NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)

void StylingTest::Toggle() {
    QFETCH(QString, text);
    QFETCH(int, start);
    QFETCH(int, end);
    QFETCH(int, mark);
    QFETCH(int, toggle);
    QFETCH(QString, after);
    QFETCH(int, afterStart);
    QFETCH(int, afterEnd);
    const auto m = static_cast<Mark>(mark);
    QCOMPARE(static_cast<int>(styling::ToggleOf(text, start, end, m)), toggle);
    const styling::Edit edit = styling::ApplyToggle(text, start, end, m);
    QCOMPARE(edit.text, after);
    QCOMPARE(edit.selectionStart, qsizetype{afterStart});
    QCOMPARE(edit.selectionEnd, qsizetype{afterEnd});
}

void StylingTest::ToggleStylesWhatTheParserReads() {
    QString text = QStringLiteral("say hello now");
    constexpr qsizetype kWordStart = 4;
    constexpr qsizetype kWordEnd = 9;
    qsizetype start = kWordStart;
    qsizetype end = kWordEnd;
    for (const Mark mark : {Mark::Bold, Mark::Underline, Mark::Strike, Mark::Italic}) {
        QVERIFY(styling::ToggleOf(text, start, end, mark) == styling::Toggle::Add);
        const styling::Edit edit = styling::ApplyToggle(text, start, end, mark);
        text = edit.text;
        start = edit.selectionStart;
        end = edit.selectionEnd;
        QString selected = text.sliced(start, end - start);
        while (!selected.isEmpty() && QStringLiteral("*_~").contains(selected.front())) {
            selected.removeFirst();
        }
        while (!selected.isEmpty() && QStringLiteral("*_~").contains(selected.back())) {
            selected.chop(1);
        }
        QCOMPARE(selected, QStringLiteral("hello"));
    }
    const styling::Styled styled = styling::Parse(text);
    QCOMPARE(styled.text, QStringLiteral("say hello now"));
    QStringList marks;
    for (const styling::Span& span : styled.spans) {
        QCOMPARE(span.start, kWordStart);
        QCOMPARE(span.end, kWordEnd);
        marks.append(Letter(span.mark));
    }
    marks.sort();
    QCOMPARE(marks.join(QString()), QStringLiteral("BISU"));
}

QTEST_GUILESS_MAIN(StylingTest)
#include "styling_test.moc"
