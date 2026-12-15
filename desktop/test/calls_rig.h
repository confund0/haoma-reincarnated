
#pragma once

#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QStringList>

#include <cstdint>
#include <string_view>

#include "src/core/calls.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace calls_rig {

namespace em = haoma::desktop;
namespace calls = haoma::desktop::calls;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
using em::Source;

inline QString Word(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

inline QString Alice() { return QStringLiteral("c-alice"); }
inline QString Bob() { return QStringLiteral("c-bob"); }
inline QString AlicePeer() { return QStringLiteral("p-alice"); }
inline QString BobPeer() { return QStringLiteral("p-bob"); }
inline QString CallA() { return QStringLiteral("call-a"); }
inline QString CallB() { return QStringLiteral("call-b"); }
inline QString In() { return QStringLiteral("in"); }
inline QString Out() { return QStringLiteral("out"); }

inline constexpr qint64 kStartedAt = 1700000000;
inline constexpr qint64 kRetiredAt = 1700000001;

inline QJsonObject Chat(const QString& chatId, const QString& peerId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("peer_id"), peerId},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("retention_ttl"), 0},
            {QStringLiteral("created_at"), 1}};
}

struct CallOf {
    QString callId;
    QString chatId;
    QString peerId;
    QString direction;
    QString status;
    QString failReason;
};

inline QJsonObject CallJson(const CallOf& call) {
    QJsonObject obj{{QStringLiteral("call_id"), call.callId},
                    {QStringLiteral("chat_id"), call.chatId},
                    {QStringLiteral("peer_id"), call.peerId},
                    {QStringLiteral("direction"), call.direction},
                    {QStringLiteral("status"), call.status},
                    {QStringLiteral("modalities"), QJsonArray{QStringLiteral("audio")}},
                    {QStringLiteral("started_at"), kStartedAt}};
    if (!call.failReason.isEmpty()) {
        obj.insert(QStringLiteral("fail_reason"), call.failReason);
    }
    return obj;
}

inline CallOf AliceIn(const QString& status) {
    return {.callId = CallA(), .chatId = Alice(), .peerId = AlicePeer(), .direction = In(), .status = status,
            .failReason = {}};
}

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray& line) override { keeperLines.append(QJsonDocument::fromJson(line).object()); }
    void ToDisk(const QJsonObject&  ) override {}

    QList<QJsonObject> haoma;
    QList<QJsonObject> keeperLines;
};

struct Rig {
    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    [[nodiscard]] QList<QJsonObject> OutOf(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame);
            }
        }
        return found;
    }
    [[nodiscard]] QString LastId(std::string_view type) const {
        const QList<QJsonObject> found = OutOf(type);
        return found.isEmpty() ? QString() : found.last().value(QStringLiteral("id")).toString();
    }
    [[nodiscard]] QStringList Verbs() const {
        QStringList verbs;
        for (const QJsonObject& line : outbox.keeperLines) {
            verbs.append(line.value(QStringLiteral("verb")).toString());
        }
        return verbs;
    }
    [[nodiscard]] QString LastKeeperId() const {
        return outbox.keeperLines.isEmpty() ? QString()
                                            : outbox.keeperLines.last().value(QStringLiteral("id")).toString();
    }
    [[nodiscard]] QStringList Ends() const {
        QStringList ids;
        for (const QJsonObject& frame : OutOf(wire::kRespondCall)) {
            const QJsonObject payload = frame.value(QStringLiteral("payload")).toObject();
            if (payload.value(QStringLiteral("action")).toString() == Word(calls::kActionEnd)) {
                ids.append(payload.value(QStringLiteral("call_id")).toString());
            }
        }
        return ids;
    }
    void System(std::string_view event, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::System, event, args);
    }
    void Person(std::string_view action, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::Person, action, args);
    }
    void Keeper(const QJsonObject& line) { dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact)); }
    void KeeperOk(const QString& id) {
        Keeper({{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("mode"), QStringLiteral("soft-lock")}});
    }
    void Mode(std::string_view mode) {
        Keeper({{QStringLiteral("event"), Word(keeper::kModeChanged)},
                {QStringLiteral("mode"), Word(mode)},
                {QStringLiteral("reason"), QStringLiteral("idle")}});
    }
    void Push(const CallOf& call) {
        Frame(wire::kCallStateChanged, {}, {{QStringLiteral("call"), CallJson(call)}});
    }
    void Refuse(const QString& id, const QString& code) {
        Frame(wire::kError, id, {{QStringLiteral("code"), code}});
    }
    void Responded(const QString& id) {
        Frame(wire::kCallResponded, id, {{QStringLiteral("call_id"), CallA()}, {QStringLiteral("status"), QStringLiteral("ended")}});
    }
    void HoldTimer(std::uint64_t serial) {
        System(system_events::kCallHoldTimeout, {{QStringLiteral("serial"), static_cast<qint64>(serial)}});
    }
    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice(), AlicePeer()), Chat(Bob(), BobPeer())}}});
        outbox.haoma.clear();
        outbox.keeperLines.clear();
    }
    void InCall() {
        Messenger();
        Push(AliceIn(QStringLiteral("accepted")));
        outbox.haoma.clear();
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

}  
