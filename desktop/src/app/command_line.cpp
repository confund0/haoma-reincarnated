
#include "src/app/command_line.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QFileInfo>

namespace haoma::desktop {
namespace {

QString Prefixed(const QString& text) {
    return QStringLiteral("haoma-notes: ") + text + QLatin1Char('\n');
}

bool ParseLevel(const QString& value, log::Level& level) {
    const QString word = value.trimmed().toLower();
    if (word.isEmpty() || word == QLatin1StringView("warn") || word == QLatin1StringView("warning")) {
        level = log::Level::Warn;
    } else if (word == QLatin1StringView("debug")) {
        level = log::Level::Debug;
    } else if (word == QLatin1StringView("info")) {
        level = log::Level::Info;
    } else if (word == QLatin1StringView("error")) {
        level = log::Level::Error;
    } else {
        return false;
    }
    return true;
}

bool ParseFormat(const QString& value, log::Format& format) {
    const QString word = value.trimmed().toLower();
    if (word.isEmpty() || word == QLatin1StringView("text")) {
        format = log::Format::Text;
    } else if (word == QLatin1StringView("json")) {
        format = log::Format::Json;
    } else {
        return false;
    }
    return true;
}

QLatin1StringView LevelFlagWord(log::Level level) {
    switch (level) {
        case log::Level::Debug:
            return QLatin1StringView("debug");
        case log::Level::Info:
            return QLatin1StringView("info");
        case log::Level::Warn:
            return QLatin1StringView("warn");
        case log::Level::Error:
            return QLatin1StringView("error");
    }
    return QLatin1StringView("warn");
}

QLatin1StringView FormatFlagWord(log::Format format) {
    return format == log::Format::Json ? QLatin1StringView("json") : QLatin1StringView("text");
}

}  

ParsedCommandLine ParseCommandLine(const QStringList& arguments, const QString& version) {
    QCommandLineParser parser;
    parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);

    const QCommandLineOption cfgDirOption(
        QStringList{QStringLiteral("cfg-dir")},
        QStringLiteral("data root: anchors vault.enc + vault.lock + daemon tier dirs. Empty = platform "
                        "per-user dir (Linux ~/.haoma, Windows %AppData%/haoma). Tilde + relative paths "
                        "resolved against CWD. Passed on to the keeper."),
        QStringLiteral("path"));
    const QCommandLineOption keeperBinOption(
        QStringList{QStringLiteral("haoma-keeper-bin")},
        QStringLiteral("path to the haoma-keeper binary; default = same directory as haoma-notes."),
        QStringLiteral("path"));
    const QCommandLineOption haomadBinOption(
        QStringList{QStringLiteral("haomad-bin")},
        QStringLiteral("path to the haomad binary; default = same directory as haoma-keeper. "
                        "Passed on to the keeper."),
        QStringLiteral("path"));
    const QCommandLineOption haomaBinOption(
        QStringList{QStringLiteral("haoma-bin")},
        QStringLiteral("path to the haoma binary; default = same directory as haoma-keeper. "
                        "Passed on to the keeper."),
        QStringLiteral("path"));
    const QCommandLineOption vaultBinOption(
        QStringList{QStringLiteral("haoma-vault-bin")},
        QStringLiteral("path to the haoma-vault binary used for vault writes; default = same directory "
                        "as haoma-keeper. Passed on to the keeper."),
        QStringLiteral("path"));
    const QCommandLineOption torBinOption(
        QStringList{QStringLiteral("tor-bin")},
        QStringLiteral("tor binary haomad starts as a tor of its own, with its data dir in <cfg-dir>/tor; "
                        "a bare name is looked up on PATH. No tor control password is needed with it. "
                        "Not used with --system-tor. Passed on to the keeper."),
        QStringLiteral("path"));
    const QCommandLineOption systemTorOption(
        QStringList{QStringLiteral("system-tor")},
        QStringLiteral("use the tor already running on 127.0.0.1:9050 (SOCKS) and 9051 (control) instead "
                        "of a tor of haomad's own. Passed on to the keeper."));
    const QCommandLineOption logLevelOption(
        QStringList{QStringLiteral("log-level")},
        QStringLiteral("debug, info, warn or error. Passed on to the keeper, which passes it on to "
                        "haomad and haoma."),
        QStringLiteral("level"));
    const QCommandLineOption callStatsOption(
        QStringList{QStringLiteral("call-stats")},
        QStringLiteral("write 1 s call-media summaries to haomad-media.log and haoma-media.log (off by "
                        "default). Passed on to the keeper, which passes it on to haomad and haoma."));
    const QCommandLineOption logFileOption(
        QStringList{QStringLiteral("log-file")},
        QStringLiteral("\"-\" is standard error, else a file path (0600). The keeper logs to "
                        "haoma-keeper.log beside it, or to standard error with \"-\"."),
        QStringLiteral("path"));
    const QCommandLineOption logFormatOption(
        QStringList{QStringLiteral("log-format")},
        QStringLiteral("text (one key=value line per event) or json (one json object per line, the same "
                        "keys). Passed on to the keeper."),
        QStringLiteral("format"));
    const QCommandLineOption idleTimeoutOption(
        QStringList{QStringLiteral("idle-timeout-seconds")},
        QStringLiteral("the idle timeout of this run, in place of the vault's; 0 = the vault's. "
                        "Not passed on to the keeper."),
        QStringLiteral("seconds"), QStringLiteral("0"));
    const QCommandLineOption versionOption(QStringList{QStringLiteral("version")},
                                           QStringLiteral("Prints the version and exits."));
    const QCommandLineOption helpOption(QStringList{QStringLiteral("h"), QStringLiteral("help")},
                                        QStringLiteral("Shows this help and exits."));

