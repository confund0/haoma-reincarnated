
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include "src/app/browser.h"

namespace haoma::desktop {

TorBrowser FindTorBrowser() {
    const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QString program = QDir(desktop).filePath(QStringLiteral("Tor Browser/Browser/firefox.exe"));
    if (QFileInfo(program).isFile()) {
        return {QDir::toNativeSeparators(program), {}};
    }
    return {};
}

}  
