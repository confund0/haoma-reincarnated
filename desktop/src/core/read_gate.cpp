
#include "src/core/read_gate.h"

#include <QLoggingCategory>

namespace haoma::desktop::read_gate {
namespace {

Q_LOGGING_CATEGORY(lcReadGate, "haoma.readgate")

template <typename T>
bool Set(T& field, const T& value) {
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

bool ChatInView(const Store& store) {
    return store.lock.windowActive && store.lock.screen == screens::Screen::Messenger &&
           !store.timeline.openChat.isEmpty() && store.timeline.gate.chatTabShown;
}

}  

bool Holds(const Store& store) { return ChatInView(store) && store.timeline.gate.atBottom; }

ClientFocus Wanted(const Store& store) {
    if (!ChatInView(store)) {
        return {};
    }
    const bool marked = store.session.gateSent.heldChat == store.timeline.openChat;
    return {store.timeline.openChat, store.timeline.gate.atBottom && marked ? 0 : 1};
}

void Follow(Store& store, bool marks) {
    GateSent& gate = store.session.gateSent;
    gate.markAsk.reset();
    if (!store.session.haomaConnected) {
        gate.heldChat.clear();
        qCDebug(lcReadGate) << "haoma not connected; nothing asked";
        return;
    }
    const QString held = Holds(store) ? store.timeline.openChat : QString();
    if (!held.isEmpty() && held != gate.heldChat) {
        if (!marks) {
            qCDebug(lcReadGate) << "chat" << held << ": gate open on a row with no mark_read; not marked yet";
            return;
        }
        gate.markAsk = held;
        qCDebug(lcReadGate) << "chat" << held << ": gate open; mark read";
    } else if (held.isEmpty() && !gate.heldChat.isEmpty()) {
        qCDebug(lcReadGate) << "chat" << gate.heldChat << ": gate closed";
    }
    gate.heldChat = held;
}

void FocusSent(Store& store) { store.session.gateSent.focus = Wanted(store); }

void MarkSent(Store& store) { store.session.gateSent.markAsk.reset(); }

bool TakeWindowActive(Store& store, bool active) {
    qCDebug(lcReadGate) << "window" << (active ? "active" : "inactive");
    return Set(store.lock.windowActive, active);
}

bool TakeChatTab(Store& store, bool chatTab) {
    if (store.lock.screen != screens::Screen::Messenger) {
        qCDebug(lcReadGate) << "chat tab: no messenger shown; a dropped page's report; dropped";
        return false;
    }
    qCDebug(lcReadGate) << "chat tab" << (chatTab ? "shown" : "hidden");
    return Set(store.timeline.gate.chatTabShown, chatTab);
}

bool TakeBottom(Store& store, const QString& chatId, bool atBottom) {
    if (store.lock.screen != screens::Screen::Messenger) {
        qCDebug(lcReadGate) << "chat" << chatId << ": no messenger shown; dropped";
        return false;
    }
    if (chatId.isEmpty() || chatId != store.timeline.openChat) {
        qCDebug(lcReadGate) << "chat" << chatId << ": view not of the open chat; dropped";
        return false;
    }
    qCDebug(lcReadGate) << "chat" << chatId << ": view" << (atBottom ? "at the bottom" : "up");
    return Set(store.timeline.gate.atBottom, atBottom);
}

bool LeaveBottom(Store& store) { return Set(store.timeline.gate.atBottom, false); }

bool LeaveMessenger(Store& store) {
    bool changed = Set(store.timeline.gate.atBottom, false);
    changed = Set(store.timeline.gate.chatTabShown, true) || changed;
    return changed;
}

bool ConnectionLost(Store& store) {
    GateSent& gate = store.session.gateSent;
    const bool changed = gate.focus.has_value() || !gate.heldChat.isEmpty();
    gate.focus.reset();
    gate.heldChat.clear();
    gate.markAsk.reset();
    return changed;
}

}  
