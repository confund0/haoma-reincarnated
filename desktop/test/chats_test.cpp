
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QStringList>

#include <string_view>

#include "src/core/chats.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
using em::Part;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Alice() { return QStringLiteral("c-alice"); }
QString Bob() { return QStringLiteral("c-bob"); }
QString PeerOf(const QString& chatId) { return QStringLiteral("p-") + chatId.mid(2); }
QString AlicePeer() { return PeerOf(Alice()); }
QString BobPeer() { return PeerOf(Bob()); }

constexpr qint64 kAliceAt = 10;
constexpr qint64 kBobAt = 20;
constexpr qint64 kLaterAt = 30;
constexpr qint64 kPushedAt = 99;
constexpr qint64 kTs = 5;
constexpr qint64 kSameTs = 50;
constexpr qint64 kNewerTs = 70;
constexpr qint64 kAnHour = 3600;
constexpr qint64 kAMinute = 60;
constexpr qint64 kStartedAt = 7;

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray&  ) override {}
    void ToDisk(const QJsonObject&  ) override {}

    [[nodiscard]] QList<QJsonObject> Of(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame);
            }
        }
        return found;
    }

    QList<QJsonObject> haoma;
};

QJsonObject ChatWithNoPeer(const QString& chatId, qint64 lastActivityAt = 0) {
    QJsonObject chat{{QStringLiteral("chat_id"), chatId},
                     {QStringLiteral("kind"), QStringLiteral("direct")},
                     {QStringLiteral("label"), QStringLiteral("Name")},
                     {QStringLiteral("retention_ttl"), 0},
                     {QStringLiteral("created_at"), 1}};
    if (lastActivityAt > 0) {
        chat.insert(QStringLiteral("last_activity_at"), lastActivityAt);
    }
    return chat;
}

QJsonObject Chat(const QString& chatId, qint64 lastActivityAt = 0) {
    QJsonObject chat = ChatWithNoPeer(chatId, lastActivityAt);
    chat.insert(QStringLiteral("peer_id"), PeerOf(chatId));
    return chat;
}

QJsonObject Full(const QString& chatId) {
    QJsonObject chat = Chat(chatId, kAliceAt);
    chat.insert(QStringLiteral("retention_ttl"), kAnHour);
    chat.insert(QStringLiteral("disable_read_receipts"), true);
    chat.insert(QStringLiteral("notifications_muted"), true);
    chat.insert(QStringLiteral("nick_override"), QStringLiteral("me here"));
    chat.insert(QStringLiteral("members"), QJsonArray{QStringLiteral("p-1"), QStringLiteral("p-2")});
    chat.insert(QStringLiteral("unread_count"), 4);
    chat.insert(QStringLiteral("accepting"), true);
    chat.insert(QStringLiteral("sending"), true);
    chat.insert(QStringLiteral("chatty"), QStringLiteral("away"));
    chat.insert(QStringLiteral("effective"), QStringLiteral("online"));
    chat.insert(QStringLiteral("waiting_for_session"), true);
    chat.insert(QStringLiteral("waiting_for_contact"), true);
    chat.insert(QStringLiteral("chat_started_at"), kStartedAt);
    return chat;
}

QJsonObject Event(const QString& chatId, int recvSeq, qint64 displayTs) {
    return {{QStringLiteral("recv_seq"), recvSeq},
            {QStringLiteral("chat_id"), chatId},
            {QStringLiteral("direction"), QStringLiteral("in")},
            {QStringLiteral("kind"), QStringLiteral("text")},
            {QStringLiteral("display_ts"), displayTs},
            {QStringLiteral("msg_id"), QStringLiteral("m%1").arg(recvSeq)},
            {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")}}}};
}

struct Rig {
    Rig() {
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet  ) { heard.append(parts); });
    }

    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    void Push(std::string_view type, const QJsonObject& payload) { Frame(type, {}, payload); }
    void Reply(std::string_view request, std::string_view type, const QJsonObject& payload) {
        Frame(type, outbox.Of(request).last().value(QStringLiteral("id")).toString(), payload);
    }
    void Act(std::string_view action, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::Person, action, args);
    }
    void System(std::string_view event) { dispatcher.OnAction(Source::System, event); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Start(const QJsonArray& chats) {
        System(em::system_events::kHaomaConnectionMade);
        Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Reply(wire::kListChats, wire::kChatsListed, {{QStringLiteral("chats"), chats}});
    }
    void Select(const QString& chatId) { Act(em::person_actions::kSelectChat, {{QStringLiteral("chat_id"), chatId}}); }
    void Older(const QString& chatId) { Act(em::person_actions::kLoadOlder, {{QStringLiteral("chat_id"), chatId}}); }
    void Page(const QString& peerId, const QJsonArray& events, bool hasMore) {
        Reply(wire::kListTimeline, wire::kTimelinePage,
              {{QStringLiteral("peer_id"), peerId},
               {QStringLiteral("events"), events},
               {QStringLiteral("has_more"), hasMore}});
    }
    [[nodiscard]] qsizetype Pages() const { return outbox.Of(wire::kListTimeline).size(); }
    [[nodiscard]] QJsonObject LastPage() const {
        return outbox.Of(wire::kListTimeline).last().value(QStringLiteral("payload")).toObject();
    }
    [[nodiscard]] const em::ChatEntry* Find(const QString& chatId) const {
        for (const em::ChatEntry& row : store.chats.rows) {
            if (row.chatId == chatId) {
                return &row;
            }
        }
        return nullptr;
    }
    [[nodiscard]] em::ChatPaging::Out Out(const QString& chatId) const {
        return store.timeline.paging.value(chatId).out;
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    QList<em::PartSet> heard;
};

QJsonArray Both() { return {Chat(Alice(), kAliceAt), Chat(Bob(), kBobAt)}; }

}  

