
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
#include "src/core/invitations.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace inv = haoma::desktop::invitations;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

constexpr qint64 kTenMinutes = 600;

qint64 Now() { return QDateTime::currentSecsSinceEpoch(); }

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

struct Entry {
    QString msgId;
    QString label;
    QString direction = QStringLiteral("in");
    QString state = QStringLiteral("live");
    qint64 expiresAt = 0;
};

QJsonObject Listed(const QList<Entry>& entries) {
    QJsonArray rows;
    for (const Entry& entry : entries) {
        QJsonObject row{{QStringLiteral("msg_id"), entry.msgId},
                        {QStringLiteral("label"), entry.label},
                        {QStringLiteral("direction"), entry.direction},
                        {QStringLiteral("state"), entry.state},
                        {QStringLiteral("expires_at"), entry.expiresAt}};
        if (entry.direction == QLatin1StringView("out")) {
            row.insert(QStringLiteral("fingerprint"), QStringLiteral("fp-") + entry.label);
        }
        rows.append(row);
    }
    return {{QStringLiteral("invitations"), rows}};
}

Entry FromCarol() {
    return {.msgId = QStringLiteral("m-carol"), .label = QStringLiteral("carol"), .expiresAt = Now() + kTenMinutes};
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
    void AcceptRow(const QString& msgId) { Act(em::person_actions::kAcceptInvitation, {{QStringLiteral("msg_id"), msgId}}); }
    void System(std::string_view event, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::System, event, args);
    }
    void TickAt(qint64 now) { System(em::system_events::kPairingTimer, {{QStringLiteral("now"), now}}); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Start(const QList<Entry>& entries) {
        System(em::system_events::kHaomaConnectionMade);
        Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Reply(wire::kListInheritedContacts, wire::kInheritedContactsListed,
              {{QStringLiteral("contacts"), QJsonArray{}}, {QStringLiteral("linked"), false}});
        Reply(wire::kInvitationsList, wire::kInvitationsListed, Listed(entries));
    }
    [[nodiscard]] qsizetype Sent(std::string_view type) const { return outbox.Of(type).size(); }
    [[nodiscard]] const em::OfferedToMe& Offered() const { return store.invites.offered; }
    [[nodiscard]] QStringList OutcomeLines() const {
        return Offered().outcome ? Offered().outcome->lines : QStringList();
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

}  

class InvitationsTest : public QObject {
    Q_OBJECT

   private slots:
    void ListKeepsTheRowsOfferedToMe();
    void RowStandsUntilItsDeadline();
    void RefusedListShowsItsWordsAndReadAgain();
    void ReadAgainWithNoConnectionSaysSo();
    void StartupReadLostShowsNoFailure();
    void MarkerReadsTheListAgain();
    void AcceptSendsOneAtATime();
    void AcceptedShowsTheOutcomeAndReadsAgain();
    void RefusedAcceptShowsThePhonesWords();
    void UnreachableRendezvousIsTorSlow();
    void OldAnswerIsDropped();
    void RowThatNoLongerStandsIsRefusedHere();
    void AcceptWithNoConnectionSendsNothing();
    void AcceptTimesOut();
    void LostConnectionEndsTheAccept();
    void ClickClosesTheOutcome();
    void SoftLockKeepsTheSection();
    void LockThatStopsHaomaDropsTheSection();
    void RefusalsAreWorded();
    void DeadlineSpelling();
};

void InvitationsTest::ListKeepsTheRowsOfferedToMe() {
    Rig r;
    r.Start({FromCarol(),
             {.msgId = QStringLiteral("m-old"),
              .label = QStringLiteral("dave"),
              .state = QStringLiteral("superseded"),
              .expiresAt = Now() + kTenMinutes},
             {.msgId = QStringLiteral("m-out"),
              .label = QStringLiteral("erin"),
              .direction = QStringLiteral("out"),
              .expiresAt = Now() + kTenMinutes}});
    QCOMPARE(r.Offered().rows.size(), 2);
    const QList<em::OfferedInvitation> acceptable = inv::Acceptable(r.Offered(), Now());
    QCOMPARE(acceptable.size(), 1);
    QCOMPARE(acceptable.first().msgId, QStringLiteral("m-carol"));
    QCOMPARE(acceptable.first().label, QStringLiteral("carol"));
    QVERIFY(inv::ShowSection(r.Offered(), Now()));
    QCOMPARE(r.store.contacts.inherited.standingOut.size(), 1);
}

void InvitationsTest::RowStandsUntilItsDeadline() {
    const auto row = [](qint64 expiresAt, const QString& state) {
        return em::OfferedInvitation{.msgId = QStringLiteral("m"), .label = {}, .expiresAt = expiresAt, .state = state};
    };
    const QString live = QStringLiteral("live");
    constexpr qint64 kDeadline = 100;
    QVERIFY(inv::Standing(row(kDeadline, live), kDeadline - 1));
    QVERIFY(!inv::Standing(row(kDeadline, live), kDeadline));
    QVERIFY(!inv::Standing(row(0, live), 1));
    QVERIFY(!inv::Standing(row(kDeadline, QStringLiteral("accepted")), 1));
    em::OfferedToMe offered;
    offered.rows = {row(kDeadline, live)};
    QVERIFY(inv::ShowSection(offered, kDeadline - 1));
    QVERIFY(!inv::ShowSection(offered, kDeadline));
}

void InvitationsTest::RefusedListShowsItsWordsAndReadAgain() {
    Rig r;
    r.Start({});
    QVERIFY(!inv::ShowSection(r.Offered(), Now()));
    r.Act(em::person_actions::kReadInvitationsAgain);
    QCOMPARE(r.Sent(wire::kInvitationsList), 2);
    r.Refuse(wire::kInvitationsList, QStringLiteral("store_read_failed"));
    QCOMPARE(r.Offered().listFailure, inv::ExplainList(QStringLiteral("store_read_failed")).Lines());
    QVERIFY(inv::ShowSection(r.Offered(), Now()));
    r.Act(em::person_actions::kReadInvitationsAgain);
    QCOMPARE(r.Sent(wire::kInvitationsList), 3);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, Listed({FromCarol()}));
    QVERIFY(r.Offered().listFailure.isEmpty());
    QCOMPARE(r.Offered().rows.size(), 1);
}

