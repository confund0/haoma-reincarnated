
#include <QtTest/QtTest>

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>

#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/inherited.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace ih = haoma::desktop::inherited;
using em::PairState;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Carol() { return QStringLiteral("fp-carol-0123456789abcdef"); }
QString Dave() { return QStringLiteral("fp-dave-0123456789abcdef"); }

constexpr qint64 kNow = 2'000'000'000;
constexpr qint64 kTenMinutes = 600;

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

struct Contact {
    QString fingerprint;
    QString label;
    int offers = 1;
    int open = 0;
    bool waiting = false;
    bool invited = false;
};

QJsonObject Entry(const Contact& contact) {
    return {{QStringLiteral("fingerprint"), contact.fingerprint},
            {QStringLiteral("label"), contact.label},
            {QStringLiteral("nick"), contact.label},
            {QStringLiteral("devices"), 2},
            {QStringLiteral("paired"), 1},
            {QStringLiteral("offers"), contact.offers},
            {QStringLiteral("open"), contact.open},
            {QStringLiteral("waiting"), contact.waiting},
            {QStringLiteral("invited"), contact.invited}};
}

QJsonObject List(const QList<Contact>& contacts, bool linked = true) {
    QJsonArray rows;
    for (const Contact& contact : contacts) {
        rows.append(Entry(contact));
    }
    return {{QStringLiteral("contacts"), rows}, {QStringLiteral("linked"), linked}};
}

QJsonObject Standing(const QString& fingerprint, qint64 expiresAt) {
    return {{QStringLiteral("invitations"),
             QJsonArray{QJsonObject{{QStringLiteral("msg_id"), QStringLiteral("m1")},
                                    {QStringLiteral("direction"), QStringLiteral("out")},
                                    {QStringLiteral("state"), QStringLiteral("live")},
                                    {QStringLiteral("fingerprint"), fingerprint},
                                    {QStringLiteral("expires_at"), expiresAt}}}}};
}

QJsonObject NoInvitations() { return {{QStringLiteral("invitations"), QJsonArray{}}}; }

QJsonObject Offered(int siblings) {
    return {{QStringLiteral("msg_id"), QStringLiteral("m1")},
            {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + kTenMinutes},
            {QStringLiteral("siblings"), siblings}};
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
    void PairWith(const QString& fingerprint) {
        Act(em::person_actions::kPair, {{QStringLiteral("fingerprint"), fingerprint}});
    }
    void System(std::string_view event, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::System, event, args);
    }
    void TickAt(qint64 now) { System(em::system_events::kPairingTimer, {{QStringLiteral("now"), now}}); }
    void Tick(qint64 after) { TickAt(QDateTime::currentSecsSinceEpoch() + after); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Connect() {
        System(em::system_events::kHaomaConnectionMade);
        Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    }
    void Start(const QList<Contact>& contacts) {
        Connect();
        Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed, List(contacts));
        Reply(wire::kInvitationsList, wire::kInvitationsListed, NoInvitations());
    }
    void Answer(int siblings = 2) {
        const QString fingerprint =
            outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("fingerprint")).toString();
        Reply(wire::kInvitationOffer, wire::kInvitationOffered, Offered(siblings));
        Reply(wire::kInvitationsList, wire::kInvitationsListed,
              Standing(fingerprint, QDateTime::currentSecsSinceEpoch() + kTenMinutes));
    }
    [[nodiscard]] qsizetype Sent(std::string_view type) const { return outbox.Of(type).size(); }
    [[nodiscard]] const em::InheritedPairing& Pairing() const { return store.contacts.inherited; }
    [[nodiscard]] PairState StateOf(const QString& fingerprint) const {
        return ih::StateOf(Pairing(), fingerprint, QDateTime::currentSecsSinceEpoch());
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

em::InheritedContact Row(const QString& fingerprint) {
    em::InheritedContact row;
    row.fingerprint = fingerprint;
    row.label = QStringLiteral("carol");
    row.offers = 1;
    return row;
}

}  

class InheritedTest : public QObject {
    Q_OBJECT

