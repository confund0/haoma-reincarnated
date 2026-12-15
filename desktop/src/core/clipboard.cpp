
#include "src/core/clipboard.h"

#include <QLatin1StringView>
#include <QLoggingCategory>

#include "src/core/events_map.h"

namespace haoma::desktop::clipboard {
namespace {

Q_LOGGING_CATEGORY(lcClipboard, "haoma.clipboard")

bool Unlocked(const Store& store) {
    return store.lock.mode == QLatin1StringView(keeper::kModeUnlocked.data(),
                                                static_cast<qsizetype>(keeper::kModeUnlocked.size()));
}

void Clears(Store& store) {
    store.clipboard.text.clear();
    store.clipboard.html.clear();
    store.clipboard.image = QImage();
    ++store.clipboard.clears;
}

bool Held(const Store& store) { return !store.clipboard.text.isEmpty() || !store.clipboard.image.isNull(); }

}  

bool Take(Store& store, const Copy& copy) {
    if (!Unlocked(store)) {
        qCDebug(lcClipboard) << "decided: copy while not unlocked; dropped";
        return false;
    }
    if (copy.text.isEmpty() && copy.image.isNull()) {
        qCDebug(lcClipboard) << "decided: copy with no text and no picture; dropped";
        return false;
    }
    store.clipboard.text = copy.text;
    store.clipboard.html = copy.html;
    store.clipboard.image = copy.image;
    ++store.clipboard.copies;
    const char* form = copy.html.isEmpty() ? "as text" : "as text and html";
    if (!copy.image.isNull()) {
        form = "as a picture";
    }
    qCDebug(lcClipboard) << "decided: copy" << store.clipboard.copies << "goes on the clipboard" << form;
    return true;
}

bool TimerRan(Store& store) {
    if (!Held(store)) {
        qCDebug(lcClipboard) << "decided: clipboard_timer with no copy out; nothing to clear";
        return false;
    }
    Clears(store);
    qCDebug(lcClipboard) << "decided: the copy is cleared after its time; clear" << store.clipboard.clears;
    return true;
}

bool TakeLock(Store& store) {
    if (!Held(store)) {
        return false;
    }
    Clears(store);
    qCDebug(lcClipboard) << "decided: the copy is cleared at a lock; clear" << store.clipboard.clears;
    return true;
}

}  
