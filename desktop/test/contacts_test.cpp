
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>

#include <string_view>

#include "src/core/contacts.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace ct = haoma::desktop::contacts;
using em::ContactFingerprint;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Alice() { return QStringLiteral("p-alice"); }
QString Bob() { return QStringLiteral("p-bob"); }
QString AliceChat() { return QStringLiteral("c-alice"); }
QString BobChat() { return QStringLiteral("c-bob"); }

QString Hex() { return QStringLiteral("05a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90"); }

constexpr qint64 kNow = 2'000'000'000;
constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 60 * kMinute;
constexpr qint64 kDay = 24 * kHour;
constexpr qint64 kMonth = 30 * kDay;
constexpr qint64 kYear = 365 * kDay;
constexpr qint64 kRetiredAt = 5;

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
    [[nodiscard]] QJsonObject LastPayload(std::string_view type) const {
        return Of(type).last().value(QStringLiteral("payload")).toObject();
    }
    [[nodiscard]] QString LastId(std::string_view type) const {
        return Of(type).last().value(QStringLiteral("id")).toString();
    }

    QList<QJsonObject> haoma;
};

QJsonObject Peer(const QString& id, const QString& nick) {
    return {{QStringLiteral("id"), id}, {QStringLiteral("nick"), nick}, {QStringLiteral("label"), nick}};
}

QJsonObject Chat(const QString& chatId, const QString& peerId) {
    return {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("peer_id"), peerId}};
}

struct Rig {
    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    void Push(std::string_view type, const QJsonObject& payload) { Frame(type, {}, payload); }
    void Reply(std::string_view request, std::string_view type, const QJsonObject& payload) {
        Frame(type, outbox.LastId(request), payload);
    }
    void Refuse(std::string_view request, const QString& code) {
        Frame(wire::kError, outbox.LastId(request),
              {{QStringLiteral("code"), code}, {QStringLiteral("message"), QStringLiteral("no")}});
    }
    void Act(std::string_view action, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::Person, action, args);
    }
    void ActOn(std::string_view action, const QString& peerId) { Act(action, {{QStringLiteral("peer_id"), peerId}}); }
    void System(std::string_view event) { dispatcher.OnAction(Source::System, event); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Start() {
        System(em::system_events::kHaomaConnectionMade);
        Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Reply(wire::kListChats, wire::kChatsListed, {{QStringLiteral("chats"), QJsonArray{Chat(AliceChat(), Alice())}}});
        Reply(wire::kListPeers, wire::kPeersListed,
              {{QStringLiteral("peers"), QJsonArray{Peer(Alice(), QStringLiteral("ally")), Peer(Bob(), QStringLiteral("bob"))}}});
    }
    [[nodiscard]] qsizetype Sent(std::string_view type) const { return outbox.Of(type).size(); }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

em::PeerEntry Row(const char* id) {
    em::PeerEntry peer;
    peer.id = QString::fromUtf8(id);
    return peer;
}

}  

class ContactsTest : public QObject {
    Q_OBJECT

   private slots:
    void ListFillsTheTrustFields();
    void DrawLeavesOutMyOwnDevices();
    void NameFallsBackAsThePhones();
    void ToneFollowsThePhonesOrder();
    void AgoFollowsThePhonesLadder();
    void SeenLineAsThePhones();
    void WarningOnlyForALiveUnreachableContact();
    void FingerprintIsElevenGroupsOfSix();
    void OpenChatOfAHeldChatOpensItAtOnce();
    void OpenChatWithNoChatAsksEnsureAndItsAnswerOpensIt();
    void SelectBeforeTheAnswerOpensNothing();
    void RefusedEnsureOpensNothing();
    void OpenChatOfARetiredOrUnknownContactSendsNothing();
    void OpenChatWhileNotConnectedSendsNothing();
    void OpenPageAsksTheFingerprintAndTakesItsAnswer();
    void AnswerOfAnEarlierOpenIsDropped();
    void RefusedOrNotConnectedFingerprintIsUnavailable();
    void AliasGoesOutAndItsAnswerTakesTheRow();
    void RefusedAliasLeavesItsSentence();
    void VerifiedAskedIsTheNewestOut();
    void RetiredContactTakesNoAliasOrUnpair();
    void UnpairAndDeleteSendTheirPeerAction();
    void ConnectionLostRefusesWhatIsOut();
    void SafeLockDropsThePagesState();
    void SecondPairingOpensThePersonsChat();
    void LaterAnswerDropsTheRefusal();
    void DeletedContactsPageStateGoes();
};