class ChatsTest : public QObject {
    Q_OBJECT

   private slots:
    void ListFillsEveryField();
    void ListTakesThePresenceItCarries();
    void ListDropsAChatNoLongerListed();
    void PairedPushListsTheChatsAgain();
    void UpdatedReplacesTheRowWholeOrAddsIt();
    void SettingsChangedSetsTheFourFields();
    void MuteSendsTheHeldSettingsWithTheMuteFlipped();
    void MuteOfAChatNotHeldSendsNothing();
    void SaveSendsTheFourFromTheDraft();
    void ClearAndDeleteSendTheirChatAction();
    void ChatActionOfAChatNotHeldSendsNothing();
    void DeleteMessageSendsItsPeerAndTarget();
    void ReactTogglesAgainstMyReaction();
    void PeersListedFillsEveryField();
    void PeerPushesKeepTheList();
    void SafeLockDropsThePeers();
    void SetPresenceSendsTheOverrideAndAPush();
    void SetPresenceOfAnUnknownWordSendsNothing();
    void SetPresenceWhileHaomaIsDownKeepsNothing();
    void LockThatStopsHaomaClearsTheOwnState();
    void LockThatStopsHaomaDropsTheBackendStatus();
    void PushesPatchAHeldChatOnly();
    void DeletedDropsTheChatAndClosesIt();
    void PeerDeletedDropsItsChats();
    void ClearedDropsTheRowsAndKeepsTheChat();
    void SelectOpensAndAsksTheNewestPage();
    void SelectOfAChatNotHeldSendsNothing();
    void SelectWhileAPageIsOutAsksNothing();
    void SelectWhileNotConnectedLeavesNoPageOut();
    void ChatWithNoPeerGetsNoPage();
    void OlderAsksBelowTheOldestRowPlusOne();
    void OlderForAChatNotOpenIsDropped();
    void NewestPageSaysWhetherMoreAreLeft();
    void OlderPageThatAddsNoRowStops();
    void RefusedPageLeavesNoPageOut();
    void RefusedPageClearsOnlyItsChat();
    void LatePageOfAClearedChatIsDropped();
    void LatePageOfAChatAskedAgainIsDropped();
    void NewestPageAboveAGapDropsTheOlderRows();
    void NewestPageThatOverlapsKeepsTheRows();
    void ListWithAChatTwiceKeepsOne();
    void WelcomeAsksTheOpenChatsNewestPageAgain();
    void ConnectionLostLeavesNoPageOut();
    void EveryLockClosesTheOpenChat();
    void SafeLockDropsTheChatList();
};

void ChatsTest::ListFillsEveryField() {
    Rig rig;
    rig.Start({Full(Alice()), Chat(Bob(), kBobAt)});
    QCOMPARE(rig.store.chats.rows.size(), 2);
    QVERIFY(rig.heard.last().Has(Part::Chats));
    const em::ChatEntry* alice = rig.Find(Alice());
    QVERIFY(alice != nullptr);
    QCOMPARE(alice->peerId, AlicePeer());
    QCOMPARE(alice->label, QStringLiteral("Name"));
    QCOMPARE(alice->retentionTtl, kAnHour);
    QVERIFY(alice->disableReadReceipts);
    QVERIFY(alice->notificationsMuted);
    QCOMPARE(alice->nickOverride, QStringLiteral("me here"));
    QCOMPARE(alice->members, QStringList({QStringLiteral("p-1"), QStringLiteral("p-2")}));
    QCOMPARE(alice->createdAt, 1);
    QCOMPARE(alice->lastActivityAt, kAliceAt);
    QCOMPARE(alice->unreadCount, 4);
    QVERIFY(alice->accepting);
    QVERIFY(alice->sending);
    QCOMPARE(alice->chatty, QStringLiteral("away"));
    QCOMPARE(alice->effective, QStringLiteral("online"));
    QVERIFY(alice->waitingForSession);
    QVERIFY(alice->waitingForContact);
    QCOMPARE(alice->chatStartedAt, kStartedAt);
}

void ChatsTest::ListTakesThePresenceItCarries() {
    Rig rig;
    rig.Start(Both());
    rig.Push(wire::kChatPresenceChanged, {{QStringLiteral("chat_id"), Alice()},
                                          {QStringLiteral("accepting"), true},
                                          {QStringLiteral("sending"), true},
                                          {QStringLiteral("chatty"), QStringLiteral("away")},
                                          {QStringLiteral("effective"), QStringLiteral("online")}});
    QVERIFY(rig.Find(Alice())->accepting);
    QCOMPARE(rig.Find(Alice())->effective, QStringLiteral("online"));
    rig.dispatcher.Request(Source::Haoma, wire::kListChats);
    rig.Reply(wire::kListChats, wire::kChatsListed, {{QStringLiteral("chats"), Both()}});
    const em::ChatEntry* alice = rig.Find(Alice());
    QVERIFY(!alice->accepting);
    QVERIFY(!alice->sending);
    QVERIFY(alice->chatty.isEmpty());
    QVERIFY(alice->effective.isEmpty());
}