void InvitationsTest::ReadAgainWithNoConnectionSaysSo() {
    Rig r;
    r.Start({});
    r.Act(em::person_actions::kReadInvitationsAgain);
    r.Refuse(wire::kInvitationsList, QStringLiteral("not_ready"));
    r.System(em::system_events::kHaomaConnectionLost);
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.Act(em::person_actions::kReadInvitationsAgain);
    QCOMPARE(r.Sent(wire::kInvitationsList), reads);
    QCOMPARE(r.Offered().note, QString::fromUtf8(inv::kReadAgainNoDaemon));
}

void InvitationsTest::StartupReadLostShowsNoFailure() {
    Rig r;
    r.System(em::system_events::kHaomaConnectionMade);
    r.Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    QVERIFY(!r.outbox.LastId(wire::kInvitationsList).isEmpty());
    r.System(em::system_events::kHaomaConnectionLost);
    QCOMPARE(r.Offered().listFailure, inv::ExplainList(QStringLiteral("no_answer")).Lines());
    Rig quiet;
    quiet.store.invites.startupRead = true;
    quiet.System(em::system_events::kHaomaConnectionLost);
    QVERIFY(quiet.Offered().listFailure.isEmpty());
}

void InvitationsTest::MarkerReadsTheListAgain() {
    Rig r;
    r.Start({});
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.Push(wire::kTimelineEvent,
           {{QStringLiteral("chat_id"), QStringLiteral("c1")},
            {QStringLiteral("event"),
             QJsonObject{{QStringLiteral("msg_id"), QStringLiteral("r1")}, {QStringLiteral("kind"), QStringLiteral("invitation")}}}});
    QCOMPARE(r.Sent(wire::kInvitationsList), reads + 1);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, Listed({FromCarol()}));
    QCOMPARE(inv::Acceptable(r.Offered(), Now()).size(), 1);
}

