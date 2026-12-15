
#include "src/core/inherited.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QSet>

#include <algorithm>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/invitations.h"

namespace haoma::desktop::inherited {
namespace {

Q_LOGGING_CATEGORY(lcInherited, "haoma.inherited")

namespace wire = haoma::wire;

constexpr QLatin1StringView kNoAnswer{"no_answer"};

struct Outcome {
    PairState state = PairState::None;
    QStringList lines;
    qint64 expiresAt = 0;
};

template <typename T>
bool Set(T& field, T value) {
    if (field == value) {
        return false;
    }
    field = std::move(value);
    return true;
}

bool Has(const QString& norm, const char* token) { return norm.contains(QLatin1StringView(token)); }

int Distinct(const QStringList& queue) { return static_cast<int>(QSet<QString>(queue.cbegin(), queue.cend()).size()); }

const InheritedContact* Find(const InheritedPairing& pairing, const QString& fingerprint) {
    const auto found = std::ranges::find(pairing.rows, fingerprint, &InheritedContact::fingerprint);
    return found == pairing.rows.cend() ? nullptr : &*found;
}

QString PairingStarted(int n) { return QStringLiteral("pairing with %1 contact(s), one at a time…").arg(n); }
QString PairingHeld(int n) {
    return QStringLiteral("pairing held — %1 contact(s) still to offer. The run starts again when the daemon is back.")
        .arg(n);
}
QString PairingResumed(int n) { return QStringLiteral("pairing resumed — %1 contact(s) left to offer").arg(n); }
QString PairingStopped(int n) {
    return QStringLiteral(
               "pairing stopped — %1 contact(s) dropped from the run. Any invitation already sent still stands.")
        .arg(n);
}
QString WaitingForLostOffer(const QString& name) {
    return QStringLiteral(
               "the next offer waits — no answer came back for %1. It goes when that invitation shows here, or when "
               "five minutes have passed since it was sent.")
        .arg(name);
}

QList<InheritedContact> RowsOf(const QJsonObject& body) {
    QList<InheritedContact> rows;
    const QJsonArray contacts = body.value(QLatin1StringView("contacts")).toArray();
    rows.reserve(contacts.size());
    for (const QJsonValue& value : contacts) {
        const QJsonObject entry = value.toObject();
        rows.append({
            .fingerprint = entry.value(QLatin1StringView("fingerprint")).toString(),
            .nick = entry.value(QLatin1StringView("nick")).toString(),
            .alias = entry.value(QLatin1StringView("alias")).toString(),
            .label = entry.value(QLatin1StringView("label")).toString(),
            .devices = entry.value(QLatin1StringView("devices")).toInt(),
            .paired = entry.value(QLatin1StringView("paired")).toInt(),
            .offers = entry.value(QLatin1StringView("offers")).toInt(),
            .open = entry.value(QLatin1StringView("open")).toInt(),
            .waiting = entry.value(QLatin1StringView("waiting")).toBool(),
            .invited = entry.value(QLatin1StringView("invited")).toBool(),
        });
    }
    return rows;
}

void WithContacts(InheritedPairing& pairing, QList<InheritedContact> rows, bool linked) {
    QSet<QString> held;
    QSet<QString> invited;
    for (const InheritedContact& row : rows) {
        held.insert(row.fingerprint);
        if (row.invited) {
            invited.insert(row.fingerprint);
        }
    }
    QStringList keptQueue;
    if (linked) {
        for (const QString& fingerprint : std::as_const(pairing.queue)) {
            if (held.contains(fingerprint) && !invited.contains(fingerprint)) {
                keptQueue.append(fingerprint);
            }
        }
    }
    QSet<QString> dropped;
    QSet<QString> droppedByUnlink;
    for (const QString& fingerprint : std::as_const(pairing.queue)) {
        if (!keptQueue.contains(fingerprint) && pairing.states.value(fingerprint) == PairState::Waiting) {
            dropped.insert(fingerprint);
        }
        if (!linked && held.contains(fingerprint)) {
            droppedByUnlink.insert(fingerprint);
        }
    }
    const auto gone = [&](const QString& fingerprint) {
        return !held.contains(fingerprint) || dropped.contains(fingerprint);
    };
    pairing.rows = std::move(rows);
    pairing.linked = linked;
    pairing.listFailure.clear();
    pairing.states.removeIf([&](const auto& item) { return gone(item.key()); });
    pairing.details.removeIf([&](const auto& item) { return gone(item.key()); });
    pairing.outcomeListSeq.removeIf([&](const auto& item) { return gone(item.key()); });
    pairing.offeredUntil.removeIf([&](const auto& item) { return gone(item.key()); });
    if (pairing.lostOffer && !held.contains(pairing.lostOffer->fingerprint)) {
        pairing.lostOffer.reset();
    }
    pairing.queue = keptQueue;
    pairing.openOnly.removeIf([&](const QString& fingerprint) { return !keptQueue.contains(fingerprint); });
    if (!droppedByUnlink.isEmpty()) {
        pairing.note = PairingStopped(static_cast<int>(droppedByUnlink.size()));
    }
}

struct EnqueueArgs {
    bool anyway = false;
    bool byOpen = false;
    bool openOnly = false;
};
int Enqueue(InheritedPairing& pairing, const QStringList& want, EnqueueArgs args) {
    int joined = 0;
    for (const QString& fingerprint : want) {
        const InheritedContact* entry = Find(pairing, fingerprint);
        if (entry == nullptr || entry->invited || (entry->waiting && !args.anyway)) {
            continue;
        }
        const PairState state = pairing.states.value(fingerprint);
        if (state == PairState::Waiting || state == PairState::Offering || pairing.queue.contains(fingerprint)) {
            continue;
        }
        int copies = 0;
        if (args.byOpen) {
            copies = std::max(entry->open, 1);
        } else if (state == PairState::Offered || state == PairState::Unknown) {
            copies = 1;
        } else {
            copies = std::max(entry->offers, 1);
        }
        pairing.states.insert(fingerprint, PairState::Waiting);
        pairing.details.remove(fingerprint);
        for (int copy = 0; copy < copies; ++copy) {
            pairing.queue.append(fingerprint);
        }
        if (args.openOnly) {
            pairing.openOnly.insert(fingerprint);
        } else {
            pairing.openOnly.remove(fingerprint);
        }
        ++joined;
    }
    return joined;
}

int RequeueOffered(InheritedPairing& pairing, qint64 now) {
    if (!pairing.linked) {
        return 0;
    }
    QStringList want;
    for (const InheritedContact& row : std::as_const(pairing.rows)) {
        const PairState state = StateOf(pairing, row.fingerprint, now);
        if (pairing.offeredThisSession.contains(row.fingerprint) && row.open > 0 &&
            (state == PairState::None || state == PairState::Offered)) {
            want.append(row.fingerprint);
        }
    }
    if (want.isEmpty()) {
        return 0;
    }
    return Enqueue(pairing, want, {.byOpen = true, .openOnly = true});
}

int Stopped(InheritedPairing& pairing) {
    const QSet<QString> dropped(pairing.queue.cbegin(), pairing.queue.cend());
    for (const QString& fingerprint : dropped) {
        if (pairing.states.value(fingerprint) == PairState::Waiting) {
            pairing.states.remove(fingerprint);
            pairing.details.remove(fingerprint);
        }
        pairing.offeredThisSession.remove(fingerprint);
        pairing.openOnly.remove(fingerprint);
    }
    pairing.queue.clear();
    return static_cast<int>(dropped.size());
}

bool Reading(const Store& store) {
    const InheritedPairing& pairing = store.contacts.inherited;
    return !store.settings.welcomed || !pairing.read.id.isEmpty() || pairing.wantRequeueRead ||
           store.invites.startupRead;
}

bool Next(Store& store, qint64 now, bool tick = false) {
    InheritedPairing& pairing = store.contacts.inherited;
    if (!pairing.offer.id.isEmpty() || pairing.wantOffer) {
        return false;
    }
    const bool connected = store.session.haomaConnected;
    bool changed = false;
    if (!pairing.running) {
        if (pairing.queue.isEmpty() || !connected || Reading(store)) {
            return false;
        }
        pairing.running = true;
        pairing.note = PairingResumed(Distinct(pairing.queue));
        qCDebug(lcInherited) << "pairing run resumed:" << Distinct(pairing.queue) << "left";
        changed = true;
    }
    if (pairing.queue.isEmpty()) {
        qCDebug(lcInherited) << "pairing run finished";
        changed = Set(pairing.running, false) || changed;
        return Set(pairing.note, QString()) || changed;
    }
    if (!connected) {
        qCDebug(lcInherited) << "pairing run held:" << Distinct(pairing.queue) << "waiting";
        changed = Set(pairing.running, false) || changed;
        return Set(pairing.note, PairingHeld(Distinct(pairing.queue))) || changed;
    }
    if (Reading(store)) {
        return changed;
    }
    if (pairing.lostOffer && now < pairing.lostOffer->sentAt + kOfferTimeout) {
        const InheritedContact* lost = Find(pairing, pairing.lostOffer->fingerprint);
        const QString name = lost == nullptr ? ShortFingerprint(pairing.lostOffer->fingerprint) : Name(*lost);
        changed = Set(pairing.note, WaitingForLostOffer(name)) || changed;
        if (tick && store.invites.read.id.isEmpty() && !pairing.wantInvitations) {
            pairing.wantInvitations = true;
            changed = true;
        }
        return changed;
    }
    const QString fingerprint = pairing.queue.takeFirst();
    const bool openOnly = pairing.openOnly.contains(fingerprint);
    if (!pairing.queue.contains(fingerprint)) {
        pairing.openOnly.remove(fingerprint);
    }
    pairing.lostOffer.reset();
    pairing.states.insert(fingerprint, PairState::Offering);
    pairing.details.remove(fingerprint);
    pairing.offeredThisSession.insert(fingerprint);
    pairing.wantOffer = PairingTurn{.fingerprint = fingerprint, .openOnly = openOnly};
    qCDebug(lcInherited) << "pairing offer wanted, open_only" << openOnly << "," << pairing.queue.size()
                         << "queued after it";
    return true;
}

Outcome OutcomeOfCode(const QString& code) {
    const QString norm = NormalisedCode(code);
    if (Has(norm, "no_answer")) {
        return {.state = PairState::Unknown, .lines = ExplainOffer(code).Lines()};
    }
    if (Has(norm, "encode_frame")) {
        return {.state = PairState::Offered, .lines = {OfferedUnreadable()}};
    }
    if (Has(norm, "nothing_open")) {
        return {.state = PairState::Offered, .lines = {}};
    }
    return {.state = PairState::Failed, .lines = ExplainOffer(code).Lines()};
}

Outcome OutcomeOfOffered(const QJsonObject& body) {
    if (body.isEmpty()) {
        return {.state = PairState::Offered, .lines = {OfferedUnreadable()}};
    }
    const int siblings = body.value(QLatin1StringView("siblings")).toInt();
    return {.state = PairState::Offered,
            .lines = {QStringLiteral("handed to %1 of your devices to pass on").arg(siblings)},
            .expiresAt = body.value(QLatin1StringView("expires_at")).toInteger()};
}

bool EndOffer(Store& store, const Outcome& outcome, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    const QString fingerprint = pairing.offerTurn.fingerprint;
    const bool pushedDuring = pairing.pushedDuringOffer.remove(fingerprint);
    if (Find(pairing, fingerprint) != nullptr) {
        pairing.states.insert(fingerprint, outcome.state);
        pairing.details.insert(fingerprint, outcome.lines);
        pairing.outcomeListSeq.insert(fingerprint, store.invites.listSeq);
        if (outcome.expiresAt > 0) {
            pairing.offeredUntil.insert(fingerprint, outcome.expiresAt);
        } else {
            pairing.offeredUntil.remove(fingerprint);
        }
        if (outcome.state == PairState::Unknown) {
            pairing.lostOffer = LostOffer{
                .fingerprint = fingerprint, .sentAt = pairing.offer.sentAt, .sentListSeq = pairing.offerListSeq};
        } else {
            pairing.lostOffer.reset();
        }
    }
    qCDebug(lcInherited) << "pairing offer" << pairing.offer.id << "ended:" << StateWords(outcome.state);
    pairing.offer = {};
    pairing.offerTurn = {};
    if (store.session.haomaConnected) {
        pairing.wantInvitations = true;
        pairing.wantRequeueRead = pushedDuring;
    }
    Next(store, now);
    return true;
}

void Apply(Store& store, const QJsonObject& body, bool requeue, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    QList<InheritedContact> rows = RowsOf(body);
    qCDebug(lcInherited) << "inherited contacts:" << rows.size() << "row(s), linked"
                         << body.value(QLatin1StringView("linked")).toBool();
    WithContacts(pairing, std::move(rows), body.value(QLatin1StringView("linked")).toBool());
    if (requeue) {
        const int joined = RequeueOffered(pairing, now);
        if (joined > 0) {
            qCDebug(lcInherited) << "pairing run queued again after a new list: joined" << joined;
            pairing.running = true;
            pairing.note = PairingStarted(joined);
        }
    }
    Next(store, now);
}

bool ListEnded(Store& store, const QString& code, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    qCDebug(lcInherited) << "inherited contacts" << pairing.read.id << "not read:" << NormalisedCode(code);
    pairing.read = {};
    pairing.readRequeue = false;
    pairing.listFailure = ExplainList(code).Lines();
    Next(store, now);
    return true;
}

bool InvitationsEnded(Store& store, const std::optional<QString>& code, qint64 now) {
    qCDebug(lcInherited) << "invitations" << store.invites.read.id << "not read";
    if (code) {
        invitations::ListFailed(store.invites.offered, *code);
    }
    store.invites.read = {};
    store.invites.startupRead = false;
    Next(store, now);
    return true;
}

bool SyncWords(LinkedDevicesPart& devices, const QString& words) {
    devices.syncWords = words;
    ++devices.syncWordsCount;
    return true;
}

QString SyncRefusalWords(const QString& code) {
    const Refusal refusal = ExplainSync(code);
    if (refusal.worded) {
        return refusal.headline;
    }
    const QString norm = NormalisedCode(code);
    return norm.isEmpty() ? refusal.headline + QStringLiteral(" The daemon gave no reason.")
                          : QStringLiteral("Sync refused: %1").arg(norm);
}

bool SyncEnded(Store& store, const QString& code) {
    LinkedDevicesPart& devices = store.linkedDevices;
    qCDebug(lcInherited) << "devicesync" << devices.sync.id << "refused:" << NormalisedCode(code);
    devices.sync = {};
    return SyncWords(devices, SyncRefusalWords(code));
}

}  

QString NormalisedCode(const QString& code) {
    return code.trimmed().toLower().replace(QLatin1Char('-'), QLatin1Char('_'));
}

QString OfferedUnreadable() {
    return QStringLiteral(
        "the daemon's answer could not be read, so this device cannot say how many of your devices took it");
}

bool ShowPart(const InheritedPairing& pairing) { return pairing.linked || !pairing.listFailure.isEmpty(); }

PairState StateOf(const InheritedPairing& pairing, const QString& fingerprint, qint64 now) {
    const bool standing = pairing.standingOut.value(fingerprint) > now;
    const auto own = pairing.states.constFind(fingerprint);
    if (own == pairing.states.cend()) {
        return standing ? PairState::Offered : PairState::None;
    }
    const auto outcome = pairing.outcomeListSeq.constFind(fingerprint);
    const bool listIsNewer = outcome != pairing.outcomeListSeq.cend() && pairing.appliedListSeq > *outcome;
    switch (*own) {
        case PairState::Unknown:
            return standing ? PairState::Offered : PairState::Unknown;
        case PairState::Offered: {
            if (listIsNewer) {
                return standing ? PairState::Offered : PairState::None;
            }
            const auto until = pairing.offeredUntil.constFind(fingerprint);
            if (until != pairing.offeredUntil.cend() && *until <= now) {
                return PairState::None;
            }
            return PairState::Offered;
        }
        case PairState::Failed:
            return standing && listIsNewer ? PairState::Offered : PairState::Failed;
        case PairState::None:
        case PairState::Waiting:
        case PairState::Offering:
            break;
    }
    return *own;
}

QStringList DetailsOf(const InheritedPairing& pairing, const QString& fingerprint, qint64 now) {
    const auto own = pairing.states.constFind(fingerprint);
    const PairState shown = StateOf(pairing, fingerprint, now);
    if (own == pairing.states.cend() || *own != shown) {
        return {};
    }
    return pairing.details.value(fingerprint);
}

QString StateWords(PairState state) {
    switch (state) {
        case PairState::Waiting:
            return QStringLiteral("waiting");
        case PairState::Offering:
            return QStringLiteral("Preparing the invitation. Keep this device on.");
        case PairState::Offered:
            return QStringLiteral("invitation sent");
        case PairState::Failed:
            return QStringLiteral("it did not go out");
        case PairState::Unknown:
            return QStringLiteral("no answer came back");
        case PairState::None:
            break;
    }
    return {};
}

QString ShortFingerprint(const QString& fingerprint) {
    constexpr qsizetype kWhole = 10;
    constexpr qsizetype kShort = 8;
    return fingerprint.size() <= kWhole ? fingerprint : fingerprint.left(kShort) + QStringLiteral("…");
}

QString Name(const InheritedContact& contact) {
    return contact.label.isEmpty() ? ShortFingerprint(contact.fingerprint) : contact.label;
}

QString InfoLine(const InheritedContact& contact) {
    if (contact.invited) {
        return QStringLiteral("accept %1's invitation").arg(Name(contact));
    }
    if (contact.waiting) {
        return QStringLiteral("waiting for %1's device to offer").arg(Name(contact));
    }
    if (contact.paired > 0 && contact.devices > 0) {
        return QStringLiteral("%1 of %2 devices").arg(contact.paired).arg(contact.devices);
    }
    return {};
}

QString RetireQuestion(PairState state) {
    if (state == PairState::Offered) {
        return QStringLiteral("This retires the invitation that stands. Offer a new one?");
    }
    if (state == PairState::Unknown) {
        return QStringLiteral("An invitation may stand, and a new one retires it. Offer a new one?");
    }
    return {};
}

namespace {
bool LeftAlone(PairState state) {
    return state == PairState::Waiting || state == PairState::Offering || state == PairState::Offered ||
           state == PairState::Unknown;
}
}  

QStringList PairAllCandidates(const InheritedPairing& pairing, qint64 now) {
    QStringList candidates;
    for (const InheritedContact& row : pairing.rows) {
        if (!row.waiting && !row.invited && !LeftAlone(StateOf(pairing, row.fingerprint, now))) {
            candidates.append(row.fingerprint);
        }
    }
    return candidates;
}

int LeftAloneByPairAll(const InheritedPairing& pairing, qint64 now) {
    return static_cast<int>(std::ranges::count_if(pairing.rows, [&](const InheritedContact& row) {
        return !row.waiting && !row.invited && LeftAlone(StateOf(pairing, row.fingerprint, now));
    }));
}

QString PairAllText(int candidates, int leftAlone) {
    QStringList paragraphs;
    if (candidates == 0) {
        paragraphs.append(leftAlone > 0
                              ? QStringLiteral("every contact here is already in the run — %1 of them").arg(leftAlone)
                              : QStringLiteral("there is nobody here to pair with"));
    } else {
        paragraphs.append(QStringLiteral("Contacts: %1").arg(candidates));
        paragraphs.append(QStringLiteral("one invitation for each of their devices this device is missing, one at a "
                                         "time. Each one mints an onion."));
        if (leftAlone > 0) {
            paragraphs.append(QStringLiteral("leaving %1 contact(s) alone — an invitation is already out for them, and "
                                             "a second one would retire it")
                                  .arg(leftAlone));
        }
    }
    return paragraphs.join(QStringLiteral("\n\n"));
}

bool Queued(const InheritedPairing& pairing) { return !pairing.queue.isEmpty(); }

bool Pair(Store& store, const QString& fingerprint, bool anyway, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    const int joined = Enqueue(pairing, {fingerprint}, {.anyway = anyway});
    pairing.note = joined > 0 ? PairingStarted(joined) : QStringLiteral("those contacts are already in the pairing run");
    pairing.running = pairing.running || joined > 0;
    qCDebug(lcInherited) << "pair: joined" << joined << ", anyway" << anyway;
    Next(store, now);
    return true;
}

bool PairAll(Store& store, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    const int joined = Enqueue(pairing, PairAllCandidates(pairing, now), {});
    pairing.note = joined > 0 ? PairingStarted(joined) : QStringLiteral("those contacts are already in the pairing run");
    pairing.running = pairing.running || joined > 0;
    qCDebug(lcInherited) << "pair all: joined" << joined;
    Next(store, now);
    return true;
}

bool Stop(Store& store) {
    InheritedPairing& pairing = store.contacts.inherited;
    const int dropped = Stopped(pairing);
    pairing.note = dropped > 0 ? PairingStopped(dropped) : QStringLiteral("no contact is waiting to be offered");
    qCDebug(lcInherited) << "pairing run stopped: dropped" << dropped;
    return true;
}

bool ReadAgain(Store& store) {
    if (!store.session.haomaConnected) {
        return Set(store.contacts.inherited.note,
                   QStringLiteral("The daemon is not reachable. Read again when it is back."));
    }
    return false;
}

bool SyncPressed(Store& store, bool full) {
    LinkedDevicesPart& devices = store.linkedDevices;
    if (!devices.sync.id.isEmpty() || devices.wantSync) {
        return false;
    }
    if (!store.session.haomaConnected) {
        return SyncWords(devices, QStringLiteral("Not connected to the daemon. Sync again when it is back."));
    }
    devices.wantSync = full;
    return true;
}

bool TakeWelcome(Store& store) { return Set(store.invites.startupRead, true); }

std::optional<QJsonObject> OfferRequest(const Store& store) {
    const std::optional<PairingTurn>& turn = store.contacts.inherited.wantOffer;
    if (!turn) {
        return std::nullopt;
    }
    QJsonObject payload{{QLatin1StringView("fingerprint"), turn->fingerprint}, {QLatin1StringView("force"), true}};
    if (turn->openOnly) {
        payload.insert(QLatin1StringView("open_only"), true);
    }
    return payload;
}

bool InvitationsWanted(const Store& store) { return store.contacts.inherited.wantInvitations; }

bool RequeueReadWanted(const Store& store) { return store.contacts.inherited.wantRequeueRead; }

std::optional<QJsonObject> SyncRequest(const Store& store) {
    if (!store.linkedDevices.wantSync) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("full"), *store.linkedDevices.wantSync}};
}