void ChatsTest::ListDropsAChatNoLongerListed() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, false);
    QCOMPARE(rig.store.timeline.chats.value(Alice()).rows.size(), 1);
    rig.dispatcher.Request(Source::Haoma, wire::kListChats);
    rig.heard.clear();
    rig.Reply(wire::kListChats, wire::kChatsListed, {{QStringLiteral("chats"), QJsonArray{Chat(Bob())}}});
    QCOMPARE(rig.store.chats.rows.size(), 1);
    QVERIFY(rig.Find(Alice()) == nullptr);
    QVERIFY(!rig.store.timeline.chats.contains(Alice()));
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard.last().Has(Part::Timeline));
}

void ChatsTest::PairedPushListsTheChatsAgain() {
    Rig rig;
    rig.Start(QJsonArray{Chat(Bob())});
    rig.outbox.haoma.clear();
    rig.Push(wire::kPeerPaired,
             {{QStringLiteral("peer_id"), AlicePeer()}, {QStringLiteral("source"), QStringLiteral("tor-accept")}});
    QStringList sent;
    for (const QJsonObject& frame : rig.outbox.haoma) {
        sent.append(frame.value(QStringLiteral("type")).toString());
    }
    QCOMPARE(sent, (QStringList{QStringLiteral("list_chats"), QStringLiteral("list_inherited_contacts"),
                                QStringLiteral("invitations_list")}));
    QVERIFY(rig.Find(Alice()) == nullptr);
    rig.Reply(wire::kListChats, wire::kChatsListed, {{QStringLiteral("chats"), Both()}});
    const em::ChatEntry* alice = rig.Find(Alice());
    QVERIFY(alice != nullptr);
    QCOMPARE(alice->peerId, AlicePeer());
}

void ChatsTest::UpdatedReplacesTheRowWholeOrAddsIt() {
    Rig rig;
    rig.Start({Full(Alice()), Chat(Bob(), kBobAt)});
    QJsonObject renamed = Chat(Alice(), kLaterAt);
    renamed.insert(QStringLiteral("label"), QStringLiteral("New name"));
    renamed.insert(QStringLiteral("sending"), true);
    rig.Push(wire::kChatUpdated, {{QStringLiteral("chat"), renamed}});
    const em::ChatEntry* alice = rig.Find(Alice());
    QCOMPARE(alice->label, QStringLiteral("New name"));
    QCOMPARE(alice->lastActivityAt, kLaterAt);
    QVERIFY(alice->sending);
    QVERIFY(!alice->accepting);
    QVERIFY(!alice->notificationsMuted);
    QVERIFY(alice->nickOverride.isEmpty());
    QVERIFY(alice->members.isEmpty());
    rig.Push(wire::kChatUpdated, {{QStringLiteral("chat"), Chat(QStringLiteral("c-new"))}});
    QCOMPARE(rig.store.chats.rows.size(), 3);
}

void ChatsTest::SettingsChangedSetsTheFourFields() {
    Rig rig;
    rig.Start(Both());
    rig.heard.clear();
    rig.Push(wire::kChatSettings, {{QStringLiteral("chat_id"), Alice()},
                                   {QStringLiteral("retention_ttl"), kAMinute},
                                   {QStringLiteral("disable_read_receipts"), true},
                                   {QStringLiteral("notifications_muted"), true},
                                   {QStringLiteral("nick_override"), QStringLiteral("me")}});
    const em::ChatEntry* alice = rig.Find(Alice());
    QCOMPARE(alice->retentionTtl, kAMinute);
    QVERIFY(alice->disableReadReceipts);
    QVERIFY(alice->notificationsMuted);
    QCOMPARE(alice->nickOverride, QStringLiteral("me"));
    QCOMPARE(alice->lastActivityAt, kAliceAt);
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard.last().Has(Part::Chats));
    rig.Push(wire::kChatSettings, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("retention_ttl"), kAMinute}});
    QVERIFY(!alice->disableReadReceipts);
    QVERIFY(!alice->notificationsMuted);
    QVERIFY(alice->nickOverride.isEmpty());
    rig.heard.clear();
    rig.Push(wire::kChatSettings,
             {{QStringLiteral("chat_id"), QStringLiteral("c-gone")}, {QStringLiteral("notifications_muted"), true}});
    QVERIFY(rig.heard.isEmpty());
}