void InvitationsTest::AcceptSendsOneAtATime() {
    Rig r;
    Entry dave = FromCarol();
    dave.msgId = QStringLiteral("m-dave");
    dave.label = QStringLiteral("dave");
    r.Start({FromCarol(), dave});
    r.AcceptRow(QStringLiteral("m-carol"));
    QCOMPARE(r.Sent(wire::kInvitationAccept), 1);
    QCOMPARE(r.outbox.LastPayload(wire::kInvitationAccept), QJsonObject({{QStringLiteral("msg_id"), QStringLiteral("m-carol")}}));
    QCOMPARE(r.Offered().acceptingMsgId, QStringLiteral("m-carol"));
    QCOMPARE(inv::AcceptingLine(r.Offered().acceptingName),
             QStringLiteral("accepting carol's invitation — dialling over Tor, this can take a while…"));
    r.AcceptRow(QStringLiteral("m-dave"));
    r.AcceptRow(QStringLiteral("m-carol"));
    QCOMPARE(r.Sent(wire::kInvitationAccept), 1);
    QCOMPARE(r.Offered().acceptingMsgId, QStringLiteral("m-carol"));
    r.AcceptRow(QStringLiteral("m-none"));
    QCOMPARE(r.Sent(wire::kInvitationAccept), 1);
}

void InvitationsTest::AcceptedShowsTheOutcomeAndReadsAgain() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.Reply(wire::kInvitationAccept, wire::kInvitationAccepted,
            {{QStringLiteral("msg_id"), QStringLiteral("m-carol")}, {QStringLiteral("peer_id"), QStringLiteral("p1")}});
    QVERIFY(r.Offered().outcome && r.Offered().outcome->ok);
    QCOMPARE(r.OutcomeLines(),
             QStringList({QStringLiteral("invitation accepted — you can reach carol from this device now"),
                          QStringLiteral("it joined the conversation you already had with them; there is no second "
                                         "one")}));
    QVERIFY(r.Offered().acceptingMsgId.isEmpty());
    QCOMPARE(r.Sent(wire::kInvitationsList), reads + 1);
    QVERIFY(r.store.contacts.fresh.isEmpty());
}

void InvitationsTest::RefusedAcceptShowsThePhonesWords() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.Refuse(wire::kInvitationAccept, QStringLiteral("invitation-lapsed"));
    QVERIFY(r.Offered().outcome && !r.Offered().outcome->ok && !r.Offered().outcome->torSlow);
    QCOMPARE(r.OutcomeLines(),
             QStringList({QStringLiteral("That invitation ran out before it was accepted."),
                          QStringLiteral("Ask them to offer another from the device that cannot reach you.")}));
    QVERIFY(r.Offered().acceptingMsgId.isEmpty());
    QCOMPARE(r.Sent(wire::kInvitationsList), reads + 1);
}

void InvitationsTest::UnreachableRendezvousIsTorSlow() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    r.Refuse(wire::kInvitationAccept, QStringLiteral("rendezvous_unreachable"));
    QVERIFY(r.Offered().outcome && r.Offered().outcome->torSlow);
    QCOMPARE(r.OutcomeLines().first(), QString::fromUtf8(em::inherited::kTorSlow));
}

void InvitationsTest::OldAnswerIsDropped() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    r.Frame(wire::kInvitationAccepted, QStringLiteral("not-the-accept"), {});
    r.Frame(wire::kError, QStringLiteral("not-the-accept"), {{QStringLiteral("code"), QStringLiteral("bad_request")}});
    QCOMPARE(r.Offered().acceptingMsgId, QStringLiteral("m-carol"));
    QVERIFY(!r.Offered().outcome);
}