bool OfferSent(Store& store, const QString& requestId, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    if (!pairing.wantOffer) {
        return false;
    }
    pairing.offerTurn = *pairing.wantOffer;
    pairing.wantOffer.reset();
    pairing.offer = {.id = requestId, .sentAt = now};
    pairing.offerListSeq = store.invites.listSeq;
    qCDebug(lcInherited) << "invitation_offer" << requestId << "out";
    if (requestId.isEmpty()) {
        return EndOffer(store, OutcomeOfCode(kNoAnswer), now);
    }
    return true;
}

bool ReadSent(Store& store, const QString& requestId, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    const bool requeue = pairing.wantRequeueRead;
    pairing.wantRequeueRead = false;
    if (requestId.isEmpty()) {
        return ListEnded(store, kNoAnswer, now);
    }
    pairing.readRequeue = requeue || (!pairing.read.id.isEmpty() && pairing.readRequeue);
    pairing.read = {.id = requestId, .sentAt = now};
    return true;
}

bool InvitationsSent(Store& store, const QString& requestId, qint64 now) {
    store.contacts.inherited.wantInvitations = false;
    if (requestId.isEmpty()) {
        const std::optional<QString> code =
            store.session.haomaConnected ? std::optional<QString>(kNoAnswer) : std::nullopt;
        return InvitationsEnded(store, code, now);
    }
    ++store.invites.listSeq;
    store.invites.read = {.id = requestId, .sentAt = now};
    return true;
}