   private slots:
    void ListShowsThePartWhileLinked();
    void RefusedListShowsItsWordsAndKeepsTheRows();
    void ListReadTimesOut();
    void PushOvertakesTheReadOut();
    void PairSendsOneOfferWithForce();
    void OneOfferAtATimeThenTheInvitations();
    void WaitingRowJoinsOnlyWithAnyway();
    void InvitedRowNeverJoins();
    void RefusalRecordsItsWordsAndTheRunGoesOn();
    void EncodeFrameAndNothingOpenCountAsSent();
    void StartUpReadsHoldTheFirstOffer();
    void LateAnswerStartsNoSecondOffer();
    void LostOfferWaitsUntilTheListShowsIt();
    void LostOfferWaitEndsAfterTheOfferTimeout();
    void PushRequeuesOpenOnly();
    void PushDuringOfferReadsAgainBeforeTheNext();
    void UnlinkDropsTheQueue();
    void StopDropsWhatTheRunHasNotReached();
    void ConnectionLostHoldsAndTheRunResumes();
    void SoftLockKeepsTheRunHaomaStoppingDropsTheQueue();
    void HeldRunWaitsForTheWelcome();
    void RequeueSurvivesANewerRead();
    void UnsentOfferGoesBackToTheQueue();
    void RequestHoldsReadsAndSendsNoUnwantedOffer();
    void SyncSendsOnceAndShowsItsWords();
    void SyncWithNoConnectionSendsNothing();
    void SyncWindowOpensOnlyWhenTheSyncStarted();
    void FinishedShowsWordsOnlyWithinTheWindow();
    void SyncTimesOut();
    void FinishedWordsAreThePhones();
    void StateOfFollowsTheInvitationsList();
    void PairAllLeavesStandingInvitationsAlone();
    void RowWordsAreThePhones();
    void RefusalWordsAreThePhones();
};

void InheritedTest::ListShowsThePartWhileLinked() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    QCOMPARE(r.Pairing().rows.size(), 1);
    QCOMPARE(r.Pairing().rows.first().label, QStringLiteral("carol"));
    QCOMPARE(r.Pairing().rows.first().devices, 2);
    QVERIFY(ih::ShowPart(r.Pairing()));
    r.Push(wire::kInheritedContactsChanged, List({}, false));
    QVERIFY(!ih::ShowPart(r.Pairing()));
}

void InheritedTest::RefusedListShowsItsWordsAndKeepsTheRows() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    r.Act(em::person_actions::kReadAgain);
    QCOMPARE(r.Sent(wire::kListInheritedContacts), 2);
    r.Refuse(wire::kListInheritedContacts, QStringLiteral("store_read_failed"));
    QCOMPARE(r.Pairing().listFailure.first(), QStringLiteral("The contacts with no pairing could not be read."));
    QCOMPARE(r.Pairing().rows.size(), 1);
    QVERIFY(ih::ShowPart(r.Pairing()));
    r.Act(em::person_actions::kReadAgain);
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed, List({}));
    QVERIFY(r.Pairing().listFailure.isEmpty());
}

void InheritedTest::ListReadTimesOut() {
    Rig r;
    r.Connect();
    const qint64 sent = r.Pairing().read.sentAt;
    r.TickAt(sent + ih::kListTimeout - 1);
    QVERIFY(r.Pairing().listFailure.isEmpty());
    r.TickAt(sent + ih::kListTimeout);
    QCOMPARE(r.Pairing().listFailure.value(1),
             QStringLiteral("No answer came back from the daemon. This is not an empty section."));
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
            List({{.fingerprint = Carol(), .label = QStringLiteral("carol")}}));
    QVERIFY(r.Pairing().rows.isEmpty());
}

void InheritedTest::PushOvertakesTheReadOut() {
    Rig r;
    r.Connect();
    r.Push(wire::kInheritedContactsChanged, List({{.fingerprint = Dave(), .label = QStringLiteral("dave")}}));
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
            List({{.fingerprint = Carol(), .label = QStringLiteral("carol")}}));
    QCOMPARE(r.Pairing().rows.size(), 1);
    QCOMPARE(r.Pairing().rows.first().fingerprint, Dave());
}

