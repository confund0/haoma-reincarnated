
#include "src/core/invites.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop::invites {
namespace {

Q_LOGGING_CATEGORY(lcInvites, "haoma.invites")

namespace wire = haoma::wire;

constexpr qsizetype kFewestWords = 3;

QString HandleOf(const QJsonObject& body) { return body.value(QLatin1StringView("handle_id")).toString(); }

bool HaomaStopped(const Store& store) {
    const QString& mode = store.lock.mode;
    return mode == QLatin1StringView(keeper::kModeSafeLock) || mode == QLatin1StringView(keeper::kModeHardLock);
}

LiveInvite* FindLive(InvitesPart& invites, const QString& handleId) {
    const auto found = std::ranges::find(invites.live, handleId, &LiveInvite::handleId);
    return handleId.isEmpty() || found == invites.live.end() ? nullptr : &*found;
}

struct Ending {
    InviteOutcome outcome = InviteOutcome::Paired;
    QString peerId;
    QString nick;
    QString reason;
};

bool MoveToEnded(InvitesPart& invites, const QString& handleId, const Ending& ending, qint64 now) {
    const auto found = std::ranges::find(invites.live, handleId, &LiveInvite::handleId);
    if (handleId.isEmpty() || found == invites.live.end()) {
        return false;
    }
    EndedInvite ended{.handleId = handleId,
                      .alias = found->alias,
                      .outcome = ending.outcome,
                      .peerId = ending.peerId,
                      .nick = ending.nick,
                      .reason = ending.reason,
                      .at = now};
    invites.live.erase(found);
    invites.ended.prepend(std::move(ended));
    while (invites.ended.size() > kEndedCap) {
        invites.ended.removeLast();
    }
    qCDebug(lcInvites) << "invite ended:" << static_cast<int>(ending.outcome) << "," << invites.live.size()
                       << "live," << invites.ended.size() << "ended";
    return true;
}

bool MarkFresh(Store& store, const QString& peerId) {
    if (peerId.isEmpty() || store.contacts.fresh.contains(peerId) || HaomaStopped(store)) {
        return false;
    }
    store.contacts.fresh.insert(peerId);
    return true;
}

bool EndJoinNoAnswer(PairJoin& join) {
    if (join.outId.isEmpty() && join.want.isEmpty() && join.waitingSinceMs == 0) {
        return false;
    }
    join.want.clear();
    join.outId.clear();
    join.waitingSinceMs = 0;
    join.error = QString::fromUtf8(kJoinNoAnswer);
    return true;
}

}  

bool Rename(Store& store, const InviteName& name) {
    LiveInvite* invite = FindLive(store.invites, name.handleId);
    if (invite == nullptr || invite->alias == name.alias.trimmed()) {
        return false;
    }
    invite->alias = name.alias.trimmed();
    return true;
}

bool Dismiss(Store& store, const QString& handleId) {
    const qsizetype removed =
        store.invites.ended.removeIf([&handleId](const EndedInvite& ended) { return ended.handleId == handleId; });
    return removed > 0;
}

bool EditWords(Store& store, const QString& text) {
    PairJoin& join = store.invites.join;
    if (join.waitingSinceMs != 0 || (join.words == text && join.error.isEmpty())) {
        return false;
    }
    join.words = text;
    join.error.clear();
    return true;
}

bool Accept(Store& store, qint64 nowMs) {
    PairJoin& join = store.invites.join;
    if (join.waitingSinceMs != 0) {
        qCDebug(lcInvites) << "accept: a join waits already";
        return false;
    }
    const QStringList typed = SplitWords(join.words);
    QString error;
    if (typed.size() < kFewestWords) {
        error = QString::fromUtf8(kWordsNeeded);
    } else if (!LooksValid(typed)) {
        error = QString::fromUtf8(kJoinWordsWrong);
    } else if (!store.session.haomaConnected) {
        error = QString::fromUtf8(kNotConnected);
    }
    if (!error.isEmpty()) {
        qCDebug(lcInvites) << "accept refused here:" << typed.size() << "word(s)";
        if (join.error == error) {
            return false;
        }
        join.error = error;
        return true;
    }
    join.want = typed;
    join.waitingSinceMs = nowMs;
    join.error.clear();
    qCDebug(lcInvites) << "accept: the join is wanted";
    return true;
}

bool ClearFresh(Store& store, const QString& peerId) { return store.contacts.fresh.remove(peerId); }

