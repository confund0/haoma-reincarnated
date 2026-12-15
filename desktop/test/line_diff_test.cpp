
#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QString>
#include <QStringList>

#include "src/core/line_diff.h"

namespace {

namespace linediff = haoma::desktop::linediff;
using linediff::DiffHunk;
using linediff::DiffLineKind;
using linediff::LineDiff;

QString JoinLines(const QStringList& lines) { return lines.join(QLatin1Char('\n')) + QLatin1Char('\n'); }

QString Lines(int count) {
    QStringList out;
    out.reserve(count);
    for (int i = 1; i <= count; ++i) {
        out.push_back(QStringLiteral("line%1").arg(i));
    }
    return JoinLines(out);
}

QString Shown(const DiffHunk& hunk) {
    QStringList out;
    out.push_back(linediff::FormatHunkHeader(hunk));
    for (const linediff::DiffLine& line : hunk.lines) {
        QChar mark = QLatin1Char(' ');
        if (line.kind == DiffLineKind::Removed) {
            mark = QLatin1Char('-');
        } else if (line.kind == DiffLineKind::Added) {
            mark = QLatin1Char('+');
        }
        out.push_back(QString(mark) + line.text);
    }
    return out.join(QLatin1Char('\n'));
}

QString ShownAll(const LineDiff& diff) {
    QStringList out;
    for (const DiffHunk& hunk : diff.hunks) {
        out.push_back(Shown(hunk));
    }
    return out.join(QLatin1Char('\n'));
}

}  

class LineDiffTest : public QObject {
    Q_OBJECT

   private slots:
    void EqualTextsGiveNoHunk();
    void OneLineAddedAtTheStart();
    void OneLineRemovedInTheMiddle();
    void OneLineChangedAtTheEnd();
    void TwoChangesSixApartMerge();
    void TwoChangesEightApartDoNotMerge();
    void CrlfOnOneSideOnlyGivesNoChange();
    void OneSideEmpty();
    void PastTheCapGivesTooMany();
    void ALargePairWithAFewChangesIsFast();
};

void LineDiffTest::EqualTextsGiveNoHunk() {
    const QString text = Lines(5);
    const LineDiff diff = linediff::DiffLines(text, text);
    QVERIFY(!diff.tooMany);
    QVERIFY(diff.hunks.empty());
}

void LineDiffTest::OneLineAddedAtTheStart() {
    const QString oldText = Lines(3);
    QStringList lines{"NEW", "line1", "line2", "line3"};
    const QString newText = JoinLines(lines);
    const LineDiff diff = linediff::DiffLines(oldText, newText);
    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{1});
    QCOMPARE(ShownAll(diff), QStringLiteral("@@ -1,3 +1,4 @@\n+NEW\n line1\n line2\n line3"));
}

void LineDiffTest::OneLineRemovedInTheMiddle() {
    QStringList oldLines{"a", "b", "c", "d", "e", "f", "g"};
    QStringList newLines{"a", "b", "c", "e", "f", "g"};
    const LineDiff diff = linediff::DiffLines(JoinLines(oldLines), JoinLines(newLines));
    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{1});
    QCOMPARE(ShownAll(diff),
             QStringLiteral("@@ -1,7 +1,6 @@\n a\n b\n c\n-d\n e\n f\n g"));
}

void LineDiffTest::OneLineChangedAtTheEnd() {
    QStringList oldLines{"a", "b", "c", "d"};
    QStringList newLines{"a", "b", "c", "CHANGED"};
    const LineDiff diff = linediff::DiffLines(JoinLines(oldLines), JoinLines(newLines));
    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{1});
    QCOMPARE(ShownAll(diff), QStringLiteral("@@ -1,4 +1,4 @@\n a\n b\n c\n-d\n+CHANGED"));
}

void LineDiffTest::TwoChangesSixApartMerge() {
    constexpr int kLines = 25;
    constexpr int kFirst = 9;
    constexpr int kSecond = 16;
    QStringList oldLines;
    for (int i = 1; i <= kLines; ++i) {
        oldLines.push_back(QStringLiteral("line%1").arg(i));
    }
    QStringList newLines = oldLines;
    oldLines[kFirst] = "CHANGED10";
    oldLines[kSecond] = "CHANGED17";
    const LineDiff diff = linediff::DiffLines(JoinLines(oldLines), JoinLines(newLines));
    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{1});
    QCOMPARE(ShownAll(diff), QStringLiteral("@@ -7,14 +7,14 @@\n"
                                             " line7\n"
                                             " line8\n"
                                             " line9\n"
                                             "-CHANGED10\n"
                                             "+line10\n"
                                             " line11\n"
                                             " line12\n"
                                             " line13\n"
                                             " line14\n"
                                             " line15\n"
                                             " line16\n"
                                             "-CHANGED17\n"
                                             "+line17\n"
                                             " line18\n"
                                             " line19\n"
                                             " line20"));
}

