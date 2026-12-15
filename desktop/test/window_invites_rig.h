
#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include "src/core/events_map.h"
#include "test/window_contacts_rig.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

struct InvitesStub {
    qsizetype answered = 0;
    int made = 0;
    struct Made {
        QString handleId;
        qint64 at = 0;
        bool slow = false;
        bool probed = false;
        bool paired = false;
    };
    QList<Made> invites;
    QJsonValue joinId;
    QString joinWords;
    qint64 joinAt = 0;
};

inline constexpr qint64 kStubProbeAfterMs = 3000;
inline constexpr qint64 kStubPairAfterMs = 20000;
inline constexpr qint64 kStubJoinAfterMs = 5000;

inline QStringList StubInviteWords() {
    return QStringLiteral("acid bolt cleat dent fable gown junky").split(QLatin1Char(' '));
}

inline void AnswerInvite(NotesWindow& r, InvitesStub& stub, const QJsonObject& frame) {
    namespace wire = haoma::wire;
    const QString type = frame.value(QStringLiteral("type")).toString();
    const QJsonValue id = frame.value(QStringLiteral("id"));
    const QJsonObject ask = frame.value(QStringLiteral("payload")).toObject();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (type == nr::Word(wire::kPairOnionInvite)) {
        ++stub.made;
        const QString handle = QStringLiteral("hand%1-0123456789").arg(stub.made);
        stub.invites.append({.handleId = handle, .at = nowMs, .slow = stub.made == 2, .probed = false, .paired = false});
        constexpr qint64 kHour = 3600;
        ReplyHaoma(r, wire::kPairOnionStarted, id,
                   {{QStringLiteral("handle_id"), handle},
                    {QStringLiteral("words"), QJsonArray::fromStringList(StubInviteWords())},
                    {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + kHour}});
    } else if (type == nr::Word(wire::kPairOnionCancel)) {
        ReplyHaoma(r, wire::kPairOnionCancelled, id, {});
    } else if (type == nr::Word(wire::kPairOnionAccept)) {
        stub.joinId = id;
        stub.joinWords = ask.value(QStringLiteral("words")).toArray().at(0).toString();
        stub.joinAt = nowMs;
    }
}

inline void AnswerInvites(NotesWindow& r, InvitesStub& stub) {
    namespace wire = haoma::wire;
    const qsizetype written = r.core.outbox.haoma.size();
    for (; stub.answered < written; ++stub.answered) {
        const QJsonObject frame = r.core.outbox.haoma.at(stub.answered);
        AnswerInvite(r, stub, frame);
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const QList<em::PeerEntry>& peers = r.core.store.contacts.rows;
    for (InvitesStub::Made& made : stub.invites) {
        if (!made.probed && nowMs - made.at >= kStubProbeAfterMs) {
            made.probed = true;
            PushHaoma(r, wire::kPairOnionProbe,
                      {{QStringLiteral("handle_id"), made.handleId},
                       {QStringLiteral("attempt"), 1},
                       {QStringLiteral("ready"), true},
                       {QStringLiteral("error"), made.slow ? QStringLiteral("probe-timeout") : QString()}});
        }
        if (!made.paired && made.handleId.startsWith(QStringLiteral("hand1-")) && nowMs - made.at >= kStubPairAfterMs &&
            !peers.isEmpty()) {
            made.paired = true;
            PushHaoma(r, wire::kPairOnionCompleted,
                      {{QStringLiteral("handle_id"), made.handleId},
                       {QStringLiteral("peer_id"), peers.first().id},
                       {QStringLiteral("nick"), peers.first().nick}});
        }
    }
    if (stub.joinAt != 0 && nowMs - stub.joinAt >= kStubJoinAfterMs) {
        stub.joinAt = 0;
        if (stub.joinWords == QStringLiteral("acid") && peers.size() > 1) {
            ReplyHaoma(r, wire::kPairOnionAccepted, stub.joinId,
                       {{QStringLiteral("peer_id"), peers.at(1).id}, {QStringLiteral("nick"), peers.at(1).nick}});
        } else {
            ReplyHaoma(r, wire::kError, stub.joinId, {{QStringLiteral("code"), QStringLiteral("onion_accept_failed")}});
        }
    }
}

}  