void InheritedTest::PairSendsOneOfferWithForce() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    r.PairWith(Carol());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    const QJsonObject offer = r.outbox.LastPayload(wire::kInvitationOffer);
    QCOMPARE(offer.value(QStringLiteral("fingerprint")).toString(), Carol());
    QVERIFY(offer.value(QStringLiteral("force")).toBool());
    QVERIFY(!offer.contains(QStringLiteral("open_only")));
    QCOMPARE(r.StateOf(Carol()), PairState::Offering);
    QCOMPARE(r.Pairing().note, QStringLiteral("pairing with 1 contact(s), one at a time…"));
    r.Answer(2);
    QCOMPARE(r.StateOf(Carol()), PairState::Offered);
    QCOMPARE(ih::DetailsOf(r.Pairing(), Carol(), QDateTime::currentSecsSinceEpoch()),
             QStringList{QStringLiteral("handed to 2 of your devices to pass on")});
    QCOMPARE(r.Pairing().note, QString());
    QVERIFY(!r.Pairing().running);
}

void InheritedTest::OneOfferAtATimeThenTheInvitations() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .offers = 2},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    QCOMPARE(r.Pairing().queue, (QStringList{Carol(), Dave()}));
    QCOMPARE(r.StateOf(Dave()), PairState::Waiting);
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.Reply(wire::kInvitationOffer, wire::kInvitationOffered, Offered(1));
    QCOMPARE(r.Sent(wire::kInvitationsList), reads + 1);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QCOMPARE(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("fingerprint")).toString(), Carol());
    r.Answer();
    QCOMPARE(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("fingerprint")).toString(), Dave());
    r.Answer();
    QCOMPARE(r.Sent(wire::kInvitationOffer), 3);
    QVERIFY(r.Pairing().queue.isEmpty());
}

void InheritedTest::WaitingRowJoinsOnlyWithAnyway() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .waiting = true}});
    r.PairWith(Carol());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    QCOMPARE(r.Pairing().note, QStringLiteral("those contacts are already in the pairing run"));
    r.Act(em::person_actions::kPairAll);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    r.Act(em::person_actions::kPairAnyway, {{QStringLiteral("fingerprint"), Carol()}});
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    QVERIFY(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("force")).toBool());
}

void InheritedTest::InvitedRowNeverJoins() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .invited = true}});
    r.Act(em::person_actions::kPairAnyway, {{QStringLiteral("fingerprint"), Carol()}});
    r.Act(em::person_actions::kPairAll);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    QCOMPARE(ih::InfoLine(r.Pairing().rows.first()), QStringLiteral("accept carol's invitation"));
}

void InheritedTest::RefusalRecordsItsWordsAndTheRunGoesOn() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.Refuse(wire::kInvitationOffer, QStringLiteral("self-check-failed"));
    QCOMPARE(r.StateOf(Carol()), PairState::Failed);
    const QStringList lines = ih::DetailsOf(r.Pairing(), Carol(), QDateTime::currentSecsSinceEpoch());
    QCOMPARE(lines.first(), QString::fromUtf8(ih::kTorSlow));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QCOMPARE(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("fingerprint")).toString(), Dave());
    QVERIFY(r.Pairing().wantInvitations || r.Sent(wire::kInvitationsList) >= 2);
}

void InheritedTest::EncodeFrameAndNothingOpenCountAsSent() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.Refuse(wire::kInvitationOffer, QStringLiteral("encode_frame"));
    QCOMPARE(r.StateOf(Carol()), PairState::Offered);
    QVERIFY(ih::DetailsOf(r.Pairing(), Carol(), QDateTime::currentSecsSinceEpoch())
                .first()
                .startsWith(QStringLiteral("the daemon's answer could not be read")));
    r.Refuse(wire::kInvitationOffer, QStringLiteral("nothing_open"));
    QCOMPARE(r.StateOf(Dave()), PairState::Offered);
    QVERIFY(ih::DetailsOf(r.Pairing(), Dave(), QDateTime::currentSecsSinceEpoch()).isEmpty());
}

