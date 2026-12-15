
#include "src/core/links.h"

#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include "src/core/events_map.h"
#include "src/core/styling.h"

namespace haoma::desktop::links {
namespace {

Q_LOGGING_CATEGORY(lcLinks, "haoma.links")

bool Unlocked(const Store& store) {
    return store.lock.mode == QLatin1StringView(keeper::kModeUnlocked.data(),
                                                static_cast<qsizetype>(keeper::kModeUnlocked.size()));
}

bool ForceChooser(const Store& store) {
    const QJsonValue value = store.settings.vaultFields.value(kForceChooserField);
    return !value.isBool() || value.toBool();
}

const char* NameOf(Browser browser) {
    switch (browser) {
        case Browser::TorFirst:
            return "Tor Browser when installed";
        case Browser::Tor:
            return "Tor Browser";
        case Browser::Default:
            return "the default browser";
    }
    return "?";
}

void Opens(Store& store, const QString& url, Browser browser) {
    store.links.opened = url;
    store.links.browser = browser;
    ++store.links.opens;
    qCDebug(lcLinks) << "decided: link opens in" << NameOf(browser) << "; open" << store.links.opens;
}

}  

bool Click(Store& store, const QString& url) {
    if (!Unlocked(store)) {
        qCDebug(lcLinks) << "decided: click_link while not unlocked; dropped";
        return false;
    }
    if (!styling::IsLink(url)) {
        qCDebug(lcLinks) << "decided: click_link with no http or https link; dropped";
        return false;
    }
    if (!store.links.asked.isEmpty()) {
        qCDebug(lcLinks) << "decided: click_link while the link dialog shows; dropped";
        return false;
    }
    if (ForceChooser(store)) {
        store.links.asked = url;
        qCDebug(lcLinks) << "decided: click_link asks in the link dialog";
        return true;
    }
    Opens(store, url, Browser::TorFirst);
    return true;
}

bool Open(Store& store, const QString& url, Browser browser) {
    if (!Unlocked(store)) {
        qCDebug(lcLinks) << "decided: open_link while not unlocked; dropped";
        return false;
    }
    if (store.links.asked.isEmpty() || url != store.links.asked) {
        qCDebug(lcLinks) << "decided: open_link for no link the dialog asks about; dropped";
        return false;
    }
    store.links.asked.clear();
    Opens(store, url, browser);
    return true;
}

bool CloseDialog(Store& store, const QString& url) {
    if (store.links.asked.isEmpty() || url != store.links.asked) {
        qCDebug(lcLinks) << "decided: close_link_dialog for no link the dialog asks about; dropped";
        return false;
    }
    store.links.asked.clear();
    qCDebug(lcLinks) << "decided: the link dialog closes";
    return true;
}

bool TakeLock(Store& store) {
    if (store.links.asked.isEmpty() && store.links.opened.isEmpty()) {
        return false;
    }
    store.links.asked.clear();
    store.links.opened.clear();
    qCDebug(lcLinks) << "decided: the link dialog closes and the last link is forgotten at a lock";
    return true;
}

bool LeaveMessenger(Store& store) {
    if (store.links.asked.isEmpty()) {
        return false;
    }
    store.links.asked.clear();
    qCDebug(lcLinks) << "decided: the link dialog closes with the messenger page";
    return true;
}

}  