    parser.addOption(cfgDirOption);
    parser.addOption(keeperBinOption);
    parser.addOption(haomadBinOption);
    parser.addOption(haomaBinOption);
    parser.addOption(vaultBinOption);
    parser.addOption(torBinOption);
    parser.addOption(systemTorOption);
    parser.addOption(logLevelOption);
    parser.addOption(callStatsOption);
    parser.addOption(logFileOption);
    parser.addOption(logFormatOption);
    parser.addOption(idleTimeoutOption);
    parser.addOption(versionOption);
    parser.addOption(helpOption);

    ParsedCommandLine result;
    if (!parser.parse(arguments)) {
        result.run = false;
        result.exitCode = 2;
        result.output = Prefixed(parser.errorText()) + parser.helpText();
        return result;
    }

    if (parser.isSet(helpOption)) {
        result.run = false;
        result.exitCode = 0;
        result.output = parser.helpText();
        return result;
    }

    if (parser.isSet(versionOption)) {
        result.run = false;
        result.exitCode = 0;
        result.output = QStringLiteral("haoma-notes ") + version + QLatin1Char('\n');
        return result;
    }

    if (!parser.positionalArguments().isEmpty()) {
        result.run = false;
        result.exitCode = 2;
        result.output =
            Prefixed(QStringLiteral("unexpected argument: ") + parser.positionalArguments().constFirst()) +
            parser.helpText();
        return result;
    }

    CommandLine line;
    line.cfgDir = parser.value(cfgDirOption);
    line.keeperBin = parser.value(keeperBinOption);
    line.haomadBin = parser.value(haomadBinOption);
    line.haomaBin = parser.value(haomaBinOption);
    line.vaultBin = parser.value(vaultBinOption);
    line.torBin = parser.value(torBinOption);
    line.systemTor = parser.isSet(systemTorOption);

    if (parser.isSet(torBinOption) && line.systemTor) {
        result.run = false;
        result.exitCode = 2;
        result.output = Prefixed(QStringLiteral(
            "--tor-bin names the tor haomad starts; --system-tor uses a tor that is already running. "
            "Pass one or the other"));
        return result;
    }

    if (!ParseLevel(parser.value(logLevelOption), line.logLevel)) {
        result.run = false;
        result.exitCode = 2;
        result.output = Prefixed(QStringLiteral("invalid --log-level: ") + parser.value(logLevelOption)) +
                         parser.helpText();
        return result;
    }
    line.logLevelSet = parser.isSet(logLevelOption);
    line.callStats = parser.isSet(callStatsOption);

    if (!ParseFormat(parser.value(logFormatOption), line.logFormat)) {
        result.run = false;
        result.exitCode = 2;
        result.output = Prefixed(QStringLiteral("invalid --log-format: ") + parser.value(logFormatOption)) +
                         parser.helpText();
        return result;
    }

    line.logFile = parser.value(logFileOption);

    bool isNumber = false;
    line.idleTimeoutSeconds = parser.value(idleTimeoutOption).toInt(&isNumber);
    if (!isNumber || line.idleTimeoutSeconds < 0) {
        result.run = false;
        result.exitCode = 2;
        result.output = Prefixed(QStringLiteral("invalid --idle-timeout-seconds: ") +
                                 parser.value(idleTimeoutOption)) +
                         parser.helpText();
        return result;
    }

    result.line = line;
    return result;
}

QString KeeperProgram(const CommandLine& line, const QString& appDir) {
    if (!line.keeperBin.isEmpty()) {
        return line.keeperBin;
    }
    return appDir + QStringLiteral("/haoma-keeper");
}

QString KeeperLogFile(const QString& appLog, bool appLogOpened) {
    if (appLog == QLatin1StringView("-") || !appLogOpened) {
        return QStringLiteral("-");
    }
    return QFileInfo(appLog).absolutePath() + QStringLiteral("/haoma-keeper.log");
}

QStringList KeeperArguments(const CommandLine& line, log::Level level, const QString& keeperLogFile) {
    QStringList args;
    if (!line.cfgDir.isEmpty()) {
        args << QStringLiteral("--cfg-dir") << line.cfgDir;
    }
    if (!line.haomadBin.isEmpty()) {
        args << QStringLiteral("--haomad-bin") << line.haomadBin;
    }
    if (!line.haomaBin.isEmpty()) {
        args << QStringLiteral("--haoma-bin") << line.haomaBin;
    }
    if (!line.vaultBin.isEmpty()) {
        args << QStringLiteral("--haoma-vault-bin") << line.vaultBin;
    }
    if (!line.torBin.isEmpty()) {
        args << QStringLiteral("--tor-bin") << line.torBin;
    }
    if (line.systemTor) {
        args << QStringLiteral("--system-tor");
    }
    args << QStringLiteral("--log-level") << QString(LevelFlagWord(level));
    if (line.callStats) {
        args << QStringLiteral("--call-stats");
    }
    args << QStringLiteral("--log-format") << QString(FormatFlagWord(line.logFormat));
    args << QStringLiteral("--log-file") << keeperLogFile;
    return args;
}

}  
