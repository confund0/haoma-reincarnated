
#include <QtTest/QtTest>

#include "src/app/command_line.h"

namespace {

using haoma::desktop::CommandLine;
using haoma::desktop::KeeperArguments;
using haoma::desktop::KeeperLogFile;
using haoma::desktop::KeeperProgram;
using haoma::desktop::ParseCommandLine;
using haoma::desktop::ParsedCommandLine;

namespace log = haoma::desktop::log;

constexpr QLatin1StringView kVersion{"1.2.3"};

ParsedCommandLine Parse(const QStringList& args) {
    QStringList full;
    full << QStringLiteral("haoma-notes") << args;
    return ParseCommandLine(full, kVersion);
}

}  

class CommandLineTest : public QObject {
    Q_OBJECT

   private slots:
    void Defaults();
    void IdleTimeout();
    void DashForms();
    void AllFlags();
    void UnknownFlag_Exit2();
    void BadLevel_Exit2();
    void LevelWords();
    void BadFormat_Exit2();
    void TorBinAndSystemTor_Exit2();
    void Positional_Exit2();
    void Version_Exit0();
    void Help_Exit0();
    void KeeperProgram_DefaultAndFlag();
    void KeeperLogFile_BesideOrDash();
    void KeeperArguments_Order();
    void CallStats_PassedOn();
};

void CommandLineTest::Defaults() {
    const ParsedCommandLine result = Parse({});
    QVERIFY(result.run);
    QCOMPARE(result.exitCode, 0);
    QCOMPARE(result.line.cfgDir, QString());
    QCOMPARE(result.line.keeperBin, QString());
    QCOMPARE(result.line.haomadBin, QString());
    QCOMPARE(result.line.haomaBin, QString());
    QCOMPARE(result.line.vaultBin, QString());
    QCOMPARE(result.line.torBin, QString());
    QVERIFY(!result.line.systemTor);
    QVERIFY(!result.line.logLevelSet);
    QCOMPARE(result.line.logLevel, log::Level::Warn);
    QVERIFY(!result.line.callStats);
    QCOMPARE(result.line.logFile, QString());
    QCOMPARE(result.line.logFormat, log::Format::Text);
    QCOMPARE(result.line.idleTimeoutSeconds, 0);
}

void CommandLineTest::IdleTimeout() {
    const ParsedCommandLine set = Parse({QStringLiteral("-idle-timeout-seconds=20")});
    QVERIFY(set.run);
    QCOMPARE(set.line.idleTimeoutSeconds, 20);
    QVERIFY(!KeeperArguments(set.line, log::Level::Warn, QStringLiteral("-")).join(QLatin1Char(' '))
                 .contains(QStringLiteral("idle")));
    QCOMPARE(Parse({QStringLiteral("--idle-timeout-seconds"), QStringLiteral("0")}).line.idleTimeoutSeconds, 0);
    for (const QString& bad : {QStringLiteral("-1"), QStringLiteral("ten"), QStringLiteral("1.5")}) {
        const ParsedCommandLine result = Parse({QStringLiteral("--idle-timeout-seconds"), bad});
        QVERIFY(!result.run);
        QCOMPARE(result.exitCode, 2);
        QVERIFY(result.output.startsWith(QStringLiteral("haoma-notes: invalid --idle-timeout-seconds: ") + bad));
    }
}

void CommandLineTest::DashForms() {
    const ParsedCommandLine a = Parse({QStringLiteral("-cfg-dir"), QStringLiteral("a")});
    const ParsedCommandLine b = Parse({QStringLiteral("--cfg-dir"), QStringLiteral("a")});
    const ParsedCommandLine c = Parse({QStringLiteral("--cfg-dir=a")});
    QVERIFY(a.run);
    QVERIFY(b.run);
    QVERIFY(c.run);
    QCOMPARE(a.line.cfgDir, QStringLiteral("a"));
    QCOMPARE(b.line.cfgDir, QStringLiteral("a"));
    QCOMPARE(c.line.cfgDir, QStringLiteral("a"));
}