void InheritedTest::StartUpReadsHoldTheFirstOffer() {
    Rig r;
    r.Connect();
    r.Push(wire::kInheritedContactsChanged, List({{.fingerprint = Carol(), .label = QStringLiteral("carol")}}));
    r.PairWith(Carol());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, NoInvitations());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
}

void InheritedTest::LateAnswerStartsNoSecondOffer() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    const QString first = r.outbox.LastId(wire::kInvitationOffer);
    const qint64 sent = r.Pairing().offer.sentAt;
    r.TickAt(sent + ih::kOfferTimeout - 1);
    QCOMPARE(r.StateOf(Carol()), PairState::Offering);
    r.TickAt(sent + ih::kOfferTimeout);
    QCOMPARE(r.StateOf(Carol()), PairState::Unknown);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    const QString second = r.outbox.LastId(wire::kInvitationOffer);
    r.Frame(wire::kInvitationOffered, first, Offered(1));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QCOMPARE(r.StateOf(Carol()), PairState::Unknown);
    QCOMPARE(r.Pairing().offer.id, second);
}

void InheritedTest::LostOfferWaitsUntilTheListShowsIt() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.Refuse(wire::kInvitationOffer, QStringLiteral("no_answer"));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, NoInvitations());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.Tick(1);
    r.Tick(2);
    QCOMPARE(r.Sent(wire::kInvitationsList), reads + 1);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed,
            Standing(Carol(), QDateTime::currentSecsSinceEpoch() + kTenMinutes));
    QVERIFY(!r.Pairing().lostOffer.has_value());
    QCOMPARE(r.StateOf(Carol()), PairState::Offered);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
}

void InheritedTest::LostOfferWaitEndsAfterTheOfferTimeout() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.Refuse(wire::kInvitationOffer, QStringLiteral("no_answer"));
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, NoInvitations());
    const qint64 sent = r.Pairing().lostOffer.value_or(em::LostOffer{}).sentAt;
    r.TickAt(sent + ih::kOfferTimeout - 1);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, NoInvitations());
    r.TickAt(sent + ih::kOfferTimeout);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QCOMPARE(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("fingerprint")).toString(), Dave());
}

void InheritedTest::PushRequeuesOpenOnly() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    r.PairWith(Carol());
    r.Answer();
    r.Push(wire::kInheritedContactsChanged,
           List({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .offers = 1, .open = 1}}));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QVERIFY(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("open_only")).toBool());
    QCOMPARE(r.Pairing().note, QStringLiteral("pairing with 1 contact(s), one at a time…"));
    r.Answer();
    r.Push(wire::kInheritedContactsChanged,
           List({{.fingerprint = Dave(), .label = QStringLiteral("dave"), .offers = 1, .open = 1}}));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
}

void InheritedTest::PushDuringOfferReadsAgainBeforeTheNext() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    const qsizetype reads = r.Sent(wire::kListInheritedContacts);
    r.Push(wire::kInheritedContactsChanged,
           List({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .open = 1},
                 {.fingerprint = Dave(), .label = QStringLiteral("dave")}}));
    QCOMPARE(r.Pairing().queue, QStringList{Dave()});
    r.Reply(wire::kInvitationOffer, wire::kInvitationOffered, Offered(1));
    QCOMPARE(r.Sent(wire::kListInheritedContacts), reads + 1);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
            List({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .open = 1},
                  {.fingerprint = Dave(), .label = QStringLiteral("dave")}}));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QCOMPARE(r.Pairing().queue, QStringList{Carol()});
    QVERIFY(r.Pairing().openOnly.contains(Carol()));
}

void InheritedTest::UnlinkDropsTheQueue() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.Push(wire::kInheritedContactsChanged,
           List({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
                 {.fingerprint = Dave(), .label = QStringLiteral("dave")}},
                false));
    QVERIFY(r.Pairing().queue.isEmpty());
    QCOMPARE(r.StateOf(Dave()), PairState::None);
    QCOMPARE(r.Pairing().note,
             QStringLiteral("pairing stopped — 1 contact(s) dropped from the run. Any invitation already sent still "
                            "stands."));
}