void ChatsTest::MuteSendsTheHeldSettingsWithTheMuteFlipped() {
    Rig rig;
    rig.Start({Full(Alice()), Chat(Bob(), kBobAt)});
    rig.Act(em::person_actions::kMuteChat,
            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("notifications_muted"), false}});
    QCOMPARE(rig.outbox.Of(wire::kSetChatSettings).size(), 1);
    const QJsonObject sent = rig.outbox.Of(wire::kSetChatSettings).last().value(QStringLiteral("payload")).toObject();
    QCOMPARE(sent, QJsonObject({{QStringLiteral("chat_id"), Alice()},
                                {QStringLiteral("retention_ttl"), kAnHour},
                                {QStringLiteral("disable_read_receipts"), true},
                                {QStringLiteral("notifications_muted"), false},
                                {QStringLiteral("nick_override"), QStringLiteral("me here")}}));
    QVERIFY(rig.Find(Alice())->notificationsMuted);
}

void ChatsTest::PeersListedFillsEveryField() {
    Rig rig;
    rig.Start(Both());
    const QJsonObject full{{QStringLiteral("id"), AlicePeer()},
                           {QStringLiteral("chat_id"), Alice()},
                           {QStringLiteral("nick"), QStringLiteral("ally")},
                           {QStringLiteral("alias"), QStringLiteral("Alice")},
                           {QStringLiteral("label"), QStringLiteral("Alice")},
                           {QStringLiteral("last_active_at"), kAliceAt},
                           {QStringLiteral("last_passive_at"), kBobAt},
                           {QStringLiteral("retired_at"), kLaterAt},
                           {QStringLiteral("accepting"), true},
                           {QStringLiteral("sending"), true},
                           {QStringLiteral("chatty"), QStringLiteral("busy")},
                           {QStringLiteral("effective"), QStringLiteral("online")},
                           {QStringLiteral("sibling"), true},
                           {QStringLiteral("unreachable"), true}};
    rig.heard.clear();
    rig.Reply(wire::kListPeers, wire::kPeersListed,
              {{QStringLiteral("peers"), QJsonArray{full, QJsonObject{{QStringLiteral("nick"), QStringLiteral("x")}}}}});
    QCOMPARE(rig.store.contacts.rows.size(), 1);
    QVERIFY(rig.heard.last().Has(Part::Contacts));
    const em::PeerEntry& peer = rig.store.contacts.rows.constFirst();
    QCOMPARE(peer.id, AlicePeer());
    QCOMPARE(peer.chatId, Alice());
    QCOMPARE(peer.nick, QStringLiteral("ally"));
    QCOMPARE(peer.alias, QStringLiteral("Alice"));
    QCOMPARE(peer.label, QStringLiteral("Alice"));
    QCOMPARE(peer.lastActiveAt, kAliceAt);
    QCOMPARE(peer.lastPassiveAt, kBobAt);
    QCOMPARE(peer.retiredAt, kLaterAt);
    QVERIFY(peer.accepting);
    QVERIFY(peer.sending);
    QCOMPARE(peer.chatty, QStringLiteral("busy"));
    QCOMPARE(peer.effective, QStringLiteral("online"));
    QVERIFY(peer.sibling);
    QVERIFY(peer.unreachable);
}

void ChatsTest::PeerPushesKeepTheList() {
    Rig rig;
    rig.Start(Both());
    const auto peer = [](const QString& id, const QString& nick) {
        return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("nick"), nick}, {QStringLiteral("label"), nick}};
    };
    rig.Reply(wire::kListPeers, wire::kPeersListed,
              {{QStringLiteral("peers"), QJsonArray{peer(AlicePeer(), QStringLiteral("ally"))}}});
    rig.Push(wire::kPeerUpdated, {{QStringLiteral("peer"), peer(AlicePeer(), QStringLiteral("al"))}});
    rig.Push(wire::kPeerUpdated, {{QStringLiteral("peer"), peer(PeerOf(Bob()), QStringLiteral("bob"))}});
    QCOMPARE(rig.store.contacts.rows.size(), 2);
    QCOMPARE(rig.store.contacts.rows.constFirst().nick, QStringLiteral("al"));
    rig.Push(wire::kPresenceChanged, {{QStringLiteral("peer_id"), AlicePeer()},
                                      {QStringLiteral("accepting"), true},
                                      {QStringLiteral("chatty"), QStringLiteral("away")},
                                      {QStringLiteral("effective"), QStringLiteral("away")}});
    rig.Push(wire::kPeerLastSeenChanged, {{QStringLiteral("peer_id"), AlicePeer()},
                                          {QStringLiteral("last_active_at"), kLaterAt},
                                          {QStringLiteral("last_passive_at"), kPushedAt}});
    const em::PeerEntry& alice = rig.store.contacts.rows.constFirst();
    QVERIFY(alice.accepting);
    QCOMPARE(alice.chatty, QStringLiteral("away"));
    QCOMPARE(alice.lastActiveAt, kLaterAt);
    QCOMPARE(alice.lastPassiveAt, kPushedAt);
    rig.Push(wire::kPeerDeleted, {{QStringLiteral("peer_id"), AlicePeer()}});
    QCOMPARE(rig.store.contacts.rows.size(), 1);
    QVERIFY(rig.Find(Alice()) == nullptr);
}