void CommandLineTest::AllFlags() {
    const ParsedCommandLine result = Parse({
        QStringLiteral("--cfg-dir"), QStringLiteral("/cfg"),
        QStringLiteral("--haoma-keeper-bin"), QStringLiteral("/bin/keeper"),
        QStringLiteral("--haomad-bin"), QStringLiteral("/bin/haomad"),
        QStringLiteral("--haoma-bin"), QStringLiteral("/bin/haoma"),
        QStringLiteral("--haoma-vault-bin"), QStringLiteral("/bin/vault"),
        QStringLiteral("--tor-bin"), QStringLiteral("/bin/tor"),
        QStringLiteral("--log-level"), QStringLiteral("debug"),
        QStringLiteral("--log-file"), QStringLiteral("/log/file"),
        QStringLiteral("--log-format"), QStringLiteral("json"),
    });
    QVERIFY(result.run);
    QCOMPARE(result.line.cfgDir, QStringLiteral("/cfg"));
    QCOMPARE(result.line.keeperBin, QStringLiteral("/bin/keeper"));
    QCOMPARE(result.line.haomadBin, QStringLiteral("/bin/haomad"));
    QCOMPARE(result.line.haomaBin, QStringLiteral("/bin/haoma"));
    QCOMPARE(result.line.vaultBin, QStringLiteral("/bin/vault"));
    QCOMPARE(result.line.torBin, QStringLiteral("/bin/tor"));
    QVERIFY(!result.line.systemTor);
    QVERIFY(result.line.logLevelSet);
    QCOMPARE(result.line.logLevel, log::Level::Debug);
    QCOMPARE(result.line.logFile, QStringLiteral("/log/file"));
    QCOMPARE(result.line.logFormat, log::Format::Json);

    const ParsedCommandLine systemTor = Parse({QStringLiteral("--system-tor")});
    QVERIFY(systemTor.run);
    QVERIFY(systemTor.line.systemTor);

    const ParsedCommandLine valued = Parse({QStringLiteral("--system-tor=false")});
    QVERIFY(!valued.run);
    QCOMPARE(valued.exitCode, 2);
}