bool SyncSent(Store& store, const QString& requestId, qint64 now) {
    LinkedDevicesPart& devices = store.linkedDevices;
    if (!devices.wantSync) {
        return false;
    }
    devices.syncFull = *devices.wantSync;
    devices.wantSync.reset();
    devices.sync = {.id = requestId, .sentAt = now};
    if (requestId.isEmpty()) {
        return SyncEnded(store, kNoAnswer);
    }
    return true;
}

bool Written(Store& store, std::string_view request, const QString& requestId, qint64 now) {
    if (request == wire::kInvitationOffer) {
        return OfferSent(store, requestId, now);
    }
    if (request == wire::kListInheritedContacts) {
        return ReadSent(store, requestId, now);
    }
    if (request == wire::kInvitationsList) {
        return InvitationsSent(store, requestId, now);
    }
    if (request == wire::kDeviceSync) {
        return SyncSent(store, requestId, now);
    }
    return false;
}

bool Unwanted(const Store& store, std::string_view request) {
    return (request == wire::kInvitationOffer && !store.contacts.inherited.wantOffer) ||
           (request == wire::kDeviceSync && !store.linkedDevices.wantSync);
}

bool TakeList(Store& store, const QString& requestId, const QJsonObject& body, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    if (requestId.isEmpty() || requestId != pairing.read.id) {
        qCDebug(lcInherited) << "inherited contacts answer" << requestId << "dropped: overtaken";
        return false;
    }
    const bool requeue = pairing.readRequeue;
    pairing.read = {};
    pairing.readRequeue = false;
    Apply(store, body, requeue, now);
    return true;
}

