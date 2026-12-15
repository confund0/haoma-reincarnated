
#include "src/core/invitations.h"

#include <QDateTime>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <iterator>
#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop::invitations {
namespace {

Q_LOGGING_CATEGORY(lcInvitations, "haoma.invitations")

namespace wire = haoma::wire;

constexpr QLatin1StringView kNoAnswer{"no_answer"};

bool Has(const QString& norm, const char* token) { return norm.contains(QLatin1StringView(token)); }

QString LineName(const OfferedInvitation& invitation) {
    return invitation.label.isEmpty() ? QStringLiteral("that contact") : invitation.label;
}

AcceptOutcome Failed(const QStringList& lines) { return {.ok = false, .lines = lines, .torSlow = false}; }

AcceptOutcome OutcomeOfCode(const QString& code) {
    return {.ok = false, .lines = ExplainAccept(code).Lines(), .torSlow = DialFailed(code)};
}

bool End(Store& store, AcceptOutcome outcome) {
    OfferedToMe& offered = store.invites.offered;
    offered.acceptingMsgId.clear();
    offered.acceptingName.clear();
    offered.wantAccept = false;
    offered.accept = {};
    qCDebug(lcInvitations) << "an accept ended: ok" << outcome.ok;
    offered.outcome = std::move(outcome);
    if (store.session.haomaConnected) {
        store.contacts.inherited.wantInvitations = true;
    }
    return true;
}

std::optional<AcceptOutcome> Unanswered(const OfferedToMe& offered) {
    if (!offered.accept.id.isEmpty()) {
        return OutcomeOfCode(kNoAnswer);
    }
    if (offered.wantAccept) {
        return Failed({QString::fromUtf8(kNotSent)});
    }
    return std::nullopt;
}

bool Nameless(const AcceptOutcome& outcome) {
    return outcome == OutcomeOfCode(kNoAnswer) || outcome == Failed({QString::fromUtf8(kNotSent)});
}

}  

bool Standing(const OfferedInvitation& invitation, qint64 now) {
    return invitation.state == QLatin1StringView("live") && invitation.expiresAt > 0 && now < invitation.expiresAt;
}

QList<OfferedInvitation> Acceptable(const OfferedToMe& offered, qint64 now) {
    QList<OfferedInvitation> rows;
    std::ranges::copy_if(offered.rows, std::back_inserter(rows),
                         [now](const OfferedInvitation& invitation) { return Standing(invitation, now); });
    return rows;
}

bool ShowSection(const OfferedToMe& offered, qint64 now) {
    return !Acceptable(offered, now).isEmpty() || !offered.listFailure.isEmpty() ||
           !offered.acceptingMsgId.isEmpty() || offered.outcome.has_value();
}

QString RowName(const OfferedInvitation& invitation) {
    return invitation.label.isEmpty() ? QString::fromUtf8(kUnnamedContact) : invitation.label;
}

QString OfferedLine(qint64 expiresAt) { return QStringLiteral("they offered · lapses %1").arg(Deadline(expiresAt)); }

QString Deadline(qint64 expiresAt) {
    if (expiresAt <= 0) {
        return QStringLiteral("not recorded");
    }
    return QDateTime::fromSecsSinceEpoch(expiresAt).toString(QStringLiteral("yyyy-MM-dd HH:mm t"));
}

QString AcceptingLine(const QString& name) {
    return QStringLiteral("accepting %1's invitation — dialling over Tor, this can take a while…").arg(name);
}

QString AskForAnother(const QString& name) {
    return QStringLiteral("ask %1 to offer another from the device that cannot reach you").arg(name);
}

bool DialFailed(const QString& code) { return Has(inherited::NormalisedCode(code), "rendezvous_unreachable"); }

