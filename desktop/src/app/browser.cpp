
#include "src/app/browser.h"

#include <QDesktopServices>
#include <QLoggingCategory>
#include <QProcess>
#include <QUrl>

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcBrowser, "haoma.links")

bool OpenInTorBrowser(const TorBrowser& tor, const QString& url) {
    QStringList arguments = tor.arguments;
    arguments.append(url);
    if (!QProcess::startDetached(tor.program, arguments)) {
        qCWarning(lcBrowser) << "Tor Browser did not start";
        return false;
    }
    qCDebug(lcBrowser) << "link handed to Tor Browser";
    return true;
}

bool OpenInDefault(const QString& url) {
    const QUrl link(url, QUrl::TolerantMode);
    if (!link.isValid() || !QDesktopServices::openUrl(link)) {
        qCWarning(lcBrowser) << "the default browser did not take the link";
        return false;
    }
    qCDebug(lcBrowser) << "link handed to the default browser";
    return true;
}

}  

bool OpenLink(const QString& url, Browser browser) {
    if (browser == Browser::Default) {
        return OpenInDefault(url);
    }
    const TorBrowser tor = FindTorBrowser();
    if (!tor.program.isEmpty()) {
        return OpenInTorBrowser(tor, url);
    }
    if (browser == Browser::Tor) {
        qCWarning(lcBrowser) << "Tor Browser asked and not found; the link is not opened";
        return false;
    }
    qCDebug(lcBrowser) << "decided: no Tor Browser; the default browser";
    return OpenInDefault(url);
}

}  