void ContactsTest::ListFillsTheTrustFields() {
    Rig rig;
    rig.Start();
    QJsonObject full = Peer(Alice(), QStringLiteral("ally"));
    full.insert(QStringLiteral("verified"), true);
    full.insert(QStringLiteral("blocked"), true);
    full.insert(QStringLiteral("fingerprint"), Hex());
    rig.Push(wire::kPeerUpdated, {{QStringLiteral("peer"), full}});
    const em::PeerEntry* alice = nullptr;
    for (const em::PeerEntry& peer : rig.store.contacts.rows) {
        alice = peer.id == Alice() ? &peer : alice;
    }
    QVERIFY(alice != nullptr);
    if (alice != nullptr) {
        QVERIFY(alice->verified);
        QVERIFY(alice->blocked);
        QCOMPARE(alice->fingerprint, Hex());
    }
}

void ContactsTest::DrawLeavesOutMyOwnDevices() {
    em::PeerEntry laptop = Row("p-laptop");
    laptop.sibling = true;
    const QList<em::PeerEntry> drawn = ct::ToDraw({Row("p-zed"), laptop, Row("p-amy")});
    QCOMPARE(drawn.size(), 2);
    QCOMPARE(drawn.at(0).id, QStringLiteral("p-zed"));
    QCOMPARE(drawn.at(1).id, QStringLiteral("p-amy"));
}

void ContactsTest::NameFallsBackAsThePhones() {
    em::PeerEntry peer = Row("k3f9a2c7e15b");
    QCOMPARE(ct::Name(peer), QStringLiteral("k3f9a2c7"));
    QVERIFY(ct::Unnamed(peer));
    peer.nick = QStringLiteral("ally");
    QCOMPARE(ct::Name(peer), QStringLiteral("ally"));
    QVERIFY(!ct::Unnamed(peer));
    peer.alias = QStringLiteral("Alice");
    QCOMPARE(ct::Name(peer), QStringLiteral("Alice"));
    peer.label = QStringLiteral("Al");
    QCOMPARE(ct::Name(peer), QStringLiteral("Al"));
    peer.retiredAt = kRetiredAt;
    QCOMPARE(ct::Name(peer), QStringLiteral("Al (retired)"));
}

void ContactsTest::ToneFollowsThePhonesOrder() {
    em::PeerEntry peer = Row("p-x");
    QCOMPARE(ct::NameTone(peer), ct::Tone::Unnamed);
    peer.nick = QStringLiteral("x");
    QCOMPARE(ct::NameTone(peer), ct::Tone::Plain);
    peer.chatty = QStringLiteral("away");
    QCOMPARE(ct::NameTone(peer), ct::Tone::Away);
    peer.chatty = QStringLiteral("available");
    QCOMPARE(ct::NameTone(peer), ct::Tone::Available);
    peer.chatty = QStringLiteral("busy");
    QCOMPARE(ct::NameTone(peer), ct::Tone::Busy);
    peer.unreachable = true;
    QCOMPARE(ct::NameTone(peer), ct::Tone::Unreachable);
    peer.retiredAt = kRetiredAt;
    QCOMPARE(ct::NameTone(peer), ct::Tone::Retired);
}

void ContactsTest::AgoFollowsThePhonesLadder() {
    QCOMPARE(ct::Ago(kNow, 0), QStringLiteral("—"));
    QCOMPARE(ct::Ago(kNow, kNow + kHour), QStringLiteral("now"));
    QCOMPARE(ct::Ago(kNow, kNow - (kMinute - 1)), QStringLiteral("now"));
    QCOMPARE(ct::Ago(kNow, kNow - (3 * kMinute)), QStringLiteral("3min"));
    QCOMPARE(ct::Ago(kNow, kNow - ((5 * kHour) + kMinute)), QStringLiteral("5h"));
    QCOMPARE(ct::Ago(kNow, kNow - ((3 * kDay) + (4 * kHour))), QStringLiteral("3d4h"));
    QCOMPARE(ct::Ago(kNow, kNow - (kMonth + (7 * kDay))), QStringLiteral("1m7d"));
    QCOMPARE(ct::Ago(kNow, kNow - ((2 * kYear) + (3 * kMonth))), QStringLiteral("2y3m"));
}