void InheritedTest::StopDropsWhatTheRunHasNotReached() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    QVERIFY(ih::Queued(r.Pairing()));
    r.Act(em::person_actions::kStop);
    QVERIFY(!ih::Queued(r.Pairing()));
    QCOMPARE(r.StateOf(Dave()), PairState::None);
    QVERIFY(r.Pairing().note.startsWith(QStringLiteral("pairing stopped — 1 contact(s)")));
    r.Answer();
    QCOMPARE(r.StateOf(Carol()), PairState::Offered);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    r.Act(em::person_actions::kStop);
    QCOMPARE(r.Pairing().note, QStringLiteral("no contact is waiting to be offered"));
}

void InheritedTest::ConnectionLostHoldsAndTheRunResumes() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.System(em::system_events::kHaomaConnectionLost);
    QCOMPARE(r.StateOf(Carol()), PairState::Unknown);
    QVERIFY(r.Pairing().lostOffer.has_value());
    QCOMPARE(r.Pairing().queue, QStringList{Dave()});
    QVERIFY(r.Pairing().note.startsWith(QStringLiteral("pairing held — 1 contact(s) still to offer.")));
    r.Connect();
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
            List({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
                  {.fingerprint = Dave(), .label = QStringLiteral("dave")}}));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed,
            Standing(Carol(), QDateTime::currentSecsSinceEpoch() + kTenMinutes));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QCOMPARE(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("fingerprint")).toString(), Dave());
    QCOMPARE(r.Pairing().note, QStringLiteral("pairing resumed — 1 contact(s) left to offer"));
}

void InheritedTest::SoftLockKeepsTheRunHaomaStoppingDropsTheQueue() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")},
             {.fingerprint = Dave(), .label = QStringLiteral("dave")}});
    r.Act(em::person_actions::kPairAll);
    r.Mode(keeper::kModeSoftLock);
    QCOMPARE(r.Pairing().queue, QStringList{Dave()});
    r.Answer();
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    r.Mode(keeper::kModeHardLock);
    QVERIFY(r.Pairing() == em::InheritedPairing{});
}

void InheritedTest::HeldRunWaitsForTheWelcome() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    r.System(em::system_events::kHaomaConnectionLost);
    r.PairWith(Carol());
    QVERIFY(r.Pairing().note.startsWith(QStringLiteral("pairing held")));
    r.System(em::system_events::kHaomaConnectionMade);
    r.Tick(1);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    r.Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    r.Tick(2);
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
            List({{.fingerprint = Carol(), .label = QStringLiteral("carol")}}));
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, NoInvitations());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 1);
    QCOMPARE(r.Pairing().note, QStringLiteral("pairing resumed — 1 contact(s) left to offer"));
}

void InheritedTest::RequeueSurvivesANewerRead() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    r.PairWith(Carol());
    r.Push(wire::kInheritedContactsChanged, List({{.fingerprint = Carol(), .label = QStringLiteral("carol")}}));
    r.Reply(wire::kInvitationOffer, wire::kInvitationOffered, Offered(1));
    const QString requeueRead = r.outbox.LastId(wire::kListInheritedContacts);
    r.Act(em::person_actions::kReadAgain);
    QVERIFY(r.outbox.LastId(wire::kListInheritedContacts) != requeueRead);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed,
            Standing(Carol(), QDateTime::currentSecsSinceEpoch() + kTenMinutes));
    r.Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
            List({{.fingerprint = Carol(), .label = QStringLiteral("carol"), .open = 1}}));
    QCOMPARE(r.Sent(wire::kInvitationOffer), 2);
    QVERIFY(r.outbox.LastPayload(wire::kInvitationOffer).value(QStringLiteral("open_only")).toBool());
}