bool TakeOffered(Store& store, const QString& requestId, const QJsonObject& body, qint64 now) {
    if (requestId.isEmpty() || requestId != store.contacts.inherited.offer.id) {
        qCDebug(lcInherited) << "invitation_offered" << requestId << "dropped: no offer waits on it";
        return false;
    }
    return EndOffer(store, OutcomeOfOffered(body), now);
}

bool TakeInvitations(Store& store, const QString& requestId, const QJsonObject& body, qint64 now) {
    InvitesPart& invites = store.invites;
    if (requestId.isEmpty() || requestId != invites.read.id) {
        qCDebug(lcInherited) << "invitations answer" << requestId << "dropped: overtaken";
        return false;
    }
    const quint64 generation = invites.listSeq;
    invites.read = {};
    invites.startupRead = false;
    QHash<QString, qint64> standing;
    const QJsonArray entries = body.value(QLatin1StringView("invitations")).toArray();
    invitations::TakeRows(invites.offered, entries);
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        const QString fingerprint = entry.value(QLatin1StringView("fingerprint")).toString();
        const qint64 expiresAt = entry.value(QLatin1StringView("expires_at")).toInteger();
        if (entry.value(QLatin1StringView("direction")).toString() != QLatin1StringView("out") ||
            fingerprint.isEmpty() || entry.value(QLatin1StringView("state")).toString() != QLatin1StringView("live") ||
            expiresAt <= 0) {
            continue;
        }
        standing.insert(fingerprint, std::max(standing.value(fingerprint), expiresAt));
    }
    InheritedPairing& pairing = store.contacts.inherited;
    pairing.appliedListSeq = std::max(pairing.appliedListSeq, generation);
    if (pairing.lostOffer && generation > pairing.lostOffer->sentListSeq &&
        standing.value(pairing.lostOffer->fingerprint) > now) {
        pairing.lostOffer.reset();
    }
    pairing.standingOut = std::move(standing);
    qCDebug(lcInherited) << "invitations:" << entries.size() << "row(s)," << pairing.standingOut.size()
                         << "from this device";
    Next(store, now);
    return true;
}