std::optional<QJsonObject> InviteRequest(const Store& store) {
    if (!store.session.haomaConnected) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> AcceptRequest(const Store& store) {
    const PairJoin& join = store.invites.join;
    if (join.want.isEmpty() || !join.outId.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("words"), QJsonArray::fromStringList(join.want)}};
}

std::optional<QJsonObject> CancelRequest(const Store& store, const QJsonObject& args) {
    const QString handleId = HandleOf(args);
    const InvitesPart& invites = store.invites;
    const bool live = std::ranges::any_of(invites.live, [&handleId](const LiveInvite& invite) {
        return !handleId.isEmpty() && invite.handleId == handleId;
    });
    const bool cancelling = std::ranges::find(invites.cancels, handleId) != invites.cancels.cend();
    if (!live || cancelling || !store.session.haomaConnected) {
        qCDebug(lcInvites) << "cancel not sent: live" << live << "cancelling" << cancelling;
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("handle_id"), handleId}};
}

bool Written(Store& store, std::string_view request, const QString& requestId, const QJsonObject& payload,
             qint64 nowMs) {
    InvitesPart& invites = store.invites;
    if (request == wire::kPairOnionAccept) {
        PairJoin& join = invites.join;
        if (join.want.isEmpty()) {
            return false;
        }
        join.want.clear();
        if (requestId.isEmpty()) {
            qCDebug(lcInvites) << "the join was not sent: no answer";
            return EndJoinNoAnswer(join);
        }
        join.outId = requestId;
        if (join.waitingSinceMs == 0) {
            join.waitingSinceMs = nowMs;
        }
        qCDebug(lcInvites) << "join out:" << requestId;
        return true;
    }
    if (request == wire::kPairOnionCancel && !requestId.isEmpty()) {
        invites.cancels.insert(requestId, HandleOf(payload));
        qCDebug(lcInvites) << "cancel out:" << requestId;
        return true;
    }
    return false;
}

bool Unwanted(const Store& store, std::string_view request) {
    return request == wire::kPairOnionAccept && store.invites.join.want.isEmpty();
}

bool TakeStarted(Store& store, const QJsonObject& body) {
    const QString handleId = HandleOf(body);
    if (handleId.isEmpty() || FindLive(store.invites, handleId) != nullptr || HaomaStopped(store)) {
        qCDebug(lcInvites) << "pair_onion_started with no new handle, or haoma stopped: dropped";
        return false;
    }
    QStringList words;
    for (const QJsonValue& word : body.value(QLatin1StringView("words")).toArray()) {
        words.append(word.toString());
    }
    store.invites.live.append(LiveInvite{.handleId = handleId,
                                         .alias = {},
                                         .words = std::move(words),
                                         .ready = false,
                                         .expiresAt = body.value(QLatin1StringView("expires_at")).toInteger(),
                                         .probeNote = {}});
    qCDebug(lcInvites) << "invite started:" << store.invites.live.size() << "live";
    return true;
}

bool TakeAccepted(Store& store, const QString& requestId, const QJsonObject& body) {
    PairJoin& join = store.invites.join;
    if (requestId.isEmpty() || requestId != join.outId) {
        qCDebug(lcInvites) << "pair_onion_accepted" << requestId << "dropped: not the join out";
        return false;
    }
    join = PairJoin{};
    MarkFresh(store, body.value(QLatin1StringView("peer_id")).toString());
    qCDebug(lcInvites) << "join paired:" << requestId;
    return true;
}

bool TakeCancelled(Store& store, const QString& requestId, qint64 now) {
    InvitesPart& invites = store.invites;
    const auto found = invites.cancels.constFind(requestId);
    if (requestId.isEmpty() || found == invites.cancels.cend()) {
        qCDebug(lcInvites) << "pair_onion_cancelled" << requestId << "dropped: no cancel out";
        return false;
    }
    const QString handleId = found.value();
    invites.cancels.erase(found);
    MoveToEnded(invites, handleId, Ending{.outcome = InviteOutcome::Cancelled, .peerId = {}, .nick = {}, .reason = {}},
                now);
    return true;
}