void InheritedTest::UnsentOfferGoesBackToTheQueue() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    em::InheritedPairing& pairing = r.store.contacts.inherited;
    pairing.running = true;
    pairing.states.insert(Carol(), PairState::Offering);
    pairing.wantOffer = em::PairingTurn{.fingerprint = Carol(), .openOnly = true};
    r.store.session.haomaConnected = false;
    QVERIFY(ih::TakeConnectionLost(r.store, kNow));
    QCOMPARE(pairing.queue, QStringList{Carol()});
    QVERIFY(pairing.openOnly.contains(Carol()));
    QCOMPARE(pairing.states.value(Carol()), PairState::Waiting);
    QVERIFY(!pairing.lostOffer.has_value());
    QVERIFY(!pairing.wantOffer.has_value());
}

void InheritedTest::RequestHoldsReadsAndSendsNoUnwantedOffer() {
    Rig r;
    r.Start({{.fingerprint = Carol(), .label = QStringLiteral("carol")}});
    const quint64 seq = r.store.invites.listSeq;
    const QString id = r.dispatcher.Request(Source::Haoma, wire::kInvitationsList);
    QVERIFY(!id.isEmpty());
    QCOMPARE(r.store.invites.read.id, id);
    QCOMPARE(r.store.invites.listSeq, seq + 1);
    QVERIFY(r.dispatcher.Request(Source::Haoma, wire::kInvitationOffer, {{QStringLiteral("fingerprint"), Carol()}})
                .isEmpty());
    QVERIFY(r.dispatcher.Request(Source::Haoma, wire::kDeviceSync).isEmpty());
    QCOMPARE(r.Sent(wire::kInvitationOffer), 0);
    QCOMPARE(r.Sent(wire::kDeviceSync), 0);
}

void InheritedTest::SyncSendsOnceAndShowsItsWords() {
    Rig r;
    r.Start({});
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), false}});
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), true}});
    QCOMPARE(r.Sent(wire::kDeviceSync), 1);
    QCOMPARE(r.outbox.LastPayload(wire::kDeviceSync), (QJsonObject{{QStringLiteral("full"), false}}));
    r.Reply(wire::kDeviceSync, wire::kDeviceSyncSent, {{QStringLiteral("siblings"), 1}});
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("Requested sync"));
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), true}});
    QCOMPARE(r.outbox.LastPayload(wire::kDeviceSync), (QJsonObject{{QStringLiteral("full"), true}}));
    const quint64 count = r.store.linkedDevices.syncWordsCount;
    r.Refuse(wire::kDeviceSync, QStringLiteral("bad_payload"));
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("The daemon could not read the sync request."));
    QCOMPARE(r.store.linkedDevices.syncWordsCount, count + 1);
}

void InheritedTest::SyncWithNoConnectionSendsNothing() {
    Rig r;
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), false}});
    QCOMPARE(r.Sent(wire::kDeviceSync), 0);
    QCOMPARE(r.store.linkedDevices.syncWords,
             QStringLiteral("Not connected to the daemon. Sync again when it is back."));
}

void InheritedTest::SyncWindowOpensOnlyWhenTheSyncStarted() {
    Rig r;
    r.Start({});
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), false}});
    r.Reply(wire::kDeviceSync, wire::kDeviceSyncSent,
            {{QStringLiteral("siblings"), 1}, {QStringLiteral("already_running"), true}});
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("A sync is already running"));
    QVERIFY(!r.store.linkedDevices.syncWait.has_value());
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), false}});
    r.Reply(wire::kDeviceSync, wire::kDeviceSyncSent, {{QStringLiteral("siblings"), 0}});
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("No linked device to sync with"));
    QVERIFY(!r.store.linkedDevices.syncWait.has_value());
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), true}});
    r.Reply(wire::kDeviceSync, wire::kDeviceSyncSent, QJsonObject{{QStringLiteral("full"), true}});
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("Sync requested, but the answer could not be read"));
    QVERIFY(r.store.linkedDevices.syncWait.has_value());
    QVERIFY(r.store.linkedDevices.syncWait.value_or(em::SyncWait{}).full);
    r.Mode(keeper::kModeSoftLock);
    QVERIFY(!r.store.linkedDevices.syncWait.has_value());
}

