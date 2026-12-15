
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStringList>

#include "src/app/browser.h"

namespace haoma::desktop {

TorBrowser FindTorBrowser() {
    const QString launcher = QStandardPaths::findExecutable(QStringLiteral("torbrowser-launcher"));
    if (!launcher.isEmpty()) {
        return {launcher, {}};
    }
    const QString home = QDir::homePath();
    const QStringList programs = {
        QStringLiteral("/var/lib/flatpak/exports/bin/org.torproject.torbrowser-launcher"),
        home + QStringLiteral("/.local/share/flatpak/exports/bin/org.torproject.torbrowser-launcher"),
        home + QStringLiteral("/tor-browser/Browser/start-tor-browser"),
    };
    for (const QString& program : programs) {
        const QFileInfo info(program);
        if (info.isFile() && info.isExecutable()) {
            return {program, {}};
        }
    }
    return {};
}

}  