bool TakeSyncSent(Store& store, const QString& requestId, const QJsonObject& body, qint64 now) {
    LinkedDevicesPart& devices = store.linkedDevices;
    if (requestId.isEmpty() || requestId != devices.sync.id) {
        return false;
    }
    devices.sync = {};
    const QJsonValue siblings = body.value(QLatin1StringView("siblings"));
    bool started = true;
    QString words;
    if (siblings.isUndefined() || !siblings.isDouble()) {
        words = QStringLiteral("Sync requested, but the answer could not be read");
    } else if (siblings.toInt() == 0) {
        words = QStringLiteral("No linked device to sync with");
        started = false;
    } else if (body.value(QLatin1StringView("already_running")).toBool()) {
        words = QStringLiteral("A sync is already running");
        started = false;
    } else {
        words = devices.syncFull ? QStringLiteral("Requested FULL sync") : QStringLiteral("Requested sync");
    }
    if (started) {
        devices.syncWait = SyncWait{.full = devices.syncFull, .sentAt = now};
    }
    qCDebug(lcInherited) << "devicesync" << requestId << "answered, started" << started;
    return SyncWords(devices, words);
}

bool Refused(Store& store, const ErrorAnswer& answer, qint64 now) {
    const QString& id = answer.requestId;
    if (id.isEmpty()) {
        return false;
    }
    if (id == store.contacts.inherited.offer.id) {
        return EndOffer(store, OutcomeOfCode(answer.code), now);
    }
    if (id == store.contacts.inherited.read.id) {
        return ListEnded(store, answer.code, now);
    }
    if (id == store.invites.read.id) {
        return InvitationsEnded(store, answer.code, now);
    }
    if (id == store.linkedDevices.sync.id) {
        return SyncEnded(store, answer.code);
    }
    return false;
}

