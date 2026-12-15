
#include <QtTest/QtTest>

#include <QFile>
#include <QFileDevice>
#include <QLoggingCategory>
#include <QTemporaryDir>

#include <csignal>

#include "src/app/keeper_link.h"

namespace {

using haoma::desktop::KeeperLink;

constexpr int kSettleMs = 50;
constexpr std::chrono::milliseconds kShortStopCap{300};
constexpr qsizetype kAfterExitWrite = qsizetype{100} * 1024;

constexpr QFileDevice::Permissions kExecutablePerms =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadUser |
    QFileDevice::WriteUser | QFileDevice::ExeUser | QFileDevice::ReadGroup | QFileDevice::ExeGroup |
    QFileDevice::ReadOther | QFileDevice::ExeOther;

QString MakeScript(const QTemporaryDir& dir, const QString& name, const QByteArray& body) {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return {};
    }
    file.write("#!/bin/sh\n");
    file.write(body);
    file.close();
    QFile::setPermissions(path, kExecutablePerms);
    return path;
}

}  

class KeeperLinkTest : public QObject {
    Q_OBJECT

   private slots:
    static void initTestCase() { static_cast<void>(std::signal(SIGPIPE, SIG_DFL)); }
    void LineBothWays();
    void WriteBeforeRunning_Kept();
    void NoProgram_StartsNothing();
    void MissingBinary_Gone();
    void Exits_LinesThenGone();
    void Quit_NoGone();
    void Quit_ExitCode_NotClean();
    void Quit_IgnoresEof_Killed();
    void LargeLine_Flushes();
    void Stderr_LoggedAtDebug();
    void WriteAfterExit_Dropped();
    void Stderr_Forwarded_NotLogged();
    void ClosedInput_WriteNoSignal();
    void Destructor_KillsRunning();
};

void KeeperLinkTest::LineBothWays() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "cat\n");

    QByteArrayList lines;
    int gone = 0;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {[&](const QByteArray& line) { lines.append(line); },
                              [&]() { ++gone; }});
    link.Start();
    link.Write(QByteArrayLiteral("{\"id\":\"k-1\",\"verb\":\"idle\"}\n"));

    QVERIFY(QTest::qWaitFor([&] { return lines.size() == 1; }, 5000));
    QCOMPARE(lines.at(0), QByteArray("{\"id\":\"k-1\",\"verb\":\"idle\"}"));
    QCOMPARE(gone, 0);

    link.CloseInput();
    QVERIFY(link.WaitStopped());
}

void KeeperLinkTest::WriteBeforeRunning_Kept() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "cat\n");

    QByteArrayList lines;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {[&](const QByteArray& line) { lines.append(line); }, nullptr});
    link.Start();
    link.Write(QByteArrayLiteral("{\"id\":\"k-2\"}\n"));

    QVERIFY(QTest::qWaitFor([&] { return lines.size() == 1; }, 5000));
    QCOMPARE(lines.at(0), QByteArray("{\"id\":\"k-2\"}"));

    link.CloseInput();
    QVERIFY(link.WaitStopped());
}

void KeeperLinkTest::NoProgram_StartsNothing() {
    bool gotLine = false;
    bool gotGone = false;
    KeeperLink::Options options;
    KeeperLink link(options, {[&](const QByteArray&) { gotLine = true; }, [&]() { gotGone = true; }});
    link.Start();
    link.Write(QByteArrayLiteral("{\"id\":\"k-3\"}\n"));

    QTest::qWait(kSettleMs);
    QVERIFY(!gotLine);
    QVERIFY(!gotGone);
    QVERIFY(!link.Running());
    QVERIFY(link.WaitStopped());
}

void KeeperLinkTest::MissingBinary_Gone() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    int gone = 0;
    KeeperLink::Options options;
    options.program = dir.filePath(QStringLiteral("does-not-exist"));
    KeeperLink link(options, {nullptr, [&]() { ++gone; }});
    link.Start();

    QVERIFY(QTest::qWaitFor([&] { return gone == 1; }, 5000));
    link.Write(QByteArrayLiteral("{\"id\":\"k-4\"}\n"));
    QTest::qWait(kSettleMs);
    QCOMPARE(gone, 1);
}