void ContactsTest::SeenLineAsThePhones() {
    em::PeerEntry peer = Row("p-x");
    QCOMPARE(ct::SeenLine(peer, kNow), QString());
    peer.lastPassiveAt = kNow - (3 * kMinute);
    QCOMPARE(ct::SeenLine(peer, kNow), QStringLiteral("act:— · psv:3min"));
    constexpr qint64 kFiveHours = 5 * kHour;
    peer.lastActiveAt = kNow - kFiveHours;
    QCOMPARE(ct::SeenLine(peer, kNow), QStringLiteral("act:5h · psv:3min"));
    peer.retiredAt = kRetiredAt;
    QCOMPARE(ct::SeenLine(peer, kNow), QStringLiteral("retired"));
}

void ContactsTest::WarningOnlyForALiveUnreachableContact() {
    em::PeerEntry peer = Row("p-x");
    QVERIFY(ct::WarningFor(peer).isEmpty());
    peer.unreachable = true;
    QCOMPARE(ct::WarningFor(peer), QString::fromUtf8(ct::kUnreachableWarning));
    peer.retiredAt = kRetiredAt;
    QVERIFY(ct::WarningFor(peer).isEmpty());
}

void ContactsTest::FingerprintIsElevenGroupsOfSix() {
    const QString grouped = ct::Grouped(Hex());
    const QStringList groups = grouped.split(QLatin1Char(' '));
    QCOMPARE(groups.size(), 11);
    for (const QString& group : groups) {
        QCOMPARE(group.size(), 6);
    }
    QCOMPARE(groups.join(QString()), Hex());
    ContactFingerprint print{.peerId = Alice(), .state = ContactFingerprint::State::Loading, .hex = {}, .requestId = {}};
    QCOMPARE(ct::FingerprintText(print), QStringLiteral("(loading…)"));
    print.state = ContactFingerprint::State::Unavailable;
    QCOMPARE(ct::FingerprintText(print), QStringLiteral("(unavailable)"));
    print.state = ContactFingerprint::State::Ready;
    QCOMPARE(ct::FingerprintText(print), QStringLiteral("(no session yet — exchange a message first)"));
    QVERIFY(!ct::FingerprintShown(print));
    print.hex = Hex();
    QCOMPARE(ct::FingerprintText(print), grouped);
    QVERIFY(ct::FingerprintShown(print));
}

void ContactsTest::OpenChatOfAHeldChatOpensItAtOnce() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactChat, Alice());
    QCOMPARE(rig.Sent(wire::kEnsureChat), 0);
    QCOMPARE(rig.store.timeline.openChat, AliceChat());
    QCOMPARE(rig.Sent(wire::kListTimeline), 1);
    QCOMPARE(rig.outbox.LastPayload(wire::kListTimeline).value(QStringLiteral("peer_id")).toString(), Alice());
    QVERIFY(rig.store.contacts.opening.isEmpty());
}

void ContactsTest::OpenChatWithNoChatAsksEnsureAndItsAnswerOpensIt() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    QCOMPARE(rig.Sent(wire::kEnsureChat), 1);
    QCOMPARE(rig.outbox.LastPayload(wire::kEnsureChat), QJsonObject({{QStringLiteral("peer_id"), Bob()}}));
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QCOMPARE(rig.Sent(wire::kListTimeline), 0);
    rig.Reply(wire::kEnsureChat, wire::kChatEnsured,
              {{QStringLiteral("peer"), Peer(Bob(), QStringLiteral("bob"))}, {QStringLiteral("chat"), Chat(BobChat(), Bob())}});
    QCOMPARE(rig.store.chats.rows.size(), 2);
    QCOMPARE(rig.store.timeline.openChat, BobChat());
    QCOMPARE(rig.Sent(wire::kListTimeline), 1);
    QCOMPARE(rig.outbox.LastPayload(wire::kListTimeline).value(QStringLiteral("peer_id")).toString(), Bob());
    QVERIFY(rig.store.contacts.opening.isEmpty());
    QVERIFY(rig.store.contacts.openingId.isEmpty());
}

void ContactsTest::SelectBeforeTheAnswerOpensNothing() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    rig.Act(em::person_actions::kSelectChat, {{QStringLiteral("chat_id"), AliceChat()}});
    QVERIFY(rig.store.contacts.opening.isEmpty());
    rig.Reply(wire::kEnsureChat, wire::kChatEnsured,
              {{QStringLiteral("peer"), Peer(Bob(), QStringLiteral("bob"))}, {QStringLiteral("chat"), Chat(BobChat(), Bob())}});
    QCOMPARE(rig.store.chats.rows.size(), 2);
    QCOMPARE(rig.store.timeline.openChat, AliceChat());
}

