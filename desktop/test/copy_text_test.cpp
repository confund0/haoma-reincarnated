
#include <QtTest/QtTest>

#include <QString>

#include "src/core/copy_text.h"

namespace {

namespace copy_text = haoma::desktop::copy_text;
using copy_text::Form;

struct PartCase {
    QString raw;
    qsizetype start;
    qsizetype end;
};

QString PartText(const PartCase& at, Form form) {
    return copy_text::OfPart(at.raw, {.start = at.start, .end = at.end}, form).text;
}

}  

class CopyTextTest : public QObject {
    Q_OBJECT

   private slots:
    void WholeKeepsTheText() {
        const QString raw = QStringLiteral("*hi* _there_\r\nx*");
        const auto copy = copy_text::Whole(raw, Form::Markers);
        QCOMPARE(copy.text, raw);
        QVERIFY(copy.html.isEmpty());
    }

    void WholeAsText() {
        const auto copy = copy_text::Whole(QStringLiteral("*hi* _there_ ~x~"), Form::Plain);
        QCOMPARE(copy.text, QStringLiteral("hi there x"));
        QVERIFY(copy.html.isEmpty());
    }

    void WholeAsHtml() {
        const auto copy = copy_text::Whole(QStringLiteral("*a* _b_ __c__ ~d~"), Form::Html);
        QCOMPARE(copy.html, QStringLiteral("<strong>a</strong> <em>b</em> <u>c</u> <s>d</s>"));
        QCOMPARE(copy.text, copy.html);
    }

    void HtmlEscapes() {
        const auto copy = copy_text::Whole(QStringLiteral("<b>x</b> & \"q\"\r\nz\n"), Form::Html);
        QCOMPARE(copy.html, QStringLiteral("&lt;b&gt;x&lt;/b&gt; &amp; &quot;q&quot;<br>z<br>"));
        const auto breaks = copy_text::Whole(QStringLiteral("a\rb c d"), Form::Html);
        QCOMPARE(breaks.html, QStringLiteral("a<br>b<br>c<br>d"));
    }

    void HtmlLink() {
        const auto copy = copy_text::Whole(QStringLiteral("see https://x.org/a?b=1&c=2."), Form::Html);
        QCOMPARE(copy.html, QStringLiteral("see <a href=\"https://x.org/a?b=1&amp;c=2\">"
                                           "https://x.org/a?b=1&amp;c=2</a>."));
    }

    void HtmlNested() {
        const auto copy = copy_text::Whole(QStringLiteral("*bold _both_*"), Form::Html);
        QCOMPARE(copy.html, QStringLiteral("<strong>bold </strong><strong><em>both</em></strong>"));
    }

    void PartMarkers() {
        QCOMPARE(PartText({QStringLiteral("*bold* text"), 2, 7}, Form::Markers), QStringLiteral("*ld* te"));
        QCOMPARE(PartText({QStringLiteral("say _a *b* c_ now"), 6, 9}, Form::Markers), QStringLiteral("_*b* c_"));
        QCOMPARE(PartText({QStringLiteral("*bold* text"), 5, 9}, Form::Markers), QStringLiteral("text"));
    }

    void PartSpacesOutside() {
        QCOMPARE(PartText({QStringLiteral("x *a b* c"), 3, 6}, Form::Markers), QStringLiteral(" *b* "));
        QCOMPARE(PartText({QStringLiteral("*a b*"), 1, 2}, Form::Markers), QStringLiteral(" "));
    }

    void PartFallsBackToText() {
        QCOMPARE(PartText({QStringLiteral("_a __b__ c_"), 2, 5}, Form::Markers), QStringLiteral("b c"));
    }

    void PartAsText() {
        QCOMPARE(PartText({QStringLiteral("*bold* text"), 2, 7}, Form::Plain), QStringLiteral("ld te"));
    }

    void PartHtmlCutLink() {
        const auto copy =
            copy_text::OfPart(QStringLiteral("go https://x.org now"), {.start = 3, .end = 10}, Form::Html);
        QCOMPARE(copy.html, QStringLiteral("<a href=\"https://x.org\">https:/</a>"));
        QCOMPARE(copy.text, copy.html);
    }

    void PartPositions() {
        QCOMPARE(PartText({QStringLiteral("a\r\n*b*"), 2, 3}, Form::Markers), QStringLiteral("*b*"));
        QCOMPARE(PartText({QStringLiteral("😀 *b*"), 3, 4}, Form::Markers), QStringLiteral("*b*"));
    }

    void PartOutOfText() {
        QVERIFY(PartText({QStringLiteral("abc"), 1, 9}, Form::Markers).isEmpty());
        QVERIFY(PartText({QStringLiteral("abc"), -1, 2}, Form::Plain).isEmpty());
        QVERIFY(PartText({QStringLiteral("abc"), 2, 2}, Form::Html).isEmpty());
    }
};

QTEST_GUILESS_MAIN(CopyTextTest)
#include "copy_text_test.moc"
