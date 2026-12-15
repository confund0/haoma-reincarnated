
#include <QFileInfo>

#include "src/app/browser.h"

namespace haoma::desktop {

TorBrowser FindTorBrowser() {
    const QString app = QStringLiteral("/Applications/Tor Browser.app");
    if (QFileInfo(app).isDir()) {
        return {QStringLiteral("/usr/bin/open"), {QStringLiteral("-a"), app}};
    }
    return {};
}

}  