void LineDiffTest::TwoChangesEightApartDoNotMerge() {
    constexpr int kLines = 30;
    constexpr int kFirst = 9;
    constexpr int kSecond = 17;
    QStringList oldLines;
    for (int i = 1; i <= kLines; ++i) {
        oldLines.push_back(QStringLiteral("line%1").arg(i));
    }
    QStringList newLines = oldLines;
    oldLines[kFirst] = "CHANGED10";
    oldLines[kSecond] = "CHANGED18";
    const LineDiff diff = linediff::DiffLines(JoinLines(oldLines), JoinLines(newLines));
    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{2});
    QCOMPARE(ShownAll(diff), QStringLiteral("@@ -7,7 +7,7 @@\n"
                                             " line7\n"
                                             " line8\n"
                                             " line9\n"
                                             "-CHANGED10\n"
                                             "+line10\n"
                                             " line11\n"
                                             " line12\n"
                                             " line13\n"
                                             "@@ -15,7 +15,7 @@\n"
                                             " line15\n"
                                             " line16\n"
                                             " line17\n"
                                             "-CHANGED18\n"
                                             "+line18\n"
                                             " line19\n"
                                             " line20\n"
                                             " line21"));
}

void LineDiffTest::CrlfOnOneSideOnlyGivesNoChange() {
    QStringList lines{"a", "b", "c"};
    const QString lf = JoinLines(lines);
    const QString crlf = lf;
    QString withCr = crlf;
    withCr.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    const LineDiff diff = linediff::DiffLines(lf, withCr);
    QVERIFY(!diff.tooMany);
    QVERIFY(diff.hunks.empty());
}

void LineDiffTest::OneSideEmpty() {
    const QString text = Lines(3);
    const LineDiff diff = linediff::DiffLines(QString(), text);
    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{1});
    QCOMPARE(ShownAll(diff), QStringLiteral("@@ -0,0 +1,3 @@\n+line1\n+line2\n+line3"));
}

void LineDiffTest::PastTheCapGivesTooMany() {
    constexpr int kCapLines = 1500;
    QStringList oldLines;
    QStringList newLines;
    oldLines.reserve(kCapLines);
    newLines.reserve(kCapLines);
    for (int i = 0; i < kCapLines; ++i) {
        oldLines.push_back(QStringLiteral("old%1").arg(i));
        newLines.push_back(QStringLiteral("new%1").arg(i));
    }
    const LineDiff diff = linediff::DiffLines(JoinLines(oldLines), JoinLines(newLines));
    QVERIFY(diff.tooMany);
    QVERIFY(diff.hunks.empty());
}

void LineDiffTest::ALargePairWithAFewChangesIsFast() {
    constexpr int kLineCount = 150000;  
    QStringList oldLines;
    oldLines.reserve(kLineCount);
    for (int i = 0; i < kLineCount; ++i) {
        oldLines.push_back(QStringLiteral("a rather longer line of text, number %1").arg(i));
    }
    QStringList newLines = oldLines;
    constexpr int kNearEnd = 100;
    newLines[kNearEnd] = "a changed line near the start";
    newLines[kLineCount / 2] = "a changed line in the middle";
    newLines.insert(kLineCount - kNearEnd, "an inserted line near the end");
    const QString oldText = JoinLines(oldLines);
    const QString newText = JoinLines(newLines);

    QElapsedTimer timer;
    timer.start();
    const LineDiff diff = linediff::DiffLines(oldText, newText);
    const qint64 elapsedMs = timer.elapsed();

    QVERIFY(!diff.tooMany);
    QCOMPARE(diff.hunks.size(), std::size_t{3});
    if (qEnvironmentVariableIsEmpty("HAOMA_UNDER_VALGRIND")) {
        QVERIFY2(elapsedMs < 3000, qPrintable(QStringLiteral("took %1 ms").arg(elapsedMs)));
    }
}

QTEST_MAIN(LineDiffTest)
#include "line_diff_test.moc"