void ContactsTest::RefusedEnsureOpensNothing() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    const QString first = rig.outbox.LastId(wire::kEnsureChat);
    rig.Refuse(wire::kEnsureChat, QStringLiteral("internal"));
    QVERIFY(rig.store.contacts.opening.isEmpty());
    rig.Frame(wire::kChatEnsured, first,
              {{QStringLiteral("peer"), Peer(Bob(), QStringLiteral("bob"))}, {QStringLiteral("chat"), Chat(BobChat(), Bob())}});
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    const QString left = rig.outbox.LastId(wire::kEnsureChat);
    rig.ActOn(em::person_actions::kOpenContactChat, Alice());
    rig.Frame(wire::kChatEnsured, left,
              {{QStringLiteral("peer"), Peer(Bob(), QStringLiteral("bob"))}, {QStringLiteral("chat"), Chat(BobChat(), Bob())}});
    QCOMPARE(rig.store.chats.rows.size(), 2);
    QCOMPARE(rig.store.timeline.openChat, AliceChat());
}

void ContactsTest::OpenChatOfARetiredOrUnknownContactSendsNothing() {
    Rig rig;
    rig.Start();
    QJsonObject retired = Peer(Bob(), QStringLiteral("bob"));
    retired.insert(QStringLiteral("retired_at"), kRetiredAt);
    rig.Push(wire::kPeerUpdated, {{QStringLiteral("peer"), retired}});
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    rig.ActOn(em::person_actions::kOpenContactChat, QStringLiteral("p-nobody"));
    QCOMPARE(rig.Sent(wire::kEnsureChat), 0);
    QVERIFY(rig.store.contacts.opening.isEmpty());
    QVERIFY(rig.store.timeline.openChat.isEmpty());
}

void ContactsTest::OpenChatWhileNotConnectedSendsNothing() {
    Rig rig;
    rig.Start();
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    QCOMPARE(rig.Sent(wire::kEnsureChat), 0);
    QVERIFY(rig.store.contacts.opening.isEmpty());
}

void ContactsTest::OpenPageAsksTheFingerprintAndTakesItsAnswer() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    QCOMPARE(rig.Sent(wire::kGetPeerFingerprint), 1);
    QCOMPARE(rig.outbox.LastPayload(wire::kGetPeerFingerprint), QJsonObject({{QStringLiteral("peer_id"), Alice()}}));
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Loading);
    QCOMPARE(rig.store.contacts.fingerprint.peerId, Alice());
    rig.Reply(wire::kGetPeerFingerprint, wire::kPeerFingerprint,
              {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("fingerprint"), Hex()}});
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Ready);
    QCOMPARE(rig.store.contacts.fingerprint.hex, Hex());
}

void ContactsTest::AnswerOfAnEarlierOpenIsDropped() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    const QString aliceAsk = rig.outbox.LastId(wire::kGetPeerFingerprint);
    rig.ActOn(em::person_actions::kOpenContactPage, Bob());
    rig.Frame(wire::kPeerFingerprint, aliceAsk, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("fingerprint"), Hex()}});
    QCOMPARE(rig.store.contacts.fingerprint.peerId, Bob());
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Loading);
    rig.Reply(wire::kGetPeerFingerprint, wire::kPeerFingerprint,
              {{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("fingerprint"), QString()}});
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Ready);
    QVERIFY(rig.store.contacts.fingerprint.hex.isEmpty());
}

void ContactsTest::RefusedOrNotConnectedFingerprintIsUnavailable() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    rig.Refuse(wire::kGetPeerFingerprint, QStringLiteral("internal"));
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Unavailable);
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.ActOn(em::person_actions::kOpenContactPage, Bob());
    QCOMPARE(rig.Sent(wire::kGetPeerFingerprint), 1);
    QCOMPARE(rig.store.contacts.fingerprint.peerId, Bob());
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Unavailable);
}

