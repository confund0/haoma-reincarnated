
#include <QApplication>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QStandardPaths>

#include <cstdio>
#include <cstdlib>

#include "src/app/app.h"
#include "src/app/command_line.h"
#include "src/app/keeper_link.h"
#include "src/app/local_settings.h"
#include "src/app/log.h"
#include "src/app/single_instance.h"
#include "src/ui/messenger/paste_dir.h"
#include "src/ui/theme/style.h"

namespace {

Q_LOGGING_CATEGORY(lcMain, "haoma.app")

namespace desktop = haoma::desktop;

}  

int main(int argc, char* argv[]) {
    QApplication qapp(argc, argv);
    QApplication::setApplicationName(QStringLiteral("haoma-notes"));
    QApplication::setApplicationDisplayName(QStringLiteral("Notes"));
    QApplication::setApplicationVersion(QStringLiteral(HAOMA_NOTES_VERSION));
    QApplication::setOrganizationName(QString());
    QApplication::setOrganizationDomain(QString());

    const desktop::ParsedCommandLine parsed =
        desktop::ParseCommandLine(QCoreApplication::arguments(), QStringLiteral(HAOMA_NOTES_VERSION));
    if (!parsed.run) {
        std::FILE* out = parsed.exitCode == 0 ? stdout : stderr;
        static_cast<void>(std::fputs(parsed.output.toLocal8Bit().constData(), out));
        return parsed.exitCode;
    }
    const desktop::CommandLine& line = parsed.line;

    QApplication::setStyle(desktop::theme::NewStyle(&qapp));

    const desktop::Paths paths = desktop::Paths::Standard();
    desktop::log::Options options;
    options.path = paths.logFile;
    if (!line.logFile.isEmpty()) {
        options.path = line.logFile == QLatin1StringView("-") ? line.logFile
                                                              : QFileInfo(line.logFile).absoluteFilePath();
    }
    if (line.logLevelSet) {
        options.level = line.logLevel;
    } else {
        options.level = desktop::LocalSettings(paths.settingsFile).DebugLog() ? desktop::log::Level::Debug
                                                                               : desktop::log::Level::Warn;
    }
    options.format = line.logFormat;
#ifndef NDEBUG
    options.alsoStderr = true;
#endif
    const bool logOpened = desktop::log::Install(options);

    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    desktop::SingleInstance instance({.dir = runtimeDir, .name = desktop::InstanceName(paths.dataDir)});
    if (runtimeDir.isEmpty()) {
        qCDebug(lcMain) << "no runtime dir; a second launch cannot reach this client";
    } else {
        switch (instance.Start(qgetenv("XDG_ACTIVATION_TOKEN"))) {
            case desktop::SingleInstance::Role::First:
                break;
            case desktop::SingleInstance::Role::Second:
                static_cast<void>(std::fputs("Notes is already running; its window was asked to show.\n", stderr));
                desktop::log::Uninstall();
                return 0;
            case desktop::SingleInstance::Role::Failed:
                static_cast<void>(
                    std::fputs("Notes is still running or still closing; start it again later.\n", stderr));
                desktop::log::Uninstall();
                return 1;
        }
    }
    desktop::paste_dir::Init(desktop::InstanceName(paths.dataDir));

    desktop::KeeperLink::Options keeper;
    keeper.program = desktop::KeeperProgram(line, QCoreApplication::applicationDirPath());
    const QString keeperLog = desktop::KeeperLogFile(options.path, logOpened);
    keeper.arguments = desktop::KeeperArguments(line, options.level, keeperLog);
    keeper.forwardStderr = keeperLog == QLatin1StringView("-");

    desktop::App app(qapp, paths, keeper);
    app.SetBinaries(desktop::binaries::Files(
        line, {.appFile = QCoreApplication::applicationFilePath(), .keeperProgram = keeper.program}));
    if (line.idleTimeoutSeconds > 0) {
        app.OverrideIdleTimeout(std::chrono::seconds(line.idleTimeoutSeconds));
    }
    QObject::connect(&instance, &desktop::SingleInstance::ShowAsked, &instance,
                     [&app](const QByteArray& token) { app.ShowAsked(token); });
    app.SetQuitHooks(
        {.started = [&instance] { instance.StopListening(); }, .done = [] { QCoreApplication::exit(0); }});
    app.Start();
    const int code = QApplication::exec();
    if (!app.End().notesStopped) {
        qCDebug(lcMain) << "the disk side still works past its cap; the process ends without waiting";
        desktop::log::Uninstall();
        std::_Exit(code);
    }
    desktop::log::Uninstall();
    return code;
}