void InvitationsTest::RowThatNoLongerStandsIsRefusedHere() {
    Rig r;
    Entry lapsed = FromCarol();
    lapsed.expiresAt = Now() - 1;
    r.Start({lapsed});
    r.AcceptRow(QStringLiteral("m-carol"));
    QCOMPARE(r.Sent(wire::kInvitationAccept), 0);
    QCOMPARE(r.OutcomeLines(),
             QStringList({QString::fromUtf8(inv::kNotStanding),
                          QStringLiteral("ask carol to offer another from the device that cannot reach you")}));
}

void InvitationsTest::AcceptWithNoConnectionSendsNothing() {
    Rig r;
    r.Start({FromCarol()});
    r.System(em::system_events::kHaomaConnectionLost);
    r.AcceptRow(QStringLiteral("m-carol"));
    QCOMPARE(r.Sent(wire::kInvitationAccept), 0);
    QCOMPARE(r.OutcomeLines(), QStringList{QString::fromUtf8(inv::kNotSent)});
    QVERIFY(r.Offered().acceptingMsgId.isEmpty());
}

void InvitationsTest::AcceptTimesOut() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    const qint64 sentAt = r.Offered().accept.sentAt;
    r.TickAt(sentAt + inv::kAcceptTimeout - 1);
    QVERIFY(!r.Offered().outcome);
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.TickAt(sentAt + inv::kAcceptTimeout);
    QCOMPARE(r.OutcomeLines(), inv::ExplainAccept(QStringLiteral("no_answer")).Lines());
    QVERIFY(r.Offered().accept.id.isEmpty());
    QCOMPARE(r.Sent(wire::kInvitationsList), reads + 1);
    Rig late;
    late.Start({FromCarol()});
    late.AcceptRow(QStringLiteral("m-carol"));
    late.TickAt(late.Offered().accept.sentAt + inv::kAcceptTimeout);
    late.Reply(wire::kInvitationAccept, wire::kInvitationAccepted, {});
    QCOMPARE(late.OutcomeLines(), inv::ExplainAccept(QStringLiteral("no_answer")).Lines());
    for (const bool refused : {true, false}) {
        Rig again;
        again.Start({FromCarol()});
        again.AcceptRow(QStringLiteral("m-carol"));
        const QString first = again.outbox.LastId(wire::kInvitationAccept);
        again.TickAt(again.Offered().accept.sentAt + inv::kAcceptTimeout);
        again.Reply(wire::kInvitationsList, wire::kInvitationsListed, Listed({FromCarol()}));
        again.AcceptRow(QStringLiteral("m-carol"));
        QCOMPARE(again.Sent(wire::kInvitationAccept), 2);
        if (refused) {
            again.Frame(wire::kError, first, {{QStringLiteral("code"), QStringLiteral("rendezvous_refused")}});
        } else {
            again.Frame(wire::kInvitationAccepted, first, {});
        }
        QCOMPARE(again.Offered().acceptingMsgId, QStringLiteral("m-carol"));
        QVERIFY(!again.Offered().accept.id.isEmpty());
        QVERIFY(!again.Offered().outcome);
    }
}

void InvitationsTest::LostConnectionEndsTheAccept() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    const qsizetype reads = r.Sent(wire::kInvitationsList);
    r.System(em::system_events::kHaomaConnectionLost);
    QCOMPARE(r.OutcomeLines(), inv::ExplainAccept(QStringLiteral("no_answer")).Lines());
    QVERIFY(r.Offered().acceptingMsgId.isEmpty());
    QVERIFY(!r.store.contacts.inherited.wantInvitations);
    QCOMPARE(r.Sent(wire::kInvitationsList), reads);
}

void InvitationsTest::ClickClosesTheOutcome() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    r.Refuse(wire::kInvitationAccept, QStringLiteral("rendezvous_refused"));
    QVERIFY(r.Offered().outcome);
    r.Act(em::person_actions::kDismissAcceptOutcome);
    QVERIFY(!r.Offered().outcome);
    r.Reply(wire::kInvitationsList, wire::kInvitationsListed, Listed({FromCarol()}));
    r.AcceptRow(QStringLiteral("m-carol"));
    r.Refuse(wire::kInvitationAccept, QStringLiteral("rendezvous_unreachable"));
    r.AcceptRow(QStringLiteral("m-carol"));
    QVERIFY(!r.Offered().outcome);
}

