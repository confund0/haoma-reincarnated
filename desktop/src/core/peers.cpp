
#include "src/core/peers.h"

#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <utility>

namespace haoma::desktop::peers {
namespace {

Q_LOGGING_CATEGORY(lcPeers, "haoma.peers")

QString Text(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toString(); }

qint64 Number(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toInteger(); }

bool Flag(const QJsonObject& obj, QLatin1StringView key) { return obj.value(key).toBool(); }

PeerEntry* Held(Store& store, const QString& peerId) {
    const auto found = std::ranges::find(store.contacts.rows, peerId, &PeerEntry::id);
    return found == store.contacts.rows.end() ? nullptr : &*found;
}

template <typename T>
bool Set(T& field, const T& value) {
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

}  

PeerEntry EntryFromJson(const QJsonObject& peer) {
    PeerEntry row;
    row.id = Text(peer, QLatin1StringView("id"));
    row.chatId = Text(peer, QLatin1StringView("chat_id"));
    row.nick = Text(peer, QLatin1StringView("nick"));
    row.alias = Text(peer, QLatin1StringView("alias"));
    row.label = Text(peer, QLatin1StringView("label"));
    row.lastActiveAt = Number(peer, QLatin1StringView("last_active_at"));
    row.lastPassiveAt = Number(peer, QLatin1StringView("last_passive_at"));
    row.retiredAt = Number(peer, QLatin1StringView("retired_at"));
    row.accepting = Flag(peer, QLatin1StringView("accepting"));
    row.sending = Flag(peer, QLatin1StringView("sending"));
    row.chatty = Text(peer, QLatin1StringView("chatty"));
    row.effective = Text(peer, QLatin1StringView("effective"));
    row.sibling = Flag(peer, QLatin1StringView("sibling"));
    row.unreachable = Flag(peer, QLatin1StringView("unreachable"));
    row.verified = Flag(peer, QLatin1StringView("verified"));
    row.blocked = Flag(peer, QLatin1StringView("blocked"));
    row.fingerprint = Text(peer, QLatin1StringView("fingerprint"));
    return row;
}

bool TakeList(Store& store, const QJsonArray& peers) {
    QList<PeerEntry> rows;
    rows.reserve(peers.size());
    for (const QJsonValue& value : peers) {
        PeerEntry row = EntryFromJson(value.toObject());
        if (row.id.isEmpty()) {
            qCDebug(lcPeers) << "listed peer with no id; dropped";
            continue;
        }
        if (std::ranges::find(rows, row.id, &PeerEntry::id) != rows.end()) {
            qCDebug(lcPeers) << "peer" << row.id << ": listed twice; the first kept";
            continue;
        }
        rows.append(std::move(row));
    }
    qCDebug(lcPeers) << "peers listed:" << rows.size();
    return Set(store.contacts.rows, rows);
}

bool TakeUpdated(Store& store, const QJsonObject& peer) {
    PeerEntry row = EntryFromJson(peer);
    if (row.id.isEmpty()) {
        qCDebug(lcPeers) << "updated peer with no id; dropped";
        return false;
    }
    if (PeerEntry* held = Held(store, row.id)) {
        const bool changed = Set(*held, row);
        qCDebug(lcPeers) << "peer" << row.id << ":" << (changed ? "updated" : "no change");
        return changed;
    }
    qCDebug(lcPeers) << "peer" << row.id << ": added";
    store.contacts.rows.append(std::move(row));
    return true;
}

bool Delete(Store& store, const QString& peerId) {
    const bool removed = store.contacts.rows.removeIf([&](const PeerEntry& row) { return row.id == peerId; }) > 0;
    qCDebug(lcPeers) << "peer" << peerId << ":" << (removed ? "deleted" : "not held");
    return removed;
}

bool TakePresence(Store& store, const QJsonObject& body) {
    const QString peerId = Text(body, QLatin1StringView("peer_id"));
    PeerEntry* held = Held(store, peerId);
    if (held == nullptr) {
        qCDebug(lcPeers) << "presence of peer" << peerId << ": not held; dropped";
        return false;
    }
    bool changed = Set(held->accepting, Flag(body, QLatin1StringView("accepting")));
    changed = Set(held->sending, Flag(body, QLatin1StringView("sending"))) || changed;
    changed = Set(held->chatty, Text(body, QLatin1StringView("chatty"))) || changed;
    return Set(held->effective, Text(body, QLatin1StringView("effective"))) || changed;
}

bool TakeLastSeen(Store& store, const QJsonObject& body) {
    const QString peerId = Text(body, QLatin1StringView("peer_id"));
    PeerEntry* held = Held(store, peerId);
    if (held == nullptr) {
        qCDebug(lcPeers) << "last seen of peer" << peerId << ": not held; dropped";
        return false;
    }
    bool changed = Set(held->lastActiveAt, Number(body, QLatin1StringView("last_active_at")));
    return Set(held->lastPassiveAt, Number(body, QLatin1StringView("last_passive_at"))) || changed;
}

bool TakeLock(Store& store, bool haomaStops) {
    if (!haomaStops || store.contacts == ContactsPart{}) {
        return false;
    }
    qCDebug(lcPeers) << "peers dropped at a lock that stops haoma";
    store.contacts = ContactsPart{};
    return true;
}

const PeerEntry* Find(const Store& store, const QString& peerId) {
    const auto found = std::ranges::find(store.contacts.rows, peerId, &PeerEntry::id);
    return peerId.isEmpty() || found == store.contacts.rows.end() ? nullptr : &*found;
}

}  
