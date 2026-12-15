
#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QTemporaryDir>

#include <array>
#include <cstdio>
#include <unistd.h>

#include "src/app/log.h"

namespace {

Q_LOGGING_CATEGORY(lcTest, "haoma.test")
Q_LOGGING_CATEGORY(lcQtLike, "qt.test")

namespace log = haoma::desktop::log;

QStringList Lines(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

}  

class LogTest : public QObject {
    Q_OBJECT

   private slots:
    void LineFormat();
    void EscapesKeepOneLine();
    void DebugOnlyWhenOn();
    void QtCategoriesOnlyAtDebug();
    void WithheldTextWritesNoPath();
    void RotatesToOneOldCopy();
    void RotateKeepsASmallFile();
    void UnwritablePathFallsBack();
    void LevelThreshold();
    void JsonLine();
    void StderrDash();
    void NewFileIs0600();
    void ClearEmptiesTheLogAndItsOldCopy();
};

void LogTest::LineFormat() {
    const QDateTime when(QDate(2026, 10, 12), QTime(14, 2, 3, 45), QTimeZone::UTC);
    QCOMPARE(log::FormatLine(QtInfoMsg, "haoma.theme", QStringLiteral("theme applied"), when),
             QStringLiteral("ts=2026-10-12T14:02:03.045Z level=info cat=haoma.theme msg=\"theme applied\"\n"));
    QCOMPARE(log::FormatLine(QtWarningMsg, nullptr, QStringLiteral("x"), when),
             QStringLiteral("ts=2026-10-12T14:02:03.045Z level=warning cat=default msg=\"x\"\n"));
    QVERIFY(log::FormatLine(QtDebugMsg, "a", {}, when).contains(QStringLiteral("level=debug")));
    QVERIFY(log::FormatLine(QtCriticalMsg, "a", {}, when).contains(QStringLiteral("level=critical")));
}

void LogTest::EscapesKeepOneLine() {
    const QDateTime when = QDateTime::currentDateTimeUtc();
    const QString line = log::FormatLine(QtInfoMsg, "haoma.test",
                                         QStringLiteral("a\"b\\c\nd\re\tf") + QChar(0x1B) + QStringLiteral("[2J"), when);
    QCOMPARE(line.count(QLatin1Char('\n')), 1);
    QVERIFY(line.endsWith(QStringLiteral(R"(msg="a\"b\\c\nd\re\tf\x1b[2J")") + QLatin1Char('\n')));
    QVERIFY(!line.contains(QChar(0x1B)));
}

void LogTest::DebugOnlyWhenOn() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("state/haoma-notes.log"));
    QVERIFY(log::Install({path, log::Level::Info, log::Format::Text, false, log::kMaxBytes}));
    qCDebug(lcTest) << "hidden";
    qCInfo(lcTest) << "shown";
    log::Uninstall();
    QStringList lines = Lines(path);
    QCOMPARE(lines.size(), 1);
    QVERIFY(lines.at(0).contains(QStringLiteral("level=info cat=haoma.test msg=\"shown\"")));

    QVERIFY(log::Install({path, log::Level::Debug, log::Format::Text, false, log::kMaxBytes}));
    qCDebug(lcTest) << "now shown";
    log::Uninstall();
    lines = Lines(path);
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines.at(1).contains(QStringLiteral("level=debug cat=haoma.test msg=\"now shown\"")));
}

void LogTest::QtCategoriesOnlyAtDebug() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("haoma-notes.log"));
    QVERIFY(log::Install({path, log::Level::Warn, log::Format::Text, false, log::kMaxBytes}));
    qCWarning(lcQtLike) << "a file name";
    qWarning("no category");
    qCWarning(lcTest) << "ours";
    log::Uninstall();
    QStringList lines = Lines(path);
    QCOMPARE(lines.size(), 1);
    QVERIFY(lines.at(0).contains(QStringLiteral("cat=haoma.test")));

    QVERIFY(log::Install({path, log::Level::Debug, log::Format::Text, false, log::kMaxBytes}));
    qCWarning(lcQtLike) << "a file name";
    log::Uninstall();
    lines = Lines(path);
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines.at(1).contains(QStringLiteral("level=warning cat=qt.test")));
}