inherited::Refusal ExplainAccept(const QString& code) {
    const QString norm = inherited::NormalisedCode(code);
    if (norm.isEmpty()) {
        return {.headline = QStringLiteral("The invitation was not accepted."),
                .guidance = {inherited::Unworded(norm)},
                .worded = false};
    }
    if (Has(norm, "no_answer")) {
        return {.headline = QStringLiteral("The accept had no answer."),
                .guidance = {QStringLiteral("No answer came back from the daemon. The invitation may already have "
                                            "been answered."),
                             QStringLiteral("If the pairing landed, the contact shows in this tab.")}};
    }
    if (Has(norm, "unknown_invitation")) {
        return {.headline = QStringLiteral("This device holds no invitation under that row."),
                .guidance = {QStringLiteral("The list here was out of date. It has been read again.")}};
    }
    if (Has(norm, "invitation_not_live")) {
        return {.headline = QStringLiteral("That invitation is no longer the one to answer."),
                .guidance = {QStringLiteral("A newer invitation from the same device retired it, it has already "
                                            "been answered, or an accept of it is still running.")}};
    }
    if (Has(norm, "invitation_lapsed")) {
        return {.headline = QStringLiteral("That invitation ran out before it was accepted."),
                .guidance = {QStringLiteral("Ask them to offer another from the device that cannot reach you.")}};
    }
    if (Has(norm, "fingerprint_mismatch")) {
        return {.headline = QStringLiteral("Whoever answered is not the person that invitation was addressed to."),
                .guidance = {QStringLiteral("Nothing was paired and nothing was saved. This is what the check "
                                            "exists for."),
                             QStringLiteral("Tell them their invitation was answered by somebody else, and have "
                                            "them offer a fresh one.")}};
    }
    if (Has(norm, "rendezvous_refused")) {
        return {.headline = QStringLiteral("The far side refused this device."),
                .guidance = {QStringLiteral("That invitation is finished. Ask them to offer another.")}};
    }
    if (DialFailed(norm)) {
        return {.headline = QString::fromUtf8(inherited::kTorSlow),
                .guidance = {QStringLiteral("The invitation stands until its deadline; accept it again here.")}};
    }
    if (Has(norm, "import_failed")) {
        return {.headline = QStringLiteral("The pairing material would not install on this device."),
                .guidance = {QStringLiteral("That invitation is spent. Ask them to offer another.")}};
    }
    if (Has(norm, "store_read_failed")) {
        return {.headline = QStringLiteral("This device could not read the invitation."),
                .guidance = {QStringLiteral("Nothing was dialled. Try again; if it keeps failing, this device's "
                                            "storage is the thing to look at.")}};
    }
    if (Has(norm, "bad_payload")) {
        return {.headline = QStringLiteral("The rendezvous answered with something this device cannot use."),
                .guidance = {QStringLiteral("That invitation is spent. A rendezvous hands its material over "
                                            "once, whatever came of it."),
                             QStringLiteral("Ask them to offer another from the device that cannot reach you.")}};
    }
    if (Has(norm, "backend_unavailable") || Has(norm, "not_ready") || Has(norm, "build_failed")) {
        return {.headline = QStringLiteral("The daemon is not ready to answer an invitation."),
                .guidance = {QStringLiteral("Wait until the Status tab shows the backend up, then try again.")}};
    }
    if (Has(norm, "bad_request")) {
        return {.headline = QStringLiteral("This device would not dial that invitation."),
                .guidance = {QStringLiteral("It is finished here. Ask them to offer another.")}};
    }
    if (Has(norm, "encode_frame")) {
        return {.headline = QStringLiteral("The pairing completed, but the daemon's answer could not be read."),
                .guidance = {QStringLiteral("The contact shows in this tab.")}};
    }
    return {.headline = QStringLiteral("The invitation was not accepted."),
            .guidance = {inherited::Unworded(norm)},
            .worded = false};
}

inherited::Refusal ExplainList(const QString& code) {
    const QString norm = inherited::NormalisedCode(code);
    const QString unread = QStringLiteral("The invitations could not be read.");
    if (Has(norm, "no_answer")) {
        return {.headline = unread,
                .guidance = {QStringLiteral("No answer came back from the daemon. This is not an empty list.")}};
    }
    if (Has(norm, "store_read_failed")) {
        return {.headline = unread,
                .guidance = {QStringLiteral("This is not an empty list. It is a list that failed, and there may "
                                            "be an invitation standing behind it."),
                             QStringLiteral("If it keeps failing, this device's storage is the thing to look at.")}};
    }
    if (Has(norm, "backend_unavailable") || Has(norm, "not_ready")) {
        return {.headline = QStringLiteral("The daemon is not ready to list invitations."),
                .guidance = {QStringLiteral("Wait until the Status tab shows the backend up, then read the list "
                                            "again.")}};
    }
    if (Has(norm, "encode_frame")) {
        return {.headline = QStringLiteral("The daemon could not put the list into a frame."),
                .guidance = {QStringLiteral("Nothing is wrong with the invitations themselves. A build that keeps "
                                            "doing this is the thing to look at.")}};
    }
    return {.headline = unread, .guidance = {inherited::Unworded(norm)}, .worded = false};
}

void TakeRows(OfferedToMe& offered, const QJsonArray& entries) {
    QList<OfferedInvitation> rows;
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        if (entry.value(QLatin1StringView("direction")).toString() != QLatin1StringView("in")) {
            continue;
        }
        rows.append({.msgId = entry.value(QLatin1StringView("msg_id")).toString(),
                     .label = entry.value(QLatin1StringView("label")).toString(),
                     .expiresAt = entry.value(QLatin1StringView("expires_at")).toInteger(),
                     .state = entry.value(QLatin1StringView("state")).toString()});
    }
    qCDebug(lcInvitations) << "invitations:" << rows.size() << "offered to this device";
    offered.rows = std::move(rows);
    offered.listFailure.clear();
}

