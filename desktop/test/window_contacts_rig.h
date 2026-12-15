
#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QString>

#include <optional>

#include "src/core/events_map.h"
#include "src/core/store.h"
#include "test/window_messenger_rig.h"

namespace window_rig {

inline QString StubErin() { return QStringLiteral("05e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff00"); }
inline QString StubGus() { return QStringLiteral("05a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbe11"); }
inline QString StubHana() { return QStringLiteral("05c0c1c2c3c4c5c6c7c8c9cacbcccdcecfd0d1d2d3d4d5d6d7d8d9dadbdcdd22"); }
inline QString StubIvy() { return QStringLiteral("05d0d1d2d3d4d5d6d7d8d9dadbdcdddedfe0e1e2e3e4e5e6e7e8e9eaebec33"); }

inline QJsonObject StubInherited() {
    const auto entry = [](const QString& fingerprint, const QString& nick, const QJsonObject& fields) {
        QJsonObject row{{QStringLiteral("fingerprint"), fingerprint},
                        {QStringLiteral("nick"), nick},
                        {QStringLiteral("label"), nick},
                        {QStringLiteral("devices"), 1},
                        {QStringLiteral("offers"), 1},
                        {QStringLiteral("open"), 1}};
        for (auto field = fields.constBegin(); field != fields.constEnd(); ++field) {
            row.insert(field.key(), field.value());
        }
        return row;
    };
    return {{QStringLiteral("linked"), true},
            {QStringLiteral("contacts"),
             QJsonArray{entry(StubErin(), QStringLiteral("erin"), {}),
                        entry(StubGus(), QStringLiteral("gus"),
                              {{QStringLiteral("devices"), 3},
                               {QStringLiteral("paired"), 1},
                               {QStringLiteral("offers"), 2},
                               {QStringLiteral("open"), 2},
                               {QStringLiteral("alias"), QStringLiteral("Gus from work")},
                               {QStringLiteral("label"), QStringLiteral("Gus from work")}}),
                        entry(StubHana(), QStringLiteral("hana"), {{QStringLiteral("waiting"), true}}),
                        entry(StubIvy(), QStringLiteral("ivy"), {{QStringLiteral("invited"), true}})}}};
}

inline void ApplyStubInherited(em::InheritedPairing& pairing) {
    pairing.linked = true;
    pairing.rows.clear();
    for (const QJsonValue& value : StubInherited().value(QStringLiteral("contacts")).toArray()) {
        const QJsonObject entry = value.toObject();
        pairing.rows.append({.fingerprint = entry.value(QStringLiteral("fingerprint")).toString(),
                             .nick = entry.value(QStringLiteral("nick")).toString(),
                             .alias = entry.value(QStringLiteral("alias")).toString(),
                             .label = entry.value(QStringLiteral("label")).toString(),
                             .devices = entry.value(QStringLiteral("devices")).toInt(),
                             .paired = entry.value(QStringLiteral("paired")).toInt(),
                             .offers = entry.value(QStringLiteral("offers")).toInt(),
                             .open = entry.value(QStringLiteral("open")).toInt(),
                             .waiting = entry.value(QStringLiteral("waiting")).toBool(),
                             .invited = entry.value(QStringLiteral("invited")).toBool()});
    }
}

inline QString StubKimInvitation() { return QStringLiteral("m-kim-in"); }

struct ContactsStub {
    qsizetype answered = 0;
    QHash<QString, qint64> offered;
    QSet<QString> refusedOnce;
    qint64 kimUntil = QDateTime::currentSecsSinceEpoch() + 600;
    bool kimRefused = false;
    std::optional<QJsonObject> finish;
    qint64 finishAt = 0;
    qint64 finishAfterMs = 2000;
};

inline QJsonObject PeerJson(const em::PeerEntry& peer) {
    return {{QStringLiteral("id"), peer.id},
            {QStringLiteral("chat_id"), peer.chatId},
            {QStringLiteral("nick"), peer.nick},
            {QStringLiteral("alias"), peer.alias},
            {QStringLiteral("label"), peer.label},
            {QStringLiteral("last_active_at"), peer.lastActiveAt},
            {QStringLiteral("last_passive_at"), peer.lastPassiveAt},
            {QStringLiteral("retired_at"), peer.retiredAt},
            {QStringLiteral("accepting"), peer.accepting},
            {QStringLiteral("sending"), peer.sending},
            {QStringLiteral("chatty"), peer.chatty},
            {QStringLiteral("effective"), peer.effective},
            {QStringLiteral("sibling"), peer.sibling},
            {QStringLiteral("unreachable"), peer.unreachable},
            {QStringLiteral("verified"), peer.verified},
            {QStringLiteral("fingerprint"), peer.fingerprint}};
}

inline void ReplyHaoma(NotesWindow& r, std::string_view type, const QJsonValue& id, const QJsonObject& payload) {
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(type)}, {QStringLiteral("id"), id}, {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

inline const em::PeerEntry* HeldPeer(NotesWindow& r, const QString& peerId) {
    for (const em::PeerEntry& peer : r.core.store.contacts.rows) {
        if (peer.id == peerId) {
            return &peer;
        }
    }
    return nullptr;
}

inline void AnswerContact(NotesWindow& r, ContactsStub& stub, const QJsonObject& frame) {
    namespace wire = haoma::wire;
    const QString type = frame.value(QStringLiteral("type")).toString();
    const QJsonValue id = frame.value(QStringLiteral("id"));
    const QJsonObject ask = frame.value(QStringLiteral("payload")).toObject();
    const QString peerId = ask.value(QStringLiteral("peer_id")).toString();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (type == nr::Word(wire::kGetPeerFingerprint)) {
        const QString hex = QStringLiteral("05%1").arg(QString::number(qHash(peerId), 16).repeated(8)).left(66);
        ReplyHaoma(r, wire::kPeerFingerprint, id,
                   {{QStringLiteral("peer_id"), peerId}, {QStringLiteral("fingerprint"), hex}});
    } else if (type == nr::Word(wire::kSetAlias) || type == nr::Word(wire::kSetPeerVerified)) {
        const em::PeerEntry* held = HeldPeer(r, peerId);
        if (held == nullptr) {
            return;
        }
        em::PeerEntry peer = *held;
        if (type == nr::Word(wire::kSetAlias)) {
            peer.alias = ask.value(QStringLiteral("alias")).toString();
            peer.label = peer.alias.isEmpty() ? peer.nick : peer.alias;
            ReplyHaoma(r, wire::kAliasUpdated, id, {{QStringLiteral("peer"), PeerJson(peer)}});
        } else {
            peer.verified = ask.value(QStringLiteral("verified")).toBool();
            ReplyHaoma(r, wire::kPeerVerified, id, {{QStringLiteral("peer"), PeerJson(peer)}});
        }
    } else if (type == nr::Word(wire::kPeerAction)) {
        const em::PeerEntry* held = HeldPeer(r, peerId);
        if (held == nullptr) {
            return;
        }
        em::PeerEntry peer = *held;
        const QString action = ask.value(QStringLiteral("action")).toString();
        ReplyHaoma(r, wire::kPeerActionApplied, id,
                   {{QStringLiteral("peer"), PeerJson(peer)}, {QStringLiteral("action"), action}});
        if (action == QStringLiteral("delete")) {
            PushHaoma(r, wire::kPeerDeleted, {{QStringLiteral("peer_id"), peerId}});
        } else {
            peer.retiredAt = now;
            PushHaoma(r, wire::kPeerUpdated, {{QStringLiteral("peer"), PeerJson(peer)}});
        }
    } else if (type == nr::Word(wire::kListInheritedContacts)) {
        ReplyHaoma(r, wire::kInheritedContactsListed, id, StubInherited());
    } else if (type == nr::Word(wire::kInvitationOffer)) {
        const QString fingerprint = ask.value(QStringLiteral("fingerprint")).toString();
        if (fingerprint == StubErin() && !stub.refusedOnce.contains(fingerprint)) {
            stub.refusedOnce.insert(fingerprint);
            ReplyHaoma(r, wire::kError, id, {{QStringLiteral("code"), QStringLiteral("self_check_failed")}});
            return;
        }
        constexpr qint64 kTenMinutes = 600;
        stub.offered.insert(fingerprint, now + kTenMinutes);
        ReplyHaoma(r, wire::kInvitationOffered, id,
                   {{QStringLiteral("msg_id"), QStringLiteral("m-%1").arg(stub.offered.size())},
                    {QStringLiteral("expires_at"), now + kTenMinutes},
                    {QStringLiteral("siblings"), 1}});
    } else if (type == nr::Word(wire::kInvitationsList)) {
        QJsonArray invitations;
        for (auto offer = stub.offered.constBegin(); offer != stub.offered.constEnd(); ++offer) {
            invitations.append(QJsonObject{{QStringLiteral("msg_id"), QStringLiteral("m-") + offer.key().left(8)},
                                           {QStringLiteral("direction"), QStringLiteral("out")},
                                           {QStringLiteral("state"), QStringLiteral("live")},
                                           {QStringLiteral("fingerprint"), offer.key()},
                                           {QStringLiteral("expires_at"), offer.value()}});
        }
        if (stub.kimUntil != 0) {
            invitations.append(QJsonObject{{QStringLiteral("msg_id"), StubKimInvitation()},
                                           {QStringLiteral("label"), QStringLiteral("kim")},
                                           {QStringLiteral("direction"), QStringLiteral("in")},
                                           {QStringLiteral("state"), QStringLiteral("live")},
                                           {QStringLiteral("expires_at"), stub.kimUntil}});
        }
        ReplyHaoma(r, wire::kInvitationsListed, id, {{QStringLiteral("invitations"), invitations}});
    } else if (type == nr::Word(wire::kInvitationAccept)) {
        if (!stub.kimRefused) {
            stub.kimRefused = true;
            ReplyHaoma(r, wire::kError, id, {{QStringLiteral("code"), QStringLiteral("rendezvous_unreachable")}});
            return;
        }
        stub.kimUntil = 0;
        ReplyHaoma(r, wire::kInvitationAccepted, id,
                   {{QStringLiteral("msg_id"), ask.value(QStringLiteral("msg_id"))},
                    {QStringLiteral("peer_id"), QStringLiteral("peer-kim")}});
    } else if (type == nr::Word(wire::kDeviceSync)) {
        const bool full = ask.value(QStringLiteral("full")).toBool();
        ReplyHaoma(r, wire::kDeviceSyncSent, id, {{QStringLiteral("siblings"), 1}, {QStringLiteral("full"), full}});
        stub.finish = QJsonObject{{QStringLiteral("full"), full},
                                  {QStringLiteral("siblings"), 1},
                                  {QStringLiteral("answered"), 1},
                                  {QStringLiteral("rows_applied"), full ? 12 : 3}};
        stub.finishAt = QDateTime::currentMSecsSinceEpoch() + stub.finishAfterMs;
    }
}

inline void AnswerContacts(NotesWindow& r, ContactsStub& stub) {
    const qsizetype written = r.core.outbox.haoma.size();
    for (; stub.answered < written; ++stub.answered) {
        const QJsonObject frame = r.core.outbox.haoma.at(stub.answered);
        AnswerContact(r, stub, frame);
    }
    if (stub.finish && QDateTime::currentMSecsSinceEpoch() >= stub.finishAt) {
        const QJsonObject finish = *stub.finish;
        stub.finish.reset();
        PushHaoma(r, haoma::wire::kDeviceSyncFinished, finish);
    }
}

}  