void InheritedTest::FinishedShowsWordsOnlyWithinTheWindow() {
    Rig r;
    r.Start({});
    const QJsonObject finished{{QStringLiteral("siblings"), 1}, {QStringLiteral("answered"), 1},
                               {QStringLiteral("rows_applied"), 3}};
    r.Push(wire::kDeviceSyncFinished, finished);
    QCOMPARE(r.store.linkedDevices.syncWords, QString());
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), false}});
    r.Reply(wire::kDeviceSync, wire::kDeviceSyncSent, {{QStringLiteral("siblings"), 1}});
    r.Push(wire::kDeviceSyncFinished, finished);
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("Sync finished: 3 changes"));
    QVERIFY(!r.store.linkedDevices.syncWait.has_value());
    r.store.linkedDevices.syncWait = em::SyncWait{.full = false, .sentAt = QDateTime::currentSecsSinceEpoch() -
                                                                           ih::kSyncFinishWait - 1};
    const quint64 count = r.store.linkedDevices.syncWordsCount;
    r.Push(wire::kDeviceSyncFinished, finished);
    QCOMPARE(r.store.linkedDevices.syncWordsCount, count);
    QVERIFY(!r.store.linkedDevices.syncWait.has_value());
}

void InheritedTest::SyncTimesOut() {
    Rig r;
    r.Start({});
    r.Act(em::person_actions::kSync, {{QStringLiteral("full"), false}});
    const qint64 sent = r.store.linkedDevices.sync.sentAt;
    r.TickAt(sent + ih::kSyncTimeout - 1);
    QVERIFY(!r.store.linkedDevices.sync.id.isEmpty());
    r.TickAt(sent + ih::kSyncTimeout);
    QVERIFY(r.store.linkedDevices.sync.id.isEmpty());
    QCOMPARE(r.store.linkedDevices.syncWords, QStringLiteral("The sync request had no answer."));
}

void InheritedTest::FinishedWordsAreThePhones() {
    const auto words = [](const QJsonObject& body) { return ih::FinishedWords(body); };
    QCOMPARE(words({{QStringLiteral("siblings"), 1}, {QStringLiteral("answered"), 1}}),
             QStringLiteral("Sync finished: nothing new"));
    QCOMPARE(words({{QStringLiteral("full"), true},
                    {QStringLiteral("siblings"), 1},
                    {QStringLiteral("answered"), 1},
                    {QStringLiteral("rows_applied"), 1},
                    {QStringLiteral("held"), 2}}),
             QStringLiteral("Full sync finished: 1 change, 2 not placed yet"));
    QCOMPARE(words({{QStringLiteral("siblings"), 2}, {QStringLiteral("unreachable"), 2}}),
             QStringLiteral("Sync failed: could not reach the linked devices"));
    QCOMPARE(words({{QStringLiteral("siblings"), 1}, {QStringLiteral("timed_out"), true}}),
             QStringLiteral("Sync stopped waiting: no answer from the linked device"));
    QCOMPARE(words({{QStringLiteral("siblings"), 3},
                    {QStringLiteral("answered"), 1},
                    {QStringLiteral("unreachable"), 1},
                    {QStringLiteral("snapshot_applied"), 2}}),
             QStringLiteral("Sync finished: 1 of 3 linked devices answered, 2 changes"));
}

void InheritedTest::StateOfFollowsTheInvitationsList() {
    em::InheritedPairing p;
    p.rows = {Row(Carol())};
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::None);
    p.standingOut.insert(Carol(), kNow + 1);
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::Offered);
    QCOMPARE(ih::StateOf(p, Carol(), kNow + 1), PairState::None);
    p.states.insert(Carol(), PairState::Unknown);
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::Offered);
    p.standingOut.clear();
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::Unknown);
    p.states.insert(Carol(), PairState::Offered);
    p.outcomeListSeq.insert(Carol(), 3);
    p.appliedListSeq = 3;
    p.offeredUntil.insert(Carol(), kNow + 1);
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::Offered);
    QCOMPARE(ih::StateOf(p, Carol(), kNow + 1), PairState::None);
    p.appliedListSeq = 4;
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::None);
    QVERIFY(ih::DetailsOf(p, Carol(), kNow).isEmpty());
    p.states.insert(Carol(), PairState::Failed);
    p.details.insert(Carol(), {QStringLiteral("why")});
    p.standingOut.insert(Carol(), kNow + 1);
    p.appliedListSeq = 3;
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::Failed);
    QCOMPARE(ih::DetailsOf(p, Carol(), kNow), QStringList{QStringLiteral("why")});
    p.appliedListSeq = 4;
    QCOMPARE(ih::StateOf(p, Carol(), kNow), PairState::Offered);
}