void LogTest::WithheldTextWritesNoPath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("haoma-notes.log"));
    QVERIFY(log::Install({path, log::Level::Debug, log::Format::Text, false, log::kMaxBytes}));
    {
        const log::WithheldText withheld;
        qCWarning(lcQtLike) << "Unable to detect a launcher for 'file:///home/q/open/Zebra-secret.pdf'";
    }
    qCWarning(lcQtLike) << "after";
    log::Uninstall();
    const QStringList lines = Lines(path);
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines.at(0).contains(QStringLiteral("level=warning cat=qt.test msg=\"text withheld\"")));
    QVERIFY(!lines.at(0).contains(QStringLiteral("Zebra")));
    QVERIFY(lines.at(1).contains(QStringLiteral("msg=\"after\"")));
}

void LogTest::RotatesToOneOldCopy() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("haoma-notes.log"));
    const QString old = path + QStringLiteral(".1");
    constexpr qint64 kSmall = 300;
    QVERIFY(log::Install({path, log::Level::Info, log::Format::Text, false, kSmall}));
    constexpr int kFirstRound = 4;
    constexpr int kSecondRound = 8;
    for (int i = 0; i < kFirstRound; ++i) {
        qCInfo(lcTest) << "first round line" << i;
    }
    QVERIFY(QFile::exists(old));
    for (int i = 0; i < kSecondRound; ++i) {
        qCInfo(lcTest) << "second round line" << i;
    }
    log::Uninstall();
    QVERIFY(QFile::exists(old));
    QVERIFY(!Lines(old).join(QLatin1Char('\n')).contains(QStringLiteral("first round line 0")));
    QVERIFY(QFileInfo(path).size() <= kSmall);
    QVERIFY(!QFile::exists(path + QStringLiteral(".2")));

    QFile big(path);
    QVERIFY(big.open(QIODevice::WriteOnly));
    big.write(QByteArray(kSmall + 1, 'x'));
    big.close();
    QVERIFY(log::Install({path, log::Level::Info, log::Format::Text, false, kSmall}));
    qCInfo(lcTest) << "after start";
    log::Uninstall();
    QCOMPARE(Lines(path).size(), 1);
    QCOMPARE(QFileInfo(old).size(), kSmall + 1);
}

void LogTest::RotateKeepsASmallFile() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("small.log"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("one line\n");
    file.close();
    QVERIFY(!log::RotateIfLarge(path, log::kMaxBytes));
    QVERIFY(!log::RotateIfLarge(dir.filePath(QStringLiteral("none.log")), 0));
    QVERIFY(QFile::exists(path));
}

void LogTest::UnwritablePathFallsBack() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString blocker = dir.filePath(QStringLiteral("state"));
    QFile file(blocker);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    QVERIFY(!log::Install(
        {blocker + QStringLiteral("/haoma-notes.log"), log::Level::Info, log::Format::Text, false, log::kMaxBytes}));
    qCInfo(lcTest) << "to standard error";
    log::Uninstall();
}

void LogTest::LevelThreshold() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    struct Case {
        log::Level level;
        int wantLines;
    };
    const std::array<Case, 4> kCases{{
        {log::Level::Debug, 4},
        {log::Level::Info, 3},
        {log::Level::Warn, 2},
        {log::Level::Error, 1},
    }};
    int caseIndex = 0;
    for (const auto& c : kCases) {
        const QString path = dir.filePath(QStringLiteral("level-%1.log").arg(caseIndex++));
        QVERIFY(log::Install({path, c.level, log::Format::Text, false, log::kMaxBytes}));
        qCDebug(lcTest) << "d";
        qCInfo(lcTest) << "i";
        qCWarning(lcTest) << "w";
        qCCritical(lcTest) << "c";
        log::Uninstall();
        QCOMPARE(Lines(path).size(), c.wantLines);
    }
}