void ChatsTest::SafeLockDropsThePeers() {
    Rig rig;
    rig.Start(Both());
    rig.Push(wire::kPeerUpdated,
             {{QStringLiteral("peer"), QJsonObject{{QStringLiteral("id"), AlicePeer()}, {QStringLiteral("nick"), QStringLiteral("a")}}}});
    rig.Mode(keeper::kModeSoftLock);
    QCOMPARE(rig.store.contacts.rows.size(), 1);
    rig.Mode(keeper::kModeSafeLock);
    QVERIFY(rig.store.contacts.rows.isEmpty());
}

void ChatsTest::SetPresenceSendsTheOverrideAndAPush() {
    Rig rig;
    rig.Start(Both());
    rig.Act(em::person_actions::kSetPresence, {{QStringLiteral("state"), QStringLiteral("busy")}});
    QCOMPARE(rig.store.session.selfPresence, QStringLiteral("busy"));
    QCOMPARE(rig.outbox.Of(wire::kSetPresenceOverride).size(), 1);
    QCOMPARE(rig.outbox.Of(wire::kSetPresenceOverride).last().value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("state"), QStringLiteral("busy")}}));
    QCOMPARE(rig.outbox.Of(wire::kPushPresence).size(), 1);
    const QJsonObject push = rig.outbox.Of(wire::kPushPresence).last();
    QVERIFY(push.contains(QStringLiteral("payload")));
    QCOMPARE(push.value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("target"), QString()}}));
}

void ChatsTest::SetPresenceOfAnUnknownWordSendsNothing() {
    Rig rig;
    rig.Start(Both());
    rig.Act(em::person_actions::kSetPresence, {{QStringLiteral("state"), QStringLiteral("asleep")}});
    rig.Act(em::person_actions::kSetPresence, {});
    QVERIFY(rig.store.session.selfPresence.isEmpty());
    QVERIFY(rig.outbox.Of(wire::kSetPresenceOverride).isEmpty());
    QVERIFY(rig.outbox.Of(wire::kPushPresence).isEmpty());
}

void ChatsTest::LockThatStopsHaomaDropsTheBackendStatus() {
    Rig rig;
    rig.Start(Both());
    rig.Push(wire::kBackendStatus,
             {{QStringLiteral("tor"), QJsonObject{{QStringLiteral("unreachable"), true}}}});
    QVERIFY(rig.store.status.backend.torUnreachable);
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(rig.store.status.backend.torUnreachable);
    rig.Mode(keeper::kModeHardLock);
    QVERIFY(!rig.store.status.backend.torUnreachable);
    QCOMPARE(rig.store.status.backendPushes, 1U);
}

void ChatsTest::SetPresenceWhileHaomaIsDownKeepsNothing() {
    Rig rig;
    rig.Start(Both());
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.Act(em::person_actions::kSetPresence, {{QStringLiteral("state"), QStringLiteral("busy")}});
    QVERIFY(rig.store.session.selfPresence.isEmpty());
    QVERIFY(rig.outbox.Of(wire::kSetPresenceOverride).isEmpty());
}

void ChatsTest::LockThatStopsHaomaClearsTheOwnState() {
    Rig rig;
    rig.Start(Both());
    rig.Act(em::person_actions::kSetPresence, {{QStringLiteral("state"), QStringLiteral("away")}});
    rig.Mode(keeper::kModeSoftLock);
    QCOMPARE(rig.store.session.selfPresence, QStringLiteral("away"));
    rig.Mode(keeper::kModeHardLock);
    QVERIFY(rig.store.session.selfPresence.isEmpty());
}

void ChatsTest::MuteOfAChatNotHeldSendsNothing() {
    Rig rig;
    rig.Start(Both());
    rig.Act(em::person_actions::kMuteChat,
            {{QStringLiteral("chat_id"), QStringLiteral("c-gone")}, {QStringLiteral("notifications_muted"), true}});
    rig.Act(em::person_actions::kMuteChat, {{QStringLiteral("notifications_muted"), true}});
    QVERIFY(rig.outbox.Of(wire::kSetChatSettings).isEmpty());
}

void ChatsTest::PushesPatchAHeldChatOnly() {
    Rig rig;
    rig.Start(Both());
    rig.Push(wire::kChatActivityChanged, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("last_activity_at"), kPushedAt}});
    rig.Push(wire::kChatUnreadChanged, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("unread_count"), 4}});
    rig.Push(wire::kChatPresenceChanged, {{QStringLiteral("chat_id"), Alice()},
                                          {QStringLiteral("sending"), true},
                                          {QStringLiteral("chatty"), QStringLiteral("busy")}});
    const em::ChatEntry* alice = rig.Find(Alice());
    QCOMPARE(alice->lastActivityAt, kPushedAt);
    QCOMPARE(alice->unreadCount, 4);
    QVERIFY(alice->sending);
    QVERIFY(!alice->accepting);
    QCOMPARE(alice->chatty, QStringLiteral("busy"));
    const em::ChatsPart before = rig.store.chats;
    rig.heard.clear();
    rig.Push(wire::kChatUnreadChanged,
             {{QStringLiteral("chat_id"), QStringLiteral("c-none")}, {QStringLiteral("unread_count"), 1}});
    QCOMPARE(rig.store.chats, before);
    QVERIFY(rig.heard.isEmpty());
}