void InheritedTest::PairAllLeavesStandingInvitationsAlone() {
    em::InheritedPairing p;
    em::InheritedContact waiting = Row(QStringLiteral("fp-w"));
    waiting.waiting = true;
    p.rows = {Row(Carol()), Row(Dave()), waiting};
    p.standingOut.insert(Dave(), kNow + 1);
    QCOMPARE(ih::PairAllCandidates(p, kNow), QStringList{Carol()});
    QCOMPARE(ih::LeftAloneByPairAll(p, kNow), 1);
    QCOMPARE(ih::PairAllText(1, 1),
             QStringLiteral("Contacts: 1\n\none invitation for each of their devices this device is missing, one at a "
                            "time. Each one mints an onion.\n\nleaving 1 contact(s) alone — an invitation is already "
                            "out for them, and a second one would retire it"));
    QCOMPARE(ih::PairAllText(0, 2), QStringLiteral("every contact here is already in the run — 2 of them"));
    QCOMPARE(ih::PairAllText(0, 0), QStringLiteral("there is nobody here to pair with"));
    QCOMPARE(ih::RetireQuestion(PairState::Offered),
             QStringLiteral("This retires the invitation that stands. Offer a new one?"));
    QCOMPARE(ih::RetireQuestion(PairState::Unknown),
             QStringLiteral("An invitation may stand, and a new one retires it. Offer a new one?"));
    QCOMPARE(ih::RetireQuestion(PairState::Failed), QString());
}

void InheritedTest::RowWordsAreThePhones() {
    em::InheritedContact c = Row(QStringLiteral("0123456789abcdef"));
    c.label.clear();
    QCOMPARE(ih::Name(c), QStringLiteral("01234567…"));
    QCOMPARE(ih::ShortFingerprint(QStringLiteral("0123456789")), QStringLiteral("0123456789"));
    c.label = QStringLiteral("carol");
    QCOMPARE(ih::InfoLine(c), QString());
    c.devices = 3;
    c.paired = 1;
    QCOMPARE(ih::InfoLine(c), QStringLiteral("1 of 3 devices"));
    c.waiting = true;
    QCOMPARE(ih::InfoLine(c), QStringLiteral("waiting for carol's device to offer"));
    QCOMPARE(ih::StateWords(PairState::Offering), QStringLiteral("Preparing the invitation. Keep this device on."));
    QCOMPARE(ih::StateWords(PairState::None), QString());
}

void InheritedTest::RefusalWordsAreThePhones() {
    QCOMPARE(ih::ExplainOffer(QStringLiteral("offer_in_progress")).headline,
             QStringLiteral("Another invitation is being offered right now."));
    QCOMPARE(ih::ExplainOffer(QStringLiteral("no_sibling")).guidance.value(1),
             QStringLiteral("Link this device to another of yours in Settings, under Linked devices."));
    const ih::Refusal unknown = ih::ExplainOffer(QStringLiteral("Odd-Thing"));
    QVERIFY(!unknown.worded);
    QCOMPARE(unknown.Lines(), (QStringList{QStringLiteral("The invitation was not offered."),
                                           QStringLiteral("The daemon refused with \"odd_thing\", which this build "
                                                          "has no wording for.")}));
    QCOMPARE(ih::ExplainList(QStringLiteral("encode_frame")).headline,
             QStringLiteral("The daemon could not put the contacts into a frame."));
    QCOMPARE(ih::ExplainSync(QString()).headline, QStringLiteral("The sync request was refused."));
}

QTEST_GUILESS_MAIN(InheritedTest)
#include "inherited_test.moc"