void InvitationsTest::SoftLockKeepsTheSection() {
    Rig r;
    r.Start({FromCarol()});
    r.AcceptRow(QStringLiteral("m-carol"));
    const em::OfferedToMe before = r.Offered();
    r.Mode(keeper::kModeSoftLock);
    QVERIFY(r.Offered() == before);
}

void InvitationsTest::LockThatStopsHaomaDropsTheSection() {
    Rig r;
    r.Start({FromCarol()});
    r.Mode(keeper::kModeHardLock);
    QVERIFY(r.Offered() == em::OfferedToMe{});
    Rig out;
    out.Start({FromCarol()});
    out.AcceptRow(QStringLiteral("m-carol"));
    out.Mode(keeper::kModeSafeLock);
    QVERIFY(out.Offered().rows.isEmpty());
    QVERIFY(out.Offered().acceptingMsgId.isEmpty());
    QCOMPARE(out.OutcomeLines(), inv::ExplainAccept(QStringLiteral("no_answer")).Lines());
    QVERIFY(!out.OutcomeLines().join(QLatin1Char(' ')).contains(QStringLiteral("carol")));
    out.Mode(keeper::kModeHardLock);
    QCOMPARE(out.OutcomeLines(), inv::ExplainAccept(QStringLiteral("no_answer")).Lines());
}

void InvitationsTest::RefusalsAreWorded() {
    const QStringList codes{QStringLiteral("no_answer"),          QStringLiteral("unknown_invitation"),
                            QStringLiteral("invitation_not_live"), QStringLiteral("invitation_lapsed"),
                            QStringLiteral("fingerprint_mismatch"), QStringLiteral("rendezvous_refused"),
                            QStringLiteral("rendezvous_unreachable"), QStringLiteral("import_failed"),
                            QStringLiteral("store_read_failed"),  QStringLiteral("bad_payload"),
                            QStringLiteral("backend_unavailable"), QStringLiteral("not_ready"),
                            QStringLiteral("build_failed"),       QStringLiteral("bad_request"),
                            QStringLiteral("encode_frame")};
    for (const QString& code : codes) {
        QVERIFY2(inv::ExplainAccept(code).worded, qPrintable(code));
    }
    QVERIFY(!inv::ExplainAccept(QString()).worded);
    QVERIFY(!inv::ExplainAccept(QStringLiteral("something_new")).worded);
    QCOMPARE(inv::ExplainAccept(QStringLiteral("something_new")).guidance,
             QStringList{QStringLiteral("The daemon refused with \"something_new\", which this build has no wording "
                                        "for.")});
    for (const QString& code : {QStringLiteral("no_answer"), QStringLiteral("store_read_failed"),
                                QStringLiteral("backend_unavailable"), QStringLiteral("not_ready"),
                                QStringLiteral("encode_frame")}) {
        QVERIFY2(inv::ExplainList(code).worded, qPrintable(code));
    }
    QVERIFY(!inv::ExplainList(QStringLiteral("something_new")).worded);
    QVERIFY(inv::DialFailed(QStringLiteral("Rendezvous-Unreachable")));
    QVERIFY(!inv::DialFailed(QStringLiteral("rendezvous_refused")));
}

void InvitationsTest::DeadlineSpelling() {
    QCOMPARE(inv::Deadline(0), QStringLiteral("not recorded"));
    const qint64 at = 2'000'000'000;
    const QString local = QDateTime::fromSecsSinceEpoch(at).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    QVERIFY(inv::Deadline(at).startsWith(local + QLatin1Char(' ')));
    QCOMPARE(inv::OfferedLine(0), QStringLiteral("they offered · lapses not recorded"));
    QCOMPARE(inv::RowName({}), QString::fromUtf8(inv::kUnnamedContact));
}

QTEST_GUILESS_MAIN(InvitationsTest)
#include "invitations_test.moc"