void ChatsTest::SaveSendsTheFourFromTheDraft() {
    Rig rig;
    rig.Start({Full(Alice()), Chat(Bob(), kBobAt)});
    const QJsonObject draft{{QStringLiteral("chat_id"), Alice()},
                            {QStringLiteral("retention_ttl"), kAMinute},
                            {QStringLiteral("disable_read_receipts"), false},
                            {QStringLiteral("notifications_muted"), false},
                            {QStringLiteral("nick_override"), QString()}};
    rig.Act(em::person_actions::kSaveChatSettings, draft);
    QCOMPARE(rig.outbox.Of(wire::kSetChatSettings).size(), 1);
    QCOMPARE(rig.outbox.Of(wire::kSetChatSettings).last().value(QStringLiteral("payload")).toObject(), draft);
    QCOMPARE(rig.Find(Alice())->retentionTtl, kAnHour);
}

void ChatsTest::ClearAndDeleteSendTheirChatAction() {
    Rig rig;
    rig.Start(Both());
    rig.Act(em::person_actions::kClearChat, {{QStringLiteral("chat_id"), Alice()}});
    rig.Act(em::person_actions::kDeleteChat, {{QStringLiteral("chat_id"), Bob()}});
    const QList<QJsonObject> sent = rig.outbox.Of(wire::kChatAction);
    QCOMPARE(sent.size(), 2);
    QCOMPARE(sent.at(0).value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("action"), QStringLiteral("clear")}}));
    QCOMPARE(sent.at(1).value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("chat_id"), Bob()}, {QStringLiteral("action"), QStringLiteral("delete")}}));
    QVERIFY(rig.Find(Bob()) != nullptr);
}

void ChatsTest::ChatActionOfAChatNotHeldSendsNothing() {
    Rig rig;
    rig.Start(Both());
    rig.Act(em::person_actions::kClearChat, {{QStringLiteral("chat_id"), QStringLiteral("c-gone")}});
    rig.Act(em::person_actions::kDeleteChat, {});
    QVERIFY(rig.outbox.Of(wire::kChatAction).isEmpty());
}

void ChatsTest::DeleteMessageSendsItsPeerAndTarget() {
    Rig rig;
    const QString group = QStringLiteral("c-group");
    rig.Start({Chat(Alice(), kAliceAt), ChatWithNoPeer(group)});
    QVERIFY(rig.Find(group) != nullptr);
    rig.Act(em::person_actions::kDeleteMessage,
            {{QStringLiteral("chat_id"), group}, {QStringLiteral("msg_id"), QStringLiteral("m2")}});
    QVERIFY(rig.outbox.Of(wire::kSendDelete).isEmpty());
    rig.Act(em::person_actions::kDeleteMessage,
            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), QStringLiteral("m2")}});
    rig.Act(em::person_actions::kDeleteMessage,
            {{QStringLiteral("chat_id"), QStringLiteral("c-gone")}, {QStringLiteral("msg_id"), QStringLiteral("m2")}});
    rig.Act(em::person_actions::kDeleteMessage, {{QStringLiteral("chat_id"), Alice()}});
    const QList<QJsonObject> sent = rig.outbox.Of(wire::kSendDelete);
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.at(0).value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("peer_id"), AlicePeer()}, {QStringLiteral("target_msg_id"), QStringLiteral("m2")}}));
}

void ChatsTest::ReactTogglesAgainstMyReaction() {
    Rig rig;
    const QString group = QStringLiteral("c-group");
    rig.Start({Chat(Alice(), kAliceAt), ChatWithNoPeer(group)});
    const QString thumb = QStringLiteral("👍");
    const QString heart = QStringLiteral("❤️");
    em::Reactions& reactions = rig.store.timeline.chats[Alice()].reactions;
    reactions[QStringLiteral("m2")][QString()] = {.emoji = thumb, .at = 1};
    reactions[QStringLiteral("m3")][AlicePeer()] = {.emoji = thumb, .at = 1};
    const auto react = [&rig](const QString& chatId, const QString& msgId, const QString& emoji) {
        rig.Act(em::person_actions::kReact, {{QStringLiteral("chat_id"), chatId},
                                             {QStringLiteral("msg_id"), msgId},
                                             {QStringLiteral("emoji"), emoji}});
    };
    react(group, QStringLiteral("m2"), thumb);
    react(Alice(), QStringLiteral("m2"), QString());
    QVERIFY(rig.outbox.Of(wire::kSendReaction).isEmpty());
    react(Alice(), QStringLiteral("m2"), thumb);
    react(Alice(), QStringLiteral("m2"), heart);
    react(Alice(), QStringLiteral("m3"), thumb);
    const QList<QJsonObject> sent = rig.outbox.Of(wire::kSendReaction);
    QCOMPARE(sent.size(), 3);
    const auto body = [](const QString& msgId, const QString& emoji) {
        return QJsonObject({{QStringLiteral("peer_id"), AlicePeer()},
                            {QStringLiteral("target_msg_id"), msgId},
                            {QStringLiteral("emoji"), emoji}});
    };
    QCOMPARE(sent.at(0).value(QStringLiteral("payload")).toObject(), body(QStringLiteral("m2"), QString()));
    QCOMPARE(sent.at(1).value(QStringLiteral("payload")).toObject(), body(QStringLiteral("m2"), heart));
    QCOMPARE(sent.at(2).value(QStringLiteral("payload")).toObject(), body(QStringLiteral("m3"), thumb));
}