void KeeperLinkTest::Exits_LinesThenGone() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program =
        MakeScript(dir, QStringLiteral("fake.sh"), "echo one\necho two\nexit 3\n");

    QStringList events;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {[&](const QByteArray& line) { events.append(QString::fromUtf8(line)); },
                              [&]() { events.append(QStringLiteral("gone")); }});
    link.Start();

    QVERIFY(QTest::qWaitFor([&] { return events.size() == 3; }, 5000));
    QCOMPARE(events, QStringList({QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("gone")}));
}

void KeeperLinkTest::Quit_NoGone() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "cat\n");

    bool gone = false;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {nullptr, [&]() { gone = true; }});
    link.Start();
    QTest::qWait(kSettleMs);
    QVERIFY(!link.ExitedCleanly());

    link.CloseInput();
    QVERIFY(link.WaitStopped());
    QVERIFY(!link.Running());
    QVERIFY(!gone);
    QVERIFY(link.ExitedCleanly());
}

void KeeperLinkTest::Quit_ExitCode_NotClean() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "cat >/dev/null; exit 3\n");

    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {nullptr, nullptr});
    link.Start();
    QTest::qWait(kSettleMs);

    link.CloseInput();
    QVERIFY(link.WaitStopped());
    QVERIFY(!link.ExitedCleanly());
}

void KeeperLinkTest::Quit_IgnoresEof_Killed() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program =
        MakeScript(dir, QStringLiteral("fake.sh"), "cat >/dev/null; sleep 30\n");

    KeeperLink::Options options;
    options.program = program;
    options.stopCap = kShortStopCap;
    KeeperLink link(options, {nullptr, nullptr});
    link.Start();
    QTest::qWait(kSettleMs);

    QElapsedTimer timer;
    timer.start();
    link.CloseInput();
    QVERIFY(!link.WaitStopped());
    QVERIFY(timer.elapsed() < 5000);
    QVERIFY(!link.Running());
    QVERIFY(!link.ExitedCleanly());
}

void KeeperLinkTest::LargeLine_Flushes() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    constexpr int kLineSize = 1024 * 1024;
    const QString program = MakeScript(
        dir, QStringLiteral("fake.sh"),
        QStringLiteral("sleep 1; head -c %1 | tail -c 11; cat\n").arg(kLineSize + 1).toUtf8());

    QByteArrayList lines;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {[&](const QByteArray& line) { lines.append(line); }, nullptr});
    link.Start();

    constexpr int kDigits = 10;
    QByteArray big;
    big.reserve(kLineSize + 1);
    for (int i = 0; i < kLineSize; ++i) {
        big.append(static_cast<char>('0' + (i % kDigits)));
    }
    big.append('\n');
    link.Write(big);
    const qsizetype held = link.PendingBytesForTest();
    QVERIFY(held > 0);
    const QByteArray after = QByteArrayLiteral("after\n");
    link.Write(after);
    QCOMPARE(link.PendingBytesForTest(), held + after.size());

    QVERIFY(QTest::qWaitFor([&] { return lines.size() >= 2; }, 10000));
    QCOMPARE(lines.at(0), big.mid(kLineSize - kDigits, kDigits));
    QCOMPARE(lines.at(1), QByteArray("after"));
    QCOMPARE(lines.size(), 2);
    QCOMPARE(link.PendingBytesForTest(), qsizetype(0));

    link.CloseInput();
    QVERIFY(link.WaitStopped());
}

void KeeperLinkTest::Stderr_LoggedAtDebug() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "echo boom >&2\ncat\n");

    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));

    struct Seen {
        QByteArray category;
        QtMsgType type;
        QString text;
    };
    static QVector<Seen> seen;
    seen.clear();
    QtMessageHandler previous = qInstallMessageHandler(
        [](QtMsgType type, const QMessageLogContext& context, const QString& text) {
            seen.append({QByteArray(context.category ? context.category : ""), type, text});
        });

    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {nullptr, nullptr});
    link.Start();

    QVERIFY(QTest::qWaitFor(
        [&] {
            for (const Seen& entry : seen) {
                if (entry.category == QByteArray("haoma.keeper") && entry.type == QtDebugMsg &&
                    entry.text.contains(QStringLiteral("boom"))) {
                    return true;
                }
            }
            return false;
        },
        5000));

    qInstallMessageHandler(previous);
    link.CloseInput();
    QVERIFY(link.WaitStopped());
}