void ListFailed(OfferedToMe& offered, const QString& code) {
    qCDebug(lcInvitations) << "the invitations could not be listed:" << inherited::NormalisedCode(code);
    offered.listFailure = ExplainList(code).Lines();
}

bool Accept(Store& store, const QString& msgId, qint64 now) {
    OfferedToMe& offered = store.invites.offered;
    const auto found = std::ranges::find(offered.rows, msgId, &OfferedInvitation::msgId);
    if (msgId.isEmpty() || found == offered.rows.cend()) {
        qCDebug(lcInvitations) << "accept: no such row";
        return false;
    }
    const QString name = LineName(*found);
    if (!Standing(*found, now)) {
        offered.outcome = Failed({QString::fromUtf8(kNotStanding), AskForAnother(name)});
        return true;
    }
    if (!store.session.haomaConnected) {
        offered.outcome = Failed({QString::fromUtf8(kNotSent)});
        return true;
    }
    if (!offered.acceptingMsgId.isEmpty()) {
        qCDebug(lcInvitations) << "accept: one goes already";
        return false;
    }
    offered.acceptingMsgId = msgId;
    offered.acceptingName = name;
    offered.outcome.reset();
    offered.wantAccept = true;
    qCDebug(lcInvitations) << "accepting an invitation";
    return true;
}

bool ReadAgain(Store& store) {
    QString& note = store.invites.offered.note;
    const QString want = store.session.haomaConnected ? QString() : QString::fromUtf8(kReadAgainNoDaemon);
    if (note == want) {
        return false;
    }
    note = want;
    return true;
}

bool Dismiss(Store& store) {
    std::optional<AcceptOutcome>& outcome = store.invites.offered.outcome;
    if (!outcome) {
        return false;
    }
    outcome.reset();
    return true;
}

std::optional<QJsonObject> AcceptRequest(const Store& store) {
    const OfferedToMe& offered = store.invites.offered;
    if (!offered.wantAccept || !offered.accept.id.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("msg_id"), offered.acceptingMsgId}};
}

bool Written(Store& store, std::string_view request, const QString& requestId, qint64 now) {
    OfferedToMe& offered = store.invites.offered;
    if (request != wire::kInvitationAccept || !offered.wantAccept) {
        return false;
    }
    offered.wantAccept = false;
    if (requestId.isEmpty()) {
        qCDebug(lcInvitations) << "the accept was not sent";
        return End(store, Failed({QString::fromUtf8(kNotSent)}));
    }
    offered.accept = {.id = requestId, .sentAt = now};
    qCDebug(lcInvitations) << "accept out:" << requestId;
    return true;
}

bool Unwanted(const Store& store, std::string_view request) {
    return request == wire::kInvitationAccept && !store.invites.offered.wantAccept;
}

bool TakeAccepted(Store& store, const QString& requestId) {
    OfferedToMe& offered = store.invites.offered;
    if (requestId.isEmpty() || requestId != offered.accept.id) {
        qCDebug(lcInvitations) << "invitation_accepted" << requestId << "dropped: no accept waits on it";
        return false;
    }
    const QString name = offered.acceptingName;
    return End(store, {.ok = true,
                       .lines = {QStringLiteral("invitation accepted — you can reach %1 from this device now").arg(name),
                                 QStringLiteral("it joined the conversation you already had with them; there is no "
                                                "second one")},
                       .torSlow = false});
}

bool Refused(Store& store, const inherited::ErrorAnswer& answer) {
    if (answer.requestId.isEmpty() || answer.requestId != store.invites.offered.accept.id) {
        return false;
    }
    return End(store, OutcomeOfCode(answer.code));
}

bool Tick(Store& store, qint64 now) {
    const AskOut& accept = store.invites.offered.accept;
    if (accept.id.isEmpty() || now - accept.sentAt < kAcceptTimeout) {
        return false;
    }
    qCDebug(lcInvitations) << "accept" << accept.id << "out too long: no answer";
    return End(store, OutcomeOfCode(kNoAnswer));
}

bool TakeConnectionLost(Store& store) {
    std::optional<AcceptOutcome> outcome = Unanswered(store.invites.offered);
    if (!outcome) {
        return false;
    }
    qCDebug(lcInvitations) << "connection lost: the accept ends";
    return End(store, std::move(*outcome));
}

bool TakeLock(Store& store, bool haomaStops) {
    OfferedToMe& offered = store.invites.offered;
    if (!haomaStops || offered == OfferedToMe{}) {
        return false;
    }
    std::optional<AcceptOutcome> outcome = Unanswered(offered);
    if (!outcome && offered.outcome && Nameless(*offered.outcome)) {
        outcome = offered.outcome;
    }
    offered = OfferedToMe{};
    offered.outcome = std::move(outcome);
    qCDebug(lcInvitations) << "the invitations dropped at a lock that stops haoma";
    return true;
}

}  