void CommandLineTest::UnknownFlag_Exit2() {
    const ParsedCommandLine result = Parse({QStringLiteral("--no-such-flag")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 2);
    QVERIFY(result.output.startsWith(QStringLiteral("haoma-notes: ")));
    QVERIFY(result.output.contains(QStringLiteral("--cfg-dir")));
}

void CommandLineTest::BadLevel_Exit2() {
    const ParsedCommandLine result = Parse({QStringLiteral("--log-level"), QStringLiteral("loud")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 2);
    QVERIFY(result.output.startsWith(QStringLiteral("haoma-notes: invalid --log-level: loud")));
}

void CommandLineTest::LevelWords() {
    const ParsedCommandLine warning = Parse({QStringLiteral("--log-level"), QStringLiteral("warning")});
    QVERIFY(warning.run);
    QCOMPARE(warning.line.logLevel, log::Level::Warn);
    QVERIFY(warning.line.logLevelSet);

    const ParsedCommandLine debug = Parse({QStringLiteral("--log-level"), QStringLiteral("DEBUG")});
    QVERIFY(debug.run);
    QCOMPARE(debug.line.logLevel, log::Level::Debug);
    QVERIFY(debug.line.logLevelSet);
}

void CommandLineTest::BadFormat_Exit2() {
    const ParsedCommandLine result = Parse({QStringLiteral("--log-format"), QStringLiteral("xml")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 2);
    QVERIFY(result.output.startsWith(QStringLiteral("haoma-notes: invalid --log-format: xml")));
}

void CommandLineTest::TorBinAndSystemTor_Exit2() {
    const ParsedCommandLine result =
        Parse({QStringLiteral("--tor-bin"), QStringLiteral("/bin/tor"), QStringLiteral("--system-tor")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 2);
    QCOMPARE(result.output,
             QStringLiteral("haoma-notes: --tor-bin names the tor haomad starts; --system-tor uses a tor "
                             "that is already running. Pass one or the other\n"));
}

void CommandLineTest::Positional_Exit2() {
    const ParsedCommandLine result = Parse({QStringLiteral("extra")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 2);
    QVERIFY(result.output.startsWith(QStringLiteral("haoma-notes: ")));
}

void CommandLineTest::Version_Exit0() {
    const ParsedCommandLine result = Parse({QStringLiteral("--version")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 0);
    QCOMPARE(result.output, QStringLiteral("haoma-notes 1.2.3\n"));
}

void CommandLineTest::Help_Exit0() {
    const ParsedCommandLine result = Parse({QStringLiteral("--help")});
    QVERIFY(!result.run);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.output.contains(QStringLiteral("--cfg-dir")));
}

void CommandLineTest::KeeperProgram_DefaultAndFlag() {
    CommandLine line;
    QCOMPARE(KeeperProgram(line, QStringLiteral("/app")), QStringLiteral("/app/haoma-keeper"));
    line.keeperBin = QStringLiteral("/other/keeper");
    QCOMPARE(KeeperProgram(line, QStringLiteral("/app")), QStringLiteral("/other/keeper"));
}

void CommandLineTest::KeeperLogFile_BesideOrDash() {
    QCOMPARE(KeeperLogFile(QStringLiteral("/state/haoma-notes.log"), true),
             QStringLiteral("/state/haoma-keeper.log"));
    QCOMPARE(KeeperLogFile(QStringLiteral("/state/haoma-notes.log"), false), QStringLiteral("-"));
    QCOMPARE(KeeperLogFile(QStringLiteral("-"), true), QStringLiteral("-"));
}

void CommandLineTest::KeeperArguments_Order() {
    CommandLine line;
    const QStringList expectedNone = {
        QStringLiteral("--log-level"), QStringLiteral("warn"), QStringLiteral("--log-format"),
        QStringLiteral("text"),        QStringLiteral("--log-file"), QStringLiteral("-"),
    };
    const QStringList actualNone = KeeperArguments(line, log::Level::Warn, QStringLiteral("-"));
    QCOMPARE(actualNone, expectedNone);

    line.cfgDir = QStringLiteral("/cfg");
    line.haomadBin = QStringLiteral("/bin/haomad");
    line.haomaBin = QStringLiteral("/bin/haoma");
    line.vaultBin = QStringLiteral("/bin/vault");
    line.torBin = QStringLiteral("/bin/tor");
    line.systemTor = true;
    line.callStats = true;
    line.logFormat = log::Format::Json;
    const QStringList expected = {
        QStringLiteral("--cfg-dir"),          QStringLiteral("/cfg"),
        QStringLiteral("--haomad-bin"),       QStringLiteral("/bin/haomad"),
        QStringLiteral("--haoma-bin"),        QStringLiteral("/bin/haoma"),
        QStringLiteral("--haoma-vault-bin"),  QStringLiteral("/bin/vault"),
        QStringLiteral("--tor-bin"),          QStringLiteral("/bin/tor"),
        QStringLiteral("--system-tor"),
        QStringLiteral("--log-level"),        QStringLiteral("debug"),
        QStringLiteral("--call-stats"),
        QStringLiteral("--log-format"),       QStringLiteral("json"),
        QStringLiteral("--log-file"),         QStringLiteral("keeper.log"),
    };
    const QStringList actual = KeeperArguments(line, log::Level::Debug, QStringLiteral("keeper.log"));
    QCOMPARE(actual, expected);
}

void CommandLineTest::CallStats_PassedOn() {
    const ParsedCommandLine set = Parse({QStringLiteral("-call-stats")});
    QVERIFY(set.run);
    QVERIFY(set.line.callStats);
    QVERIFY(KeeperArguments(set.line, log::Level::Warn, QStringLiteral("-")).contains(QStringLiteral("--call-stats")));

    const ParsedCommandLine unset = Parse({});
    QVERIFY(unset.run);
    QVERIFY(!KeeperArguments(unset.line, log::Level::Warn, QStringLiteral("-")).contains(QStringLiteral("--call-stats")));

    const ParsedCommandLine valued = Parse({QStringLiteral("--call-stats=true")});
    QVERIFY(!valued.run);
    QCOMPARE(valued.exitCode, 2);
}

QTEST_GUILESS_MAIN(CommandLineTest)
#include "command_line_test.moc"