bool TakePush(Store& store, const QJsonObject& body, qint64 now) {
    InheritedPairing& pairing = store.contacts.inherited;
    pairing.read = {};
    pairing.readRequeue = false;
    if (!pairing.offer.id.isEmpty()) {
        pairing.pushedDuringOffer.insert(pairing.offerTurn.fingerprint);
    }
    Apply(store, body, true, now);
    return true;
}

bool TakeSyncFinished(Store& store, const QJsonObject& body, qint64 now) {
    LinkedDevicesPart& devices = store.linkedDevices;
    if (!devices.syncWait) {
        qCDebug(lcInherited) << "devicesync.finished: no sync of this device waits";
        return false;
    }
    const SyncWait wait = *devices.syncWait;
    devices.syncWait.reset();
    if (now - wait.sentAt > kSyncFinishWait) {
        qCDebug(lcInherited) << "devicesync.finished: the wait is over" << kSyncFinishWait << "s old";
        return true;
    }
    return SyncWords(devices, FinishedWords(body));
}

bool Tick(Store& store, qint64 now) {
    bool changed = false;
    const InheritedPairing& pairing = store.contacts.inherited;
    if (!pairing.offer.id.isEmpty() && now - pairing.offer.sentAt >= kOfferTimeout) {
        changed = EndOffer(store, OutcomeOfCode(kNoAnswer), now) || changed;
    }
    if (!pairing.read.id.isEmpty() && now - pairing.read.sentAt >= kListTimeout) {
        changed = ListEnded(store, kNoAnswer, now) || changed;
    }
    if (!store.invites.read.id.isEmpty() && now - store.invites.read.sentAt >= kListTimeout) {
        changed = InvitationsEnded(store, QString(kNoAnswer), now) || changed;
    }
    const LinkedDevicesPart& devices = store.linkedDevices;
    if (!devices.sync.id.isEmpty() && now - devices.sync.sentAt >= kSyncTimeout) {
        changed = SyncEnded(store, kNoAnswer) || changed;
    }
    return Next(store, now, true) || changed;
}