void ContactsTest::AliasGoesOutAndItsAnswerTakesTheRow() {
    Rig rig;
    rig.Start();
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}});
    QCOMPARE(rig.outbox.LastPayload(wire::kSetAlias),
             QJsonObject({{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}}));
    QCOMPARE(rig.store.contacts.asks.size(), 1);
    QJsonObject row = Peer(Alice(), QStringLiteral("ally"));
    row.insert(QStringLiteral("alias"), QStringLiteral("Al"));
    rig.Reply(wire::kSetAlias, wire::kAliasUpdated, {{QStringLiteral("peer"), row}});
    QVERIFY(rig.store.contacts.asks.isEmpty());
    QCOMPARE(rig.store.contacts.rows.constFirst().alias, QStringLiteral("Al"));
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QString()}});
    QCOMPARE(rig.outbox.LastPayload(wire::kSetAlias).value(QStringLiteral("alias")).toString(), QString());
}

void ContactsTest::RefusedAliasLeavesItsSentence() {
    Rig rig;
    rig.Start();
    const QJsonObject args{{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}};
    rig.Act(em::person_actions::kSaveAlias, args);
    rig.Refuse(wire::kSetAlias, QStringLiteral("internal"));
    QCOMPARE(ct::RefusalOf(rig.store, Alice(), wire::kSetAlias), QStringLiteral("Not saved. Try again."));
    QVERIFY(ct::RefusalOf(rig.store, Bob(), wire::kSetAlias).isEmpty());
    QVERIFY(rig.store.contacts.asks.isEmpty());
    rig.Act(em::person_actions::kSaveAlias, args);
    QVERIFY(ct::RefusalOf(rig.store, Alice(), wire::kSetAlias).isEmpty());
    rig.Refuse(wire::kSetAlias, QStringLiteral("store_read_failed"));
    QCOMPARE(ct::RefusalOf(rig.store, Alice(), wire::kSetAlias),
             QStringLiteral("Saved. The page shows it after the next change."));
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    QVERIFY(ct::RefusalOf(rig.store, Alice(), wire::kSetAlias).isEmpty());
}

void ContactsTest::VerifiedAskedIsTheNewestOut() {
    Rig rig;
    rig.Start();
    QVERIFY(!ct::VerifiedAsked(rig.store, Alice()).has_value());
    rig.Act(em::person_actions::kVerifyContact, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), true}});
    QCOMPARE(rig.outbox.LastPayload(wire::kSetPeerVerified),
             QJsonObject({{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), true}}));
    const QString first = rig.outbox.LastId(wire::kSetPeerVerified);
    rig.Act(em::person_actions::kVerifyContact, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), false}});
    QCOMPARE(ct::VerifiedAsked(rig.store, Alice()), std::optional<bool>(false));
    QJsonObject row = Peer(Alice(), QStringLiteral("ally"));
    row.insert(QStringLiteral("verified"), true);
    rig.Frame(wire::kPeerVerified, first, {{QStringLiteral("peer"), row}});
    QCOMPARE(ct::VerifiedAsked(rig.store, Alice()), std::optional<bool>(false));
    rig.Reply(wire::kSetPeerVerified, wire::kPeerVerified, {{QStringLiteral("peer"), Peer(Alice(), QStringLiteral("ally"))}});
    QVERIFY(!ct::VerifiedAsked(rig.store, Alice()).has_value());
    QVERIFY(!rig.store.contacts.rows.constFirst().verified);
}

void ContactsTest::RetiredContactTakesNoAliasOrUnpair() {
    Rig rig;
    rig.Start();
    QJsonObject retired = Peer(Bob(), QStringLiteral("bob"));
    retired.insert(QStringLiteral("retired_at"), kRetiredAt);
    rig.Push(wire::kPeerUpdated, {{QStringLiteral("peer"), retired}});
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("alias"), QStringLiteral("B")}});
    rig.Act(em::person_actions::kVerifyContact, {{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("verified"), true}});
    rig.ActOn(em::person_actions::kUnpair, Bob());
    QCOMPARE(rig.Sent(wire::kSetAlias), 0);
    QCOMPARE(rig.Sent(wire::kPeerAction), 0);
    QCOMPARE(rig.Sent(wire::kSetPeerVerified), 1);
    rig.ActOn(em::person_actions::kDeletePeer, Bob());
    QCOMPARE(rig.outbox.LastPayload(wire::kPeerAction),
             QJsonObject({{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("action"), QStringLiteral("delete")}}));
}