void LogTest::JsonLine() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("haoma-notes.log"));
    QVERIFY(log::Install({path, log::Level::Info, log::Format::Json, false, log::kMaxBytes}));
    qCInfo(lcTest) << (QStringLiteral("line1\n") + QChar(0x01) + QStringLiteral("line2"));
    log::Uninstall();
    const QStringList lines = Lines(path);
    QCOMPARE(lines.size(), 1);
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(lines.at(0).toUtf8(), &error);
    QCOMPARE(error.error, QJsonParseError::NoError);
    QVERIFY(doc.isObject());
    const QJsonObject object = doc.object();
    QVERIFY(object.contains(QStringLiteral("ts")));
    QCOMPARE(object.value(QStringLiteral("level")).toString(), QStringLiteral("info"));
    QCOMPARE(object.value(QStringLiteral("cat")).toString(), QStringLiteral("haoma.test"));
    QVERIFY(object.value(QStringLiteral("msg")).toString().contains(QStringLiteral("line1")));
}

void LogTest::StderrDash() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile capture(dir.filePath(QStringLiteral("stderr")));
    QVERIFY(capture.open(QIODevice::ReadWrite));
    static_cast<void>(std::fflush(stderr));
    const int saved = ::dup(STDERR_FILENO);
    QVERIFY(saved >= 0);
    QVERIFY(::dup2(capture.handle(), STDERR_FILENO) >= 0);
    const bool installed =
        log::Install({QStringLiteral("-"), log::Level::Info, log::Format::Text, false, log::kMaxBytes});
    qCInfo(lcTest) << "to standard error only";
    log::Uninstall();
    static_cast<void>(std::fflush(stderr));
    static_cast<void>(::dup2(saved, STDERR_FILENO));
    static_cast<void>(::close(saved));
    QVERIFY(installed);
    QVERIFY(capture.seek(0));
    QVERIFY(capture.readAll().contains("to standard error only"));
    QVERIFY(!QFile::exists(QStringLiteral("-")));
}

void LogTest::NewFileIs0600() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("state/haoma-notes.log"));
    QVERIFY(log::Install({path, log::Level::Info, log::Format::Text, false, log::kMaxBytes}));
    qCInfo(lcTest) << "line";
    log::Uninstall();
    const QFileDevice::Permissions perms = QFileInfo(path).permissions();
    QVERIFY(perms.testFlag(QFileDevice::ReadOwner));
    QVERIFY(perms.testFlag(QFileDevice::WriteOwner));
    constexpr QFileDevice::Permissions kGroupOrOther =
        QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther |
        QFileDevice::WriteOther | QFileDevice::ExeOther;
    QCOMPARE(perms & kGroupOrOther, QFileDevice::Permissions());
}

void LogTest::ClearEmptiesTheLogAndItsOldCopy() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("state/haoma-notes.log"));
    QVERIFY(log::Install({path, log::Level::Info, log::Format::Text, false, log::kMaxBytes}));
    qCInfo(lcTest) << "before";
    QFile old(path + QStringLiteral(".1"));
    QVERIFY(old.open(QIODevice::WriteOnly));
    QVERIFY(old.write("an older line\n") > 0);
    old.close();
    QVERIFY(log::Clear());
    QCOMPARE(QFileInfo(path).size(), 0);
    QVERIFY(!QFile::exists(path + QStringLiteral(".1")));
    qCInfo(lcTest) << "after";
    log::Uninstall();
    const QStringList lines = Lines(path);
    QCOMPARE(lines.size(), 1);
    QVERIFY(lines.at(0).contains(QStringLiteral("msg=\"after\"")));
    QVERIFY(log::Clear());
    QCOMPARE(Lines(path).size(), 1);
}

QTEST_GUILESS_MAIN(LogTest)
#include "log_test.moc"