void KeeperLinkTest::Stderr_Forwarded_NotLogged() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "echo boom >&2\necho ready\ncat\n");

    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    static QStringList keeperLines;
    keeperLines.clear();
    QtMessageHandler previous = qInstallMessageHandler(
        [](QtMsgType  , const QMessageLogContext& context, const QString& text) {
            if (context.category != nullptr && QByteArray(context.category) == "haoma.keeper") {
                keeperLines.append(text);
            }
        });

    QByteArrayList lines;
    KeeperLink::Options options;
    options.program = program;
    options.forwardStderr = true;
    KeeperLink link(options, {[&](const QByteArray& line) { lines.append(line); }, nullptr});
    link.Start();
    QVERIFY(QTest::qWaitFor([&] { return lines.size() == 1; }, 5000));
    QTest::qWait(kSettleMs);
    qInstallMessageHandler(previous);
    QVERIFY(!keeperLines.isEmpty());
    for (const QString& text : keeperLines) {
        QVERIFY2(!text.contains(QStringLiteral("boom")), qPrintable(text));
    }
    link.CloseInput();
    QVERIFY(link.WaitStopped());
}

void KeeperLinkTest::WriteAfterExit_Dropped() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "exit 0\n");

    int gone = 0;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {nullptr, [&]() { ++gone; }});
    link.Start();

    QVERIFY(QTest::qWaitFor([&] { return gone == 1; }, 5000));

    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    static QStringList keeperLines;
    keeperLines.clear();
    QtMessageHandler previous = qInstallMessageHandler(
        [](QtMsgType  , const QMessageLogContext& context, const QString& text) {
            if (context.category != nullptr && QByteArray(context.category) == "haoma.keeper") {
                keeperLines.append(text);
            }
        });
    QByteArray big(kAfterExitWrite, 'y');
    link.Write(big);
    qInstallMessageHandler(previous);
    QCOMPARE(link.PendingBytesForTest(), qsizetype(0));
    QCOMPARE(keeperLines.size(), 1);
    QVERIFY2(keeperLines.first().startsWith(QStringLiteral("dropping a line")), qPrintable(keeperLines.first()));
}

void KeeperLinkTest::ClosedInput_WriteNoSignal() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "exec 0<&-\necho closed\nsleep 30\n");

    QByteArrayList lines;
    int gone = 0;
    KeeperLink::Options options;
    options.program = program;
    KeeperLink link(options, {[&](const QByteArray& line) { lines.append(line); }, [&]() { ++gone; }});
    link.Start();
    QVERIFY(QTest::qWaitFor([&] { return lines.size() == 1; }, 5000));

    link.Write(QByteArrayLiteral("{\"id\":\"k-1\",\"verb\":\"idle\"}\n"));
    link.Write(QByteArrayLiteral("{\"id\":\"k-2\",\"verb\":\"idle\"}\n"));
    QCOMPARE(link.PendingBytesForTest(), qsizetype(0));
    QVERIFY(link.Running());
    QCOMPARE(gone, 0);
}

void KeeperLinkTest::Destructor_KillsRunning() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString program = MakeScript(dir, QStringLiteral("fake.sh"), "sleep 30\n");

    bool gone = false;
    QElapsedTimer timer;
    timer.start();
    {
        KeeperLink::Options options;
        options.program = program;
        KeeperLink link(options, {nullptr, [&]() { gone = true; }});
        link.Start();
        QTest::qWait(kSettleMs);
    }
    QVERIFY(timer.elapsed() < 5000);
    QVERIFY(!gone);
}

QTEST_GUILESS_MAIN(KeeperLinkTest)
#include "keeper_link_test.moc"