void ChatsTest::DeletedDropsTheChatAndClosesIt() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, true);
    rig.Push(wire::kChatDeleted, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(rig.Find(Alice()) == nullptr);
    QVERIFY(!rig.store.timeline.chats.contains(Alice()));
    QVERIFY(!rig.store.timeline.paging.contains(Alice()));
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QVERIFY(rig.Find(Bob()) != nullptr);
}

void ChatsTest::PeerDeletedDropsItsChats() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Bob());
    rig.Push(wire::kPeerDeleted, {{QStringLiteral("peer_id"), BobPeer()}});
    QVERIFY(rig.Find(Bob()) == nullptr);
    QVERIFY(rig.Find(Alice()) != nullptr);
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QVERIFY(rig.heard.last().Has(Part::Chats));
    QVERIFY(rig.heard.last().Has(Part::Timeline));
}

void ChatsTest::ClearedDropsTheRowsAndKeepsTheChat() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, false);
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(rig.store.timeline.chats.value(Alice()).rows.isEmpty());
    QVERIFY(rig.store.timeline.paging.value(Alice()).hasMore);
    QVERIFY(rig.Find(Alice()) != nullptr);
    QCOMPARE(rig.store.timeline.openChat, Alice());
}

void ChatsTest::SelectOpensAndAsksTheNewestPage() {
    Rig rig;
    rig.Start(Both());
    rig.heard.clear();
    rig.Select(Alice());
    QCOMPARE(rig.store.timeline.openChat, Alice());
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard.last().Has(Part::Timeline));
    QCOMPARE(rig.Pages(), 1);
    const QJsonObject page = rig.LastPage();
    QCOMPARE(page.value(QStringLiteral("peer_id")).toString(), AlicePeer());
    QCOMPARE(page.value(QStringLiteral("limit")).toInt(), em::chats::kPageRows);
    QVERIFY(!page.contains(QStringLiteral("before_display_ts")));
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::Head);
}

void ChatsTest::SelectOfAChatNotHeldSendsNothing() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {}, false);
    rig.Select(QStringLiteral("c-none"));
    QCOMPARE(rig.Pages(), 1);
    QCOMPARE(rig.store.timeline.openChat, Alice());
}

void ChatsTest::SelectWhileAPageIsOutAsksNothing() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Select(Bob());
    rig.Select(Alice());
    QCOMPARE(rig.Pages(), 2);
    QCOMPARE(rig.store.timeline.openChat, Alice());
    rig.Page(BobPeer(), {}, false);
    QCOMPARE(rig.Out(Bob()), em::ChatPaging::Out::None);
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::Head);
}

void ChatsTest::SelectWhileNotConnectedLeavesNoPageOut() {
    Rig rig;
    rig.Start(Both());
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.Select(Alice());
    QCOMPARE(rig.store.timeline.openChat, Alice());
    QCOMPARE(rig.Pages(), 0);
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
}

void ChatsTest::ChatWithNoPeerGetsNoPage() {
    Rig rig;
    rig.Start({ChatWithNoPeer(Alice())});
    rig.Select(Alice());
    QCOMPARE(rig.store.timeline.openChat, Alice());
    QCOMPARE(rig.Pages(), 0);
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
}

void ChatsTest::OlderAsksBelowTheOldestRowPlusOne() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Older(Alice());
    QCOMPARE(rig.Pages(), 1);
    rig.Page(AlicePeer(), {Event(Alice(), 3, kNewerTs), Event(Alice(), 2, kSameTs), Event(Alice(), 1, kSameTs)}, true);
    rig.Older(Alice());
    QCOMPARE(rig.Pages(), 2);
    QCOMPARE(rig.LastPage().value(QStringLiteral("before_display_ts")).toInteger(), kSameTs + 1);
    QCOMPARE(rig.LastPage().value(QStringLiteral("peer_id")).toString(), AlicePeer());
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::Older);
}

void ChatsTest::OlderForAChatNotOpenIsDropped() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, true);
    rig.Older(Bob());
    rig.Older(QString());
    QCOMPARE(rig.Pages(), 1);
}

void ChatsTest::NewestPageSaysWhetherMoreAreLeft() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, false);
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
    QVERIFY(!rig.store.timeline.paging.value(Alice()).hasMore);
    rig.Older(Alice());
    QCOMPARE(rig.Pages(), 1);
}

void ChatsTest::OlderPageThatAddsNoRowStops() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 2, kSameTs), Event(Alice(), 1, kSameTs)}, true);
    rig.Older(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 2, kSameTs), Event(Alice(), 1, kSameTs)}, true);
    QVERIFY(!rig.store.timeline.paging.value(Alice()).hasMore);
    rig.Older(Alice());
    QCOMPARE(rig.Pages(), 2);
}

