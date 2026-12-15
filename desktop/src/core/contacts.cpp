
#include "src/core/contacts.h"

#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>
#include <array>
#include <iterator>

#include "src/core/chat_list.h"
#include "src/core/chats.h"
#include "src/core/events_map.h"
#include "src/core/peers.h"
#include "src/core/read_gate.h"

namespace haoma::desktop::contacts {
namespace {

Q_LOGGING_CATEGORY(lcContacts, "haoma.contacts")

namespace wire = haoma::wire;

constexpr QLatin1StringView kPeerIdKey{"peer_id"};

constexpr qsizetype kShortIdChars = 8;
constexpr qsizetype kGroupChars = 6;

constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 60 * kMinute;
constexpr qint64 kDay = 24 * kHour;
constexpr qint64 kMonth = 30 * kDay;
constexpr qint64 kYear = 365 * kDay;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString PeerIdOf(const QJsonObject& args) { return args.value(kPeerIdKey).toString(); }

const PeerEntry* Live(const Store& store, const QString& peerId) {
    const PeerEntry* peer = peers::Find(store, peerId);
    return peer == nullptr || Retired(*peer) ? nullptr : peer;
}

bool DropRefusal(ContactsPart& contacts, const QString& peerId, const QString& request) {
    return contacts.refusals.removeIf([&](const ContactRefusal& refusal) {
        return refusal.peerId == peerId && refusal.request == request;
    }) > 0;
}

void AddRefusal(ContactsPart& contacts, const ContactAsk& ask, const QString& code) {
    DropRefusal(contacts, ask.peerId, ask.request);
    contacts.refusals.append(ContactRefusal{.peerId = ask.peerId, .request = ask.request, .reason = Reason(code)});
}

}  

QList<PeerEntry> ToDraw(const QList<PeerEntry>& peers) {
    QList<PeerEntry> rows;
    std::ranges::copy_if(peers, std::back_inserter(rows), [](const PeerEntry& peer) { return !peer.sibling; });
    return rows;
}

bool Retired(const PeerEntry& peer) { return peer.retiredAt != 0; }

bool Unnamed(const PeerEntry& peer) { return peer.alias.isEmpty() && peer.nick.isEmpty(); }

QString ShortId(const QString& id) { return id.left(kShortIdChars); }

QString Label(const PeerEntry& peer) {
    if (!peer.label.isEmpty()) {
        return peer.label;
    }
    if (!peer.alias.isEmpty()) {
        return peer.alias;
    }
    return peer.nick.isEmpty() ? ShortId(peer.id) : peer.nick;
}

QString Name(const PeerEntry& peer) {
    return Retired(peer) ? Label(peer) + QStringLiteral(" (retired)") : Label(peer);
}

Tone NameTone(const PeerEntry& peer, bool fresh) {
    if (Retired(peer)) {
        return Tone::Retired;
    }
    if (peer.unreachable) {
        return Tone::Unreachable;
    }
    const chatlist::Chatty chatty = chatlist::ChattyOf(peer.chatty);
    if (chatty == chatlist::Chatty::Busy) {
        return Tone::Busy;
    }
    if (fresh) {
        return Tone::Fresh;
    }
    switch (chatty) {
        case chatlist::Chatty::Busy:
            return Tone::Busy;
        case chatlist::Chatty::Available:
            return Tone::Available;
        case chatlist::Chatty::Away:
            return Tone::Away;
        case chatlist::Chatty::None:
            break;
    }
    return Unnamed(peer) ? Tone::Unnamed : Tone::Plain;
}

QString Ago(qint64 now, qint64 ts) {
    if (ts <= 0) {
        return QStringLiteral("—");
    }
    const qint64 gap = now - ts;
    if (gap < kMinute) {
        return QStringLiteral("now");
    }
    if (gap < kHour) {
        return QStringLiteral("%1min").arg(gap / kMinute);
    }
    if (gap < kDay) {
        return QStringLiteral("%1h").arg(gap / kHour);
    }
    if (gap < kMonth) {
        return QStringLiteral("%1d%2h").arg(gap / kDay).arg((gap % kDay) / kHour);
    }
    if (gap < kYear) {
        return QStringLiteral("%1m%2d").arg(gap / kMonth).arg((gap % kMonth) / kDay);
    }
    return QStringLiteral("%1y%2m").arg(gap / kYear).arg((gap % kYear) / kMonth);
}

QString SeenLine(const PeerEntry& peer, qint64 now) {
    if (Retired(peer)) {
        return QStringLiteral("retired");
    }
    if (peer.lastActiveAt == 0 && peer.lastPassiveAt == 0) {
        return {};
    }
    return QStringLiteral("act:%1 · psv:%2").arg(Ago(now, peer.lastActiveAt), Ago(now, peer.lastPassiveAt));
}

QString WarningFor(const PeerEntry& peer) {
    return peer.unreachable && !Retired(peer) ? QString::fromUtf8(kUnreachableWarning) : QString();
}

QString Grouped(const QString& hex) {
    QStringList groups;
    for (qsizetype at = 0; at < hex.size(); at += kGroupChars) {
        groups.append(hex.mid(at, kGroupChars));
    }
    return groups.join(QLatin1Char(' '));
}

QString FingerprintText(const ContactFingerprint& fingerprint) {
    switch (fingerprint.state) {
        case ContactFingerprint::State::None:
        case ContactFingerprint::State::Loading:
            return QStringLiteral("(loading…)");
        case ContactFingerprint::State::Unavailable:
            return QStringLiteral("(unavailable)");
        case ContactFingerprint::State::Ready:
            break;
    }
    return fingerprint.hex.isEmpty() ? QStringLiteral("(no session yet — exchange a message first)")
                                     : Grouped(fingerprint.hex);
}

bool FingerprintShown(const ContactFingerprint& fingerprint) {
    return fingerprint.state == ContactFingerprint::State::Ready && !fingerprint.hex.isEmpty();
}

const ChatEntry* ChatOf(const Store& store, const QString& peerId) {
    if (peerId.isEmpty()) {
        return nullptr;
    }
    const PeerEntry* peer = peers::Find(store, peerId);
    if (peer != nullptr && !peer->chatId.isEmpty()) {
        const auto own = std::ranges::find(store.chats.rows, peer->chatId, &ChatEntry::chatId);
        if (own != store.chats.rows.end()) {
            return &*own;
        }
    }
    const auto found = std::ranges::find_if(store.chats.rows, [&](const ChatEntry& chat) {
        return chat.kind == ChatKind::Direct && chat.peerId == peerId;
    });
    return found == store.chats.rows.end() ? nullptr : &*found;
}

bool OpenChat(Store& store, const QString& peerId) {
    if (Live(store, peerId) == nullptr) {
        qCDebug(lcContacts) << "open chat of peer" << peerId << ": not held or retired; nothing";
        return false;
    }
    ContactsPart& contacts = store.contacts;
    const bool wasOpening = !contacts.opening.isEmpty();
    contacts.opening.clear();
    contacts.openingId.clear();
    if (const ChatEntry* chat = ChatOf(store, peerId)) {
        qCDebug(lcContacts) << "open chat of peer" << peerId << ": chat" << chat->chatId << "held; opened";
        const QString chatId = chat->chatId;
        const bool changed = chats::Select(store, chatId);
        return read_gate::LeaveBottom(store) || changed || wasOpening;
    }
    if (!store.session.haomaConnected) {
        qCDebug(lcContacts) << "open chat of peer" << peerId << ": no chat held and haoma not connected; nothing";
        return wasOpening;
    }
    qCDebug(lcContacts) << "open chat of peer" << peerId << ": no chat held; ensure_chat";
    contacts.opening = peerId;
    return true;
}

void EnsureSent(Store& store, const QString& requestId) {
    store.contacts.openingId = requestId;
    if (requestId.isEmpty()) {
        store.contacts.opening.clear();
    }
}

bool TakeEnsured(Store& store, const QString& requestId, const QJsonObject& body) {
    const QJsonObject chat = body.value(QLatin1StringView("chat")).toObject();
    const QString chatId = chat.value(QLatin1StringView("chat_id")).toString();
    if (chatId.isEmpty()) {
        qCDebug(lcContacts) << "chat_ensured" << requestId << "with no chat id; dropped";
        return EnsureRefused(store, requestId);
    }
    bool changed = chats::TakeUpdated(store, chat);
    ContactsPart& contacts = store.contacts;
    if (requestId.isEmpty() || requestId != contacts.openingId) {
        qCDebug(lcContacts) << "chat_ensured" << requestId << ": chat" << chatId << "taken; no open waits on it";
        return changed;
    }
    contacts.opening.clear();
    contacts.openingId.clear();
    qCDebug(lcContacts) << "chat_ensured" << requestId << ": chat" << chatId << "opened";
    chats::Select(store, chatId);
    read_gate::LeaveBottom(store);
    return true;
}

bool EnsureRefused(Store& store, const QString& requestId) {
    ContactsPart& contacts = store.contacts;
    if (requestId.isEmpty() || requestId != contacts.openingId) {
        return false;
    }
    qCDebug(lcContacts) << "ensure_chat" << requestId << "of peer" << contacts.opening << "refused; no chat opens";
    contacts.opening.clear();
    contacts.openingId.clear();
    return true;
}

bool ForgetOpening(Store& store) {
    ContactsPart& contacts = store.contacts;
    if (contacts.opening.isEmpty()) {
        return false;
    }
    qCDebug(lcContacts) << "open chat of peer" << contacts.opening << "forgotten: another chat chosen";
    contacts.opening.clear();
    contacts.openingId.clear();
    return true;
}

bool OpenPage(Store& store, const QString& peerId) {
    if (peers::Find(store, peerId) == nullptr) {
        qCDebug(lcContacts) << "page of peer" << peerId << ": not held; nothing";
        return false;
    }
    ContactsPart& contacts = store.contacts;
    const bool connected = store.session.haomaConnected;
    contacts.fingerprint = ContactFingerprint{
        .peerId = peerId,
        .state = connected ? ContactFingerprint::State::Loading : ContactFingerprint::State::Unavailable,
        .hex = {},
        .requestId = {}};
    contacts.refusals.removeIf([&](const ContactRefusal& refusal) { return refusal.peerId == peerId; });
    qCDebug(lcContacts) << "page of peer" << peerId << "opened;" << (connected ? "fingerprint asked" : "not connected");
    return true;
}

void FingerprintSent(Store& store, const QString& requestId) {
    ContactFingerprint& fingerprint = store.contacts.fingerprint;
    fingerprint.requestId = requestId;
    if (requestId.isEmpty()) {
        fingerprint.state = ContactFingerprint::State::Unavailable;
    }
}

bool TakeFingerprint(Store& store, const QString& requestId, const QJsonObject& body) {
    ContactFingerprint& fingerprint = store.contacts.fingerprint;
    if (requestId.isEmpty() || requestId != fingerprint.requestId ||
        fingerprint.state != ContactFingerprint::State::Loading || PeerIdOf(body) != fingerprint.peerId) {
        qCDebug(lcContacts) << "peer_fingerprint" << requestId << ": not the one asked; dropped";
        return false;
    }
    fingerprint.state = ContactFingerprint::State::Ready;
    fingerprint.hex = body.value(QLatin1StringView("fingerprint")).toString();
    qCDebug(lcContacts) << "fingerprint of peer" << fingerprint.peerId << (fingerprint.hex.isEmpty() ? "empty" : "taken");
    return true;
}

bool FingerprintRefused(Store& store, const QString& requestId) {
    ContactFingerprint& fingerprint = store.contacts.fingerprint;
    if (requestId.isEmpty() || requestId != fingerprint.requestId ||
        fingerprint.state != ContactFingerprint::State::Loading) {
        return false;
    }
    qCDebug(lcContacts) << "fingerprint of peer" << fingerprint.peerId << "refused";
    fingerprint.state = ContactFingerprint::State::Unavailable;
    return true;
}

bool Sent(Store& store, std::string_view request, const QString& requestId, const QJsonObject& payload) {
    if (request != wire::kSetAlias && request != wire::kSetPeerVerified) {
        return false;
    }
    ContactsPart& contacts = store.contacts;
    const ContactAsk ask{.requestId = requestId,
                         .peerId = PeerIdOf(payload),
                         .request = Word(request),
                         .verified = payload.value(QLatin1StringView("verified")).toBool()};
    if (requestId.isEmpty()) {
        qCDebug(lcContacts).noquote() << Word(request) << "of peer" << ask.peerId << "not sent";
        AddRefusal(contacts, ask, Word(kNotSent));
        return true;
    }
    qCDebug(lcContacts).noquote() << Word(request) << requestId << "of peer" << ask.peerId << "out";
    DropRefusal(contacts, ask.peerId, ask.request);
    contacts.asks.append(ask);
    return true;
}

bool TakeAnswer(Store& store, const QString& requestId, const QJsonObject& body) {
    ContactsPart& contacts = store.contacts;
    bool changed = false;
    const auto found = std::ranges::find(contacts.asks, requestId, &ContactAsk::requestId);
    if (!requestId.isEmpty() && found != contacts.asks.end()) {
        const ContactAsk ask = *found;
        contacts.asks.erase(found);
        DropRefusal(contacts, ask.peerId, ask.request);
        changed = true;
    }
    return peers::TakeUpdated(store, body.value(QLatin1StringView("peer")).toObject()) || changed;
}

bool Refused(Store& store, const QString& requestId, const QString& code) {
    ContactsPart& contacts = store.contacts;
    const auto found = std::ranges::find(contacts.asks, requestId, &ContactAsk::requestId);
    if (requestId.isEmpty() || found == contacts.asks.end()) {
        return false;
    }
    const ContactAsk ask = *found;
    contacts.asks.erase(found);
    qCDebug(lcContacts).noquote() << ask.request << requestId << "of peer" << ask.peerId << "refused:" << code;
    AddRefusal(contacts, ask, code);
    return true;
}

bool ForgetPeer(Store& store, const QString& peerId) {
    ContactsPart& contacts = store.contacts;
    bool changed = false;
    if (!peerId.isEmpty() && contacts.fingerprint.peerId == peerId) {
        contacts.fingerprint = ContactFingerprint{};
        changed = true;
    }
    if (!peerId.isEmpty() && contacts.opening == peerId) {
        contacts.opening.clear();
        contacts.openingId.clear();
        changed = true;
    }
    changed = contacts.asks.removeIf([&](const ContactAsk& ask) { return ask.peerId == peerId; }) > 0 || changed;
    changed = contacts.refusals.removeIf([&](const ContactRefusal& refusal) { return refusal.peerId == peerId; }) > 0 ||
              changed;
    if (changed) {
        qCDebug(lcContacts) << "peer" << peerId << "deleted: its page's state goes";
    }
    return changed;
}

bool TakeConnectionLost(Store& store) {
    ContactsPart& contacts = store.contacts;
    bool changed = false;
    if (contacts.fingerprint.state == ContactFingerprint::State::Loading) {
        contacts.fingerprint.state = ContactFingerprint::State::Unavailable;
        changed = true;
    }
    if (!contacts.opening.isEmpty()) {
        contacts.opening.clear();
        contacts.openingId.clear();
        changed = true;
    }
    for (const ContactAsk& ask : std::as_const(contacts.asks)) {
        AddRefusal(contacts, ask, Word(kNoAnswer));
        changed = true;
    }
    contacts.asks.clear();
    if (changed) {
        qCDebug(lcContacts) << "connection lost: the contacts' requests out get no answer";
    }
    return changed;
}

QString Reason(const QString& code) {
    struct Sentence {
        std::string_view code;
        const char* text;
    };
    static constexpr auto kSentences = std::to_array<Sentence>({
        {kNoAnswer, "No answer came: it may not be saved. Try again."},
        {kNotSent, "Not saved: haoma is not connected."},
        {"store_read_failed", "Saved. The page shows it after the next change."},
    });
    const auto* found =
        std::ranges::find_if(kSentences, [&code](const Sentence& sentence) { return Word(sentence.code) == code; });
    return found == kSentences.end() ? QStringLiteral("Not saved. Try again.") : QString::fromUtf8(found->text);
}

std::optional<bool> VerifiedAsked(const Store& store, const QString& peerId) {
    const QList<ContactAsk>& asks = store.contacts.asks;
    const auto newest = std::find_if(asks.crbegin(), asks.crend(), [&](const ContactAsk& ask) {
        return ask.peerId == peerId && ask.request == Word(wire::kSetPeerVerified);
    });
    return newest == asks.crend() ? std::nullopt : std::optional<bool>(newest->verified);
}

QString RefusalOf(const Store& store, const QString& peerId, std::string_view request) {
    const auto found = std::ranges::find_if(store.contacts.refusals, [&](const ContactRefusal& refusal) {
        return refusal.peerId == peerId && refusal.request == Word(request);
    });
    return found == store.contacts.refusals.end() ? QString() : found->reason;
}

std::optional<QJsonObject> AliasRequest(const Store& store, const QJsonObject& args) {
    const QString peerId = PeerIdOf(args);
    if (Live(store, peerId) == nullptr) {
        qCDebug(lcContacts) << "alias of peer" << peerId << ": not held or retired; not sent";
        return std::nullopt;
    }
    return QJsonObject{{kPeerIdKey, peerId}, {QLatin1StringView("alias"), args.value(QLatin1StringView("alias")).toString()}};
}

std::optional<QJsonObject> VerifiedRequest(const Store& store, const QJsonObject& args) {
    const QString peerId = PeerIdOf(args);
    if (peers::Find(store, peerId) == nullptr) {
        qCDebug(lcContacts) << "verified of peer" << peerId << ": not held; not sent";
        return std::nullopt;
    }
    return QJsonObject{{kPeerIdKey, peerId},
                       {QLatin1StringView("verified"), args.value(QLatin1StringView("verified")).toBool()}};
}

std::optional<QJsonObject> PeerActionRequest(const Store& store, std::string_view action, const QJsonObject& args) {
    const QString peerId = PeerIdOf(args);
    const PeerEntry* peer = peers::Find(store, peerId);
    const bool retire = action == person_actions::kUnpair;
    if (peer == nullptr || (retire && Retired(*peer)) || (!retire && action != person_actions::kDeletePeer)) {
        qCDebug(lcContacts).noquote() << Word(action) << "of peer" << peerId << ": not held, or retired already; not sent";
        return std::nullopt;
    }
    return QJsonObject{{kPeerIdKey, peerId},
                       {QLatin1StringView("action"), retire ? QStringLiteral("retire") : QStringLiteral("delete")}};
}

}  