void ContactsTest::SecondPairingOpensThePersonsChat() {
    Rig rig;
    rig.Start();
    QJsonObject second = Peer(QStringLiteral("p-alice2"), QStringLiteral("ally"));
    second.insert(QStringLiteral("chat_id"), AliceChat());
    rig.Push(wire::kPeerUpdated, {{QStringLiteral("peer"), second}});
    rig.ActOn(em::person_actions::kOpenContactChat, QStringLiteral("p-alice2"));
    QCOMPARE(rig.Sent(wire::kEnsureChat), 0);
    QCOMPARE(rig.store.timeline.openChat, AliceChat());
}

void ContactsTest::LaterAnswerDropsTheRefusal() {
    Rig rig;
    rig.Start();
    rig.Act(em::person_actions::kVerifyContact, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), true}});
    const QString first = rig.outbox.LastId(wire::kSetPeerVerified);
    rig.Act(em::person_actions::kVerifyContact, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), false}});
    rig.Frame(wire::kError, first, {{QStringLiteral("code"), QStringLiteral("internal")}});
    QVERIFY(!ct::RefusalOf(rig.store, Alice(), wire::kSetPeerVerified).isEmpty());
    rig.Reply(wire::kSetPeerVerified, wire::kPeerVerified, {{QStringLiteral("peer"), Peer(Alice(), QStringLiteral("ally"))}});
    QVERIFY(ct::RefusalOf(rig.store, Alice(), wire::kSetPeerVerified).isEmpty());
}

void ContactsTest::DeletedContactsPageStateGoes() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    rig.Reply(wire::kGetPeerFingerprint, wire::kPeerFingerprint,
              {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("fingerprint"), Hex()}});
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}});
    rig.Refuse(wire::kSetAlias, QStringLiteral("internal"));
    rig.Push(wire::kPeerDeleted, {{QStringLiteral("peer_id"), Alice()}});
    QCOMPARE(rig.store.contacts.fingerprint, em::ContactFingerprint{});
    QVERIFY(rig.store.contacts.refusals.isEmpty());
    rig.Push(wire::kPeerDeleted, {{QStringLiteral("peer_id"), Bob()}});
    QVERIFY(rig.store.contacts.rows.isEmpty());
    rig.store.contacts.refusals.append(em::ContactRefusal{.peerId = Bob(), .request = Word(wire::kSetAlias), .reason = {}});
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.store.contacts, em::ContactsPart{});
}

void ContactsTest::UnpairAndDeleteSendTheirPeerAction() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kUnpair, Alice());
    QCOMPARE(rig.outbox.LastPayload(wire::kPeerAction),
             QJsonObject({{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("action"), QStringLiteral("retire")}}));
    rig.ActOn(em::person_actions::kDeletePeer, Alice());
    QCOMPARE(rig.outbox.LastPayload(wire::kPeerAction),
             QJsonObject({{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("action"), QStringLiteral("delete")}}));
    rig.ActOn(em::person_actions::kDeletePeer, QStringLiteral("p-nobody"));
    QCOMPARE(rig.Sent(wire::kPeerAction), 2);
}

void ContactsTest::ConnectionLostRefusesWhatIsOut() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}});
    rig.Act(em::person_actions::kVerifyContact, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), true}});
    rig.System(em::system_events::kHaomaConnectionLost);
    QCOMPARE(rig.store.contacts.fingerprint.state, ContactFingerprint::State::Unavailable);
    QVERIFY(rig.store.contacts.opening.isEmpty());
    QVERIFY(rig.store.contacts.asks.isEmpty());
    QVERIFY(!ct::VerifiedAsked(rig.store, Alice()).has_value());
    const QString noAnswer = QStringLiteral("No answer came: it may not be saved. Try again.");
    QCOMPARE(ct::RefusalOf(rig.store, Alice(), wire::kSetAlias), noAnswer);
    QCOMPARE(ct::RefusalOf(rig.store, Alice(), wire::kSetPeerVerified), noAnswer);
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}});
    QCOMPARE(rig.Sent(wire::kSetAlias), 1);
    QCOMPARE(ct::RefusalOf(rig.store, Alice(), wire::kSetAlias), QStringLiteral("Not saved: haoma is not connected."));
}

void ContactsTest::SafeLockDropsThePagesState() {
    Rig rig;
    rig.Start();
    rig.ActOn(em::person_actions::kOpenContactPage, Alice());
    rig.ActOn(em::person_actions::kOpenContactChat, Bob());
    rig.Act(em::person_actions::kSaveAlias, {{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Al")}});
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.store.contacts, em::ContactsPart{});
}

QTEST_GUILESS_MAIN(ContactsTest)
#include "contacts_test.moc"
