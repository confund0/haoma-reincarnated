
#pragma once

#include <QString>
#include <QStringList>

#include "src/app/log.h"

namespace haoma::desktop {

struct CommandLine {
    QString cfgDir{};
    QString keeperBin{};
    QString haomadBin{};
    QString haomaBin{};
    QString vaultBin{};
    QString torBin{};
    bool systemTor = false;
    bool logLevelSet = false;
    log::Level logLevel = log::Level::Warn;
    bool callStats = false;
    QString logFile{};
    log::Format logFormat = log::Format::Text;
    int idleTimeoutSeconds = 0;
};

struct ParsedCommandLine {
    bool run = true;
    int exitCode = 0;
    QString output{};
    CommandLine line{};
};

[[nodiscard]] ParsedCommandLine ParseCommandLine(const QStringList& arguments, const QString& version);

[[nodiscard]] QString KeeperProgram(const CommandLine& line, const QString& appDir);

[[nodiscard]] QString KeeperLogFile(const QString& appLog, bool appLogOpened);

[[nodiscard]] QStringList KeeperArguments(const CommandLine& line, log::Level level,
                                          const QString& keeperLogFile);

}  