bool Refused(Store& store, const Refusal& refusal) {
    InvitesPart& invites = store.invites;
    const QString& request = refusal.request;
    const QString& requestId = refusal.requestId;
    const QString& code = refusal.code;
    if (request == QLatin1StringView(wire::kPairOnionAccept)) {
        PairJoin& join = invites.join;
        if (requestId.isEmpty() || requestId != join.outId) {
            qCDebug(lcInvites) << "join refusal" << requestId << "dropped: not the join out";
            return false;
        }
        qCDebug(lcInvites) << "join refused:" << code;
        join.outId.clear();
        join.waitingSinceMs = 0;
        if (code == QLatin1StringView("no_answer")) {
            join.error = QString::fromUtf8(kJoinNoAnswer);
            return true;
        }
        if (code == QLatin1StringView("join_invitation_spent")) {
            join.words.clear();
        }
        join.error = JoinFailureLine(code).value_or(QStringLiteral("error: %1").arg(code));
        return true;
    }
    if (request == QLatin1StringView(wire::kPairOnionCancel)) {
        qCDebug(lcInvites) << "cancel refused:" << requestId << code;
        return invites.cancels.remove(requestId) > 0;
    }
    if (request == QLatin1StringView(wire::kPairOnionInvite)) {
        qCDebug(lcInvites) << "invite refused:" << code;
    }
    return false;
}

bool TakeProbe(Store& store, const QJsonObject& body) {
    if (!body.value(QLatin1StringView("ready")).toBool()) {
        return false;
    }
    LiveInvite* invite = FindLive(store.invites, HandleOf(body));
    if (invite == nullptr || invite->ready) {
        return false;
    }
    invite->ready = true;
    invite->probeNote = body.value(QLatin1StringView("error")).toString();
    qCDebug(lcInvites) << "invite ready, slow:" << !invite->probeNote.isEmpty();
    return true;
}

bool TakeCompleted(Store& store, const QJsonObject& body, qint64 now) {
    const QString peerId = body.value(QLatin1StringView("peer_id")).toString();
    const bool moved = MoveToEnded(store.invites, HandleOf(body),
                                   Ending{.outcome = InviteOutcome::Paired,
                                          .peerId = peerId,
                                          .nick = body.value(QLatin1StringView("nick")).toString(),
                                          .reason = {}},
                                   now);
    const bool fresh = MarkFresh(store, peerId);
    return moved || fresh;
}

bool TakeFailed(Store& store, const QJsonObject& body, qint64 now) {
    InvitesPart& invites = store.invites;
    const QString handleId = HandleOf(body);
    for (auto it = invites.cancels.begin(); it != invites.cancels.end(); ++it) {
        if (!handleId.isEmpty() && it.value() == handleId) {
            invites.cancels.erase(it);
            return MoveToEnded(invites, handleId,
                               Ending{.outcome = InviteOutcome::Cancelled, .peerId = {}, .nick = {}, .reason = {}},
                               now);
        }
    }
    return MoveToEnded(invites, handleId,
                       Ending{.outcome = InviteOutcome::Failed,
                              .peerId = {},
                              .nick = {},
                              .reason = body.value(QLatin1StringView("reason")).toString()},
                       now);
}

bool Tick(Store& store, qint64 nowMs) {
    PairJoin& join = store.invites.join;
    if (join.outId.isEmpty() || join.waitingSinceMs == 0 || nowMs - join.waitingSinceMs < kJoinTimeoutMs) {
        return false;
    }
    qCDebug(lcInvites) << "join" << join.outId << "out too long: no answer";
    return EndJoinNoAnswer(join);
}

bool TakeConnectionLost(Store& store) {
    InvitesPart& invites = store.invites;
    bool changed = !invites.cancels.isEmpty();
    invites.cancels.clear();
    if (!invites.join.outId.isEmpty() || !invites.join.want.isEmpty()) {
        qCDebug(lcInvites) << "connection lost: the join ends as no answer";
        changed = EndJoinNoAnswer(invites.join) || changed;
    }
    return changed;
}

bool TakeLock(Store& store, const LockMove& move) {
    if (!move.locked) {
        return false;
    }
    InvitesPart& invites = store.invites;
    PairJoin& join = invites.join;
    bool changed = !join.words.isEmpty() || !join.error.isEmpty();
    join.words.clear();
    join.error.clear();
    if (changed) {
        qCDebug(lcInvites) << "typed words dropped at a lock";
    }
    if (!move.haomaStops) {
        return changed;
    }
    if (!invites.live.isEmpty() || !invites.ended.isEmpty() || !invites.cancels.isEmpty()) {
        qCDebug(lcInvites) << "the invites dropped at a lock that stops haoma";
        invites.live.clear();
        invites.ended.clear();
        invites.cancels.clear();
        changed = true;
    }
    return EndJoinNoAnswer(join) || changed;
}

}  