void ChatsTest::RefusedPageClearsOnlyItsChat() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Select(Bob());
    const QString aliceId = rig.outbox.Of(wire::kListTimeline).first().value(QStringLiteral("id")).toString();
    rig.Frame(wire::kError, aliceId, {{QStringLiteral("code"), QStringLiteral("storage_error")}});
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
    QCOMPARE(rig.Out(Bob()), em::ChatPaging::Out::Head);
    rig.Page(BobPeer(), {Event(Bob(), 1, kTs)}, false);
    QCOMPARE(rig.store.timeline.chats.value(Bob()).rows.size(), 1);
    QCOMPARE(rig.Out(Bob()), em::ChatPaging::Out::None);
}

void ChatsTest::LatePageOfAChatAskedAgainIsDropped() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    const QString first = rig.outbox.Of(wire::kListTimeline).last().value(QStringLiteral("id")).toString();
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Alice()}});
    rig.Select(Alice());
    QCOMPARE(rig.Pages(), 2);
    rig.Frame(wire::kTimelinePage, first,
              {{QStringLiteral("peer_id"), AlicePeer()},
               {QStringLiteral("events"), QJsonArray{Event(Alice(), 1, kTs)}},
               {QStringLiteral("has_more"), false}});
    QVERIFY(rig.store.timeline.chats.value(Alice()).rows.isEmpty());
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::Head);
    rig.Page(AlicePeer(), {Event(Alice(), 2, kSameTs)}, false);
    QCOMPARE(rig.store.timeline.chats.value(Alice()).rows.size(), 1);
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
}

void ChatsTest::LatePageOfAClearedChatIsDropped() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Alice()}});
    rig.heard.clear();
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, false);
    QVERIFY(rig.store.timeline.chats.value(Alice()).rows.isEmpty());
    QVERIFY(rig.heard.isEmpty());
}

void ChatsTest::NewestPageAboveAGapDropsTheOlderRows() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, true);
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.System(em::system_events::kHaomaConnectionMade);
    rig.Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    rig.Push(wire::kTimelineEvent, {{QStringLiteral("event"), Event(Alice(), 4, kPushedAt)}});
    rig.Page(AlicePeer(), {Event(Alice(), 3, kNewerTs), Event(Alice(), 2, kSameTs)}, true);
    const QList<em::TimelineRow>& rows = rig.store.timeline.chats.value(Alice()).rows;
    QCOMPARE(rows.size(), 3);
    QCOMPARE(rows.first().displayTs, kSameTs);
    QCOMPARE(rows.last().displayTs, kPushedAt);
    rig.Older(Alice());
    QCOMPARE(rig.LastPage().value(QStringLiteral("before_display_ts")).toInteger(), kSameTs + 1);
}

void ChatsTest::NewestPageThatOverlapsKeepsTheRows() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 2, kSameTs), Event(Alice(), 1, kTs)}, true);
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 3, kNewerTs), Event(Alice(), 2, kSameTs)}, true);
    QCOMPARE(rig.store.timeline.chats.value(Alice()).rows.size(), 3);
}

void ChatsTest::ListWithAChatTwiceKeepsOne() {
    Rig rig;
    rig.Start({Chat(Alice()), Chat(Alice()), Chat(Bob())});
    QCOMPARE(rig.store.chats.rows.size(), 2);
}

void ChatsTest::RefusedPageLeavesNoPageOut() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, true);
    rig.Older(Alice());
    rig.heard.clear();
    rig.Reply(wire::kListTimeline, wire::kError, {{QStringLiteral("code"), QStringLiteral("storage_error")}});
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
    QCOMPARE(rig.heard.size(), 1);
    rig.Older(Alice());
    QCOMPARE(rig.Pages(), 3);
}

void ChatsTest::WelcomeAsksTheOpenChatsNewestPageAgain() {
    Rig rig;
    rig.Start(Both());
    QCOMPARE(rig.Pages(), 0);
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, true);
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.System(em::system_events::kHaomaConnectionMade);
    rig.Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    QCOMPARE(rig.Pages(), 2);
    QVERIFY(!rig.LastPage().contains(QStringLiteral("before_display_ts")));
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::Head);
}

void ChatsTest::ConnectionLostLeavesNoPageOut() {
    Rig rig;
    rig.Start(Both());
    rig.Select(Alice());
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::Head);
    rig.System(em::system_events::kHaomaConnectionLost);
    QCOMPARE(rig.Out(Alice()), em::ChatPaging::Out::None);
}

void ChatsTest::EveryLockClosesTheOpenChat() {
    Rig rig;
    rig.Mode(keeper::kModeUnlocked);
    rig.Start(Both());
    rig.Select(Alice());
    rig.Page(AlicePeer(), {Event(Alice(), 1, kTs)}, true);
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QCOMPARE(rig.store.chats.rows.size(), 2);
    QCOMPARE(rig.store.timeline.chats.value(Alice()).rows.size(), 1);
}

void ChatsTest::SafeLockDropsTheChatList() {
    Rig rig;
    rig.Mode(keeper::kModeUnlocked);
    rig.Start(Both());
    rig.Select(Alice());
    rig.Mode(keeper::kModeSafeLock);
    QVERIFY(rig.store.chats.rows.isEmpty());
    QVERIFY(rig.store.timeline.paging.isEmpty());
    QVERIFY(!rig.store.timeline.pageAsk);
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QVERIFY(rig.heard.last().Has(Part::Chats));
}

QTEST_GUILESS_MAIN(ChatsTest)
#include "chats_test.moc"