bool TakeConnectionLost(Store& store, qint64 now) {
    bool changed = false;
    InheritedPairing& pairing = store.contacts.inherited;
    changed = Set(pairing.wantInvitations, false) || changed;
    changed = Set(pairing.wantRequeueRead, false) || changed;
    if (store.linkedDevices.wantSync) {
        store.linkedDevices.wantSync.reset();
        changed = true;
    }
    if (pairing.wantOffer) {
        const PairingTurn turn = *pairing.wantOffer;
        pairing.wantOffer.reset();
        pairing.queue.prepend(turn.fingerprint);
        if (turn.openOnly) {
            pairing.openOnly.insert(turn.fingerprint);
        }
        pairing.states.insert(turn.fingerprint, PairState::Waiting);
        changed = true;
    }
    if (!pairing.offer.id.isEmpty()) {
        changed = EndOffer(store, OutcomeOfCode(kNoAnswer), now) || changed;
    }
    if (!pairing.read.id.isEmpty()) {
        changed = ListEnded(store, kNoAnswer, now) || changed;
    }
    if (!store.invites.read.id.isEmpty() || store.invites.startupRead) {
        const std::optional<QString> code =
            store.invites.read.id.isEmpty() ? std::nullopt : std::optional<QString>(kNoAnswer);
        changed = InvitationsEnded(store, code, now) || changed;
    }
    if (!store.linkedDevices.sync.id.isEmpty()) {
        changed = SyncEnded(store, kNoAnswer) || changed;
    }
    return Next(store, now) || changed;
}

bool TakeLock(Store& store) {
    if (!store.linkedDevices.syncWait) {
        return false;
    }
    store.linkedDevices.syncWait.reset();
    return true;
}

}  
