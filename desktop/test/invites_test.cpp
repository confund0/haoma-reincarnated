
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QRegularExpression>

#include <string_view>

#include "src/core/contacts.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/invites.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace iv = haoma::desktop::invites;
using em::InviteOutcome;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString SevenWords() { return QStringLiteral("acid bolt cleat dent fable gown junky"); }
QString NotAWord() { return QStringLiteral("xylophonezz"); }
QString Handle() { return QStringLiteral("h-0123456789abcdef"); }
QString OtherHandle() { return QStringLiteral("h-fedcba9876543210"); }
QString Bob() { return QStringLiteral("peer-bob-0123456789"); }

constexpr qint64 kMsPerSecond = 1000;
constexpr qint64 kNow = 2'000'000'000;
constexpr qint64 kNowMs = kNow * kMsPerSecond;
constexpr qint64 kHourLater = kNow + 3600;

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

QJsonObject Started(const QString& handle) {
    return {{QStringLiteral("handle_id"), handle},
            {QStringLiteral("words"), QJsonArray::fromStringList(SevenWords().split(QLatin1Char(' ')))},
            {QStringLiteral("expires_at"), kHourLater}};
}

QJsonObject Probe(const QString& handle, bool ready, const QString& error = {}) {
    return {{QStringLiteral("handle_id"), handle},
            {QStringLiteral("attempt"), 1},
            {QStringLiteral("ready"), ready},
            {QStringLiteral("error"), error},
            {QStringLiteral("at"), kNow}};
}

QJsonObject Completed(const QString& handle, const QString& peerId) {
    return {{QStringLiteral("handle_id"), handle},
            {QStringLiteral("peer_id"), peerId},
            {QStringLiteral("nick"), QStringLiteral("bob")},
            {QStringLiteral("identity_fingerprint"), QStringLiteral("fp-bob")}};
}

QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
    CapturedLog().append(message);
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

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
              {{QStringLiteral("code"), code}, {QStringLiteral("message"), QStringLiteral("haoma's own text")}});
    }
    void Act(std::string_view action, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::Person, action, args);
    }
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
    void Connect() {
        System(em::system_events::kHaomaConnectionMade);
        Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    }
    void Invite(const QString& handle) {
        Act(em::person_actions::kInvite);
        Reply(wire::kPairOnionInvite, wire::kPairOnionStarted, Started(handle));
    }
    void Type(const QString& text) { Act(em::person_actions::kEditJoinWords, {{QStringLiteral("text"), text}}); }
    void Accept(const QString& text) {
        Type(text);
        Act(em::person_actions::kAccept);
    }
    [[nodiscard]] qsizetype Sent(std::string_view type) const { return outbox.Of(type).size(); }
    [[nodiscard]] const em::InvitesPart& Invites() const { return store.invites; }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

}  

class InvitesTest : public QObject {
    Q_OBJECT

   private slots:
    void InviteSendsAnEmptyBodyAndTheReplyAddsACard();
    void RefusedInviteChangesNothing();
    void NoInviteWithHaomaDown();
    void ProbeReadyShowsTheWordsAndTheSlowNote();
    void ProbeOfAnotherHandleChangesNothing();
    void CompletedMovesToRecentAndMarksFresh();
    void CompletedWithNoCardStillMarksFresh();
    void FailedMovesToRecentWithTheReason();
    void CancelSendsTheHandleAndItsReplyMovesToRecent();
    void CancelOnlyOnceAndOnlyALiveHandle();
    void RefusedCancelKeepsTheCard();
    void RecentIsCappedNewestFirst();
    void RenameAndDismissAreLocal();
    void AcceptSendsTheWordsAndWaits();
    void AcceptRefusesFewWordsAndWordsNotOfTheList();
    void AcceptWithHaomaDownSaysSo();
    void SecondAcceptWhileOneWaitsSendsNothing();
    void AcceptedEmptiesTheFormAndMarksFresh();
    void RefusalsHaveThePhonesLines();
    void UnknownCodeShowsTheCodeOnly();
    void SpentInvitationClearsTheWords();
    void TypingClearsTheRefusal();
    void OldAnswerIsDropped();
    void FramesAfterALockThatStopsHaomaBringNothingBack();
    void NoWordAndNoKeyInTheLog();
    void JoinTimesOutAsNoAnswer();
    void LostConnectionEndsTheJoinAndKeepsTheCards();
    void AcceptOnlyThroughTheWant();
    void OpeningTheRowClearsTheFreshMark();
    void SoftLockDropsOnlyTheTypedWords();
    void WordsDoNotChangeWhileAJoinWaits();
    void FailureWhileACancelIsOutEndsAsCancelled();
    void LockThatStopsHaomaDropsTheTab();
    void WordsLookValid();
    void TimesInThePhonesWords();
    void CountdownLines();
    void FreshToneComesAfterBusy();
};

void InvitesTest::InviteSendsAnEmptyBodyAndTheReplyAddsACard() {
    Rig r;
    r.Connect();
    r.Act(em::person_actions::kInvite);
    QCOMPARE(r.Sent(wire::kPairOnionInvite), 1);
    QVERIFY(!r.outbox.Of(wire::kPairOnionInvite).last().contains(QStringLiteral("payload")));
    r.Reply(wire::kPairOnionInvite, wire::kPairOnionStarted, Started(Handle()));
    QCOMPARE(r.Invites().live.size(), 1);
    const em::LiveInvite& card = r.Invites().live.first();
    QCOMPARE(card.handleId, Handle());
    QCOMPARE(card.words.join(QLatin1Char(' ')), SevenWords());
    QCOMPARE(card.expiresAt, kHourLater);
    QVERIFY(!card.ready);
    QCOMPARE(iv::PillOf(card), iv::Pill::Publishing);
    r.Invite(OtherHandle());
    QCOMPARE(r.Invites().live.size(), 2);
    r.Reply(wire::kPairOnionInvite, wire::kPairOnionStarted, Started(Handle()));
    QCOMPARE(r.Invites().live.size(), 2);
}

void InvitesTest::RefusedInviteChangesNothing() {
    Rig r;
    r.Connect();
    r.Act(em::person_actions::kInvite);
    const em::Store before = r.store;
    r.Refuse(wire::kPairOnionInvite, QStringLiteral("backend_unavailable"));
    QVERIFY(r.Invites() == before.invites);
    QVERIFY(r.Invites().join.error.isEmpty());
}

void InvitesTest::NoInviteWithHaomaDown() {
    Rig r;
    r.Act(em::person_actions::kInvite);
    QCOMPARE(r.Sent(wire::kPairOnionInvite), 0);
}

void InvitesTest::ProbeReadyShowsTheWordsAndTheSlowNote() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Invite(OtherHandle());
    r.Push(wire::kPairOnionProbe, Probe(Handle(), false, QStringLiteral("unreachable")));
    QVERIFY(!r.Invites().live.at(0).ready);
    r.Push(wire::kPairOnionProbe, Probe(Handle(), true));
    QVERIFY(r.Invites().live.at(0).ready);
    QCOMPARE(iv::PillOf(r.Invites().live.at(0)), iv::Pill::Ready);
    r.Push(wire::kPairOnionProbe, Probe(OtherHandle(), true, QStringLiteral("probe-timeout")));
    QCOMPARE(r.Invites().live.at(1).probeNote, QStringLiteral("probe-timeout"));
    QCOMPARE(iv::PillOf(r.Invites().live.at(1)), iv::Pill::ReadySlow);
    r.Push(wire::kPairOnionProbe, Probe(Handle(), true, QStringLiteral("probe-timeout")));
    QVERIFY(r.Invites().live.at(0).probeNote.isEmpty());
    QCOMPARE(iv::PillWords(iv::Pill::Publishing), QStringLiteral("publishing"));
    QCOMPARE(iv::PillWords(iv::Pill::ReadySlow), QStringLiteral("ready (slow)"));
    QCOMPARE(iv::PillWords(iv::Pill::Ready), QStringLiteral("ready"));
}

void InvitesTest::ProbeOfAnotherHandleChangesNothing() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    const em::Store before = r.store;
    r.Push(wire::kPairOnionProbe, Probe(OtherHandle(), true));
    QVERIFY(r.store == before);
}

void InvitesTest::CompletedMovesToRecentAndMarksFresh() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRenameInvite,
          {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("alias"), QStringLiteral(" Bob ")}});
    r.Push(wire::kPairOnionCompleted, Completed(Handle(), Bob()));
    QVERIFY(r.Invites().live.isEmpty());
    QCOMPARE(r.Invites().ended.size(), 1);
    const em::EndedInvite& ended = r.Invites().ended.first();
    QCOMPARE(ended.outcome, InviteOutcome::Paired);
    QCOMPARE(ended.alias, QStringLiteral("Bob"));
    QCOMPARE(ended.peerId, Bob());
    QCOMPARE(iv::EndedGlyph(ended.outcome), QStringLiteral("✓"));
    QCOMPARE(iv::EndedName(ended), QStringLiteral("Bob"));
    QCOMPARE(iv::EndedDetail(ended), QStringLiteral("paired with bob · peer-bob"));
    QVERIFY(r.store.contacts.fresh.contains(Bob()));
}

void InvitesTest::CompletedWithNoCardStillMarksFresh() {
    Rig r;
    r.Connect();
    r.Push(wire::kPairOnionCompleted, Completed(OtherHandle(), Bob()));
    QVERIFY(r.Invites().ended.isEmpty());
    QVERIFY(r.store.contacts.fresh.contains(Bob()));
}

void InvitesTest::FailedMovesToRecentWithTheReason() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Push(wire::kPairOnionFailed, {{QStringLiteral("handle_id"), Handle()},
                                    {QStringLiteral("reason"), QStringLiteral("timeout")},
                                    {QStringLiteral("detail"), QStringLiteral("haoma's detail")}});
    QVERIFY(r.Invites().live.isEmpty());
    const em::EndedInvite& ended = r.Invites().ended.first();
    QCOMPARE(ended.outcome, InviteOutcome::Failed);
    QCOMPARE(iv::EndedGlyph(ended.outcome), QStringLiteral("✗"));
    QCOMPARE(iv::EndedName(ended), QStringLiteral("Untitled"));
    QCOMPARE(iv::EndedDetail(ended), QStringLiteral("failed: timeout"));
    em::EndedInvite noReason = ended;
    noReason.reason.clear();
    QCOMPARE(iv::EndedDetail(noReason), QStringLiteral("failed: unknown"));
    QVERIFY(r.store.contacts.fresh.isEmpty());
}

void InvitesTest::CancelSendsTheHandleAndItsReplyMovesToRecent() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    QCOMPARE(r.Sent(wire::kPairOnionCancel), 1);
    QCOMPARE(r.outbox.LastPayload(wire::kPairOnionCancel), (QJsonObject{{QStringLiteral("handle_id"), Handle()}}));
    QCOMPARE(r.Invites().live.size(), 1);
    r.Reply(wire::kPairOnionCancel, wire::kPairOnionCancelled, {});
    QVERIFY(r.Invites().live.isEmpty());
    QCOMPARE(r.Invites().ended.first().outcome, InviteOutcome::Cancelled);
    QCOMPARE(iv::EndedGlyph(InviteOutcome::Cancelled), QStringLiteral("○"));
    QCOMPARE(iv::EndedDetail(r.Invites().ended.first()), QStringLiteral("cancelled"));
    QVERIFY(r.Invites().cancels.isEmpty());
}

void InvitesTest::CancelOnlyOnceAndOnlyALiveHandle() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), OtherHandle()}});
    QCOMPARE(r.Sent(wire::kPairOnionCancel), 1);
    r.Frame(wire::kPairOnionCancelled, QStringLiteral("h999"), {});
    QCOMPARE(r.Invites().live.size(), 1);
}

void InvitesTest::RefusedCancelKeepsTheCard() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    r.Refuse(wire::kPairOnionCancel, QStringLiteral("unknown_handle"));
    QCOMPARE(r.Invites().live.size(), 1);
    QVERIFY(r.Invites().cancels.isEmpty());
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    QCOMPARE(r.Sent(wire::kPairOnionCancel), 2);
}

void InvitesTest::RecentIsCappedNewestFirst() {
    Rig r;
    r.Connect();
    constexpr int kMore = iv::kEndedCap + 2;
    for (int i = 0; i < kMore; ++i) {
        const QString handle = QStringLiteral("h-%1").arg(i);
        r.Invite(handle);
        r.Push(wire::kPairOnionFailed, {{QStringLiteral("handle_id"), handle}, {QStringLiteral("reason"), handle}});
    }
    QCOMPARE(r.Invites().ended.size(), iv::kEndedCap);
    QCOMPARE(r.Invites().ended.first().handleId, QStringLiteral("h-%1").arg(kMore - 1));
    QCOMPARE(r.Invites().ended.last().handleId, QStringLiteral("h-%1").arg(kMore - iv::kEndedCap));
}

void InvitesTest::RenameAndDismissAreLocal() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    const qsizetype frames = r.outbox.haoma.size();
    r.Act(em::person_actions::kRenameInvite,
          {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("alias"), QStringLiteral("  Bob  ")}});
    QCOMPARE(r.Invites().live.first().alias, QStringLiteral("Bob"));
    r.Push(wire::kPairOnionFailed, {{QStringLiteral("handle_id"), Handle()}});
    r.Act(em::person_actions::kDismissInvite, {{QStringLiteral("handle_id"), Handle()}});
    QVERIFY(r.Invites().ended.isEmpty());
    QCOMPARE(r.outbox.haoma.size(), frames);
}

void InvitesTest::AcceptSendsTheWordsAndWaits() {
    Rig r;
    r.Connect();
    r.Accept(QStringLiteral("  ACID bolt\tcleat dent\nfable gown junky "));
    QCOMPARE(r.Sent(wire::kPairOnionAccept), 1);
    const QJsonObject payload = r.outbox.LastPayload(wire::kPairOnionAccept);
    QCOMPARE(payload.keys(), QStringList{QStringLiteral("words")});
    QCOMPARE(payload.value(QStringLiteral("words")).toArray().size(), 7);
    QCOMPARE(payload.value(QStringLiteral("words")).toArray().first().toString(), QStringLiteral("ACID"));
    const em::PairJoin& join = r.Invites().join;
    QCOMPARE(join.outId, r.outbox.LastId(wire::kPairOnionAccept));
    QVERIFY(join.waitingSinceMs > 0);
    QVERIFY(join.want.isEmpty());
    QVERIFY(join.error.isEmpty());
}

void InvitesTest::AcceptRefusesFewWordsAndWordsNotOfTheList() {
    Rig r;
    r.Connect();
    r.Accept(QStringLiteral("acid bolt"));
    QCOMPARE(r.Invites().join.error, QStringLiteral("Need the 7 words from the invite."));
    r.Accept(QStringLiteral("acid bolt cleat dent fable gown ") + NotAWord());
    QCOMPARE(r.Invites().join.error, QStringLiteral("One of the words is wrong, so check the seven words and try again."));
    r.Accept(QStringLiteral("acid bolt cleat"));
    QCOMPARE(r.Invites().join.error, QStringLiteral("One of the words is wrong, so check the seven words and try again."));
    QCOMPARE(r.Sent(wire::kPairOnionAccept), 0);
    QCOMPARE(r.Invites().join.waitingSinceMs, 0);
}

void InvitesTest::AcceptWithHaomaDownSaysSo() {
    Rig r;
    r.Accept(SevenWords());
    QCOMPARE(r.Sent(wire::kPairOnionAccept), 0);
    QCOMPARE(r.Invites().join.error, QStringLiteral("daemon not connected"));
    QCOMPARE(r.Invites().join.waitingSinceMs, 0);
    QCOMPARE(r.Invites().join.words, SevenWords());
}

void InvitesTest::SecondAcceptWhileOneWaitsSendsNothing() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    const qint64 first = r.Invites().join.waitingSinceMs;
    r.Act(em::person_actions::kAccept);
    QCOMPARE(r.Sent(wire::kPairOnionAccept), 1);
    QCOMPARE(r.Invites().join.waitingSinceMs, first);
    QVERIFY(r.Invites().join.want.isEmpty());
}

void InvitesTest::AcceptedEmptiesTheFormAndMarksFresh() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    r.Reply(wire::kPairOnionAccept, wire::kPairOnionAccepted,
            {{QStringLiteral("peer_id"), Bob()},
             {QStringLiteral("nick"), QStringLiteral("bob")},
             {QStringLiteral("identity_fingerprint"), QStringLiteral("fp-bob")}});
    QVERIFY(r.Invites().join == em::PairJoin{});
    QVERIFY(r.store.contacts.fresh.contains(Bob()));
}

void InvitesTest::RefusalsHaveThePhonesLines() {
    struct Case {
        const char* code;
        const char* line;
        bool torSlow;
    };
    const QList<Case> cases{
        {"onion_accept_failed", iv::kJoinTorSlow, true},
        {"backend_unavailable", iv::kJoinTorSlow, true},
        {"join_words_invalid", iv::kJoinWordsWrong, false},
        {"no_answer", iv::kJoinNoAnswer, false},
    };
    for (const Case& c : cases) {
        Rig r;
        r.Connect();
        r.Accept(SevenWords());
        r.Refuse(wire::kPairOnionAccept, QString::fromUtf8(c.code));
        const em::PairJoin& join = r.Invites().join;
        QCOMPARE(join.error, QString::fromUtf8(c.line));
        QCOMPARE(iv::TorSlow(join.error), c.torSlow);
        QCOMPARE(join.waitingSinceMs, 0);
        QVERIFY(join.outId.isEmpty());
        QCOMPARE(join.words, SevenWords());
    }
}

void InvitesTest::UnknownCodeShowsTheCodeOnly() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    r.Refuse(wire::kPairOnionAccept, QStringLiteral("import_failed"));
    QCOMPARE(r.Invites().join.error, QStringLiteral("error: import_failed"));
    QVERIFY(!r.Invites().join.error.contains(QStringLiteral("haoma's own text")));
}

void InvitesTest::SpentInvitationClearsTheWords() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    r.Refuse(wire::kPairOnionAccept, QStringLiteral("join_invitation_spent"));
    QCOMPARE(r.Invites().join.error, QString::fromUtf8(iv::kJoinInvitationSpent));
    QVERIFY(r.Invites().join.words.isEmpty());
}

void InvitesTest::TypingClearsTheRefusal() {
    Rig r;
    r.Connect();
    r.Accept(QStringLiteral("acid"));
    QVERIFY(!r.Invites().join.error.isEmpty());
    r.Type(QStringLiteral("acid bolt"));
    QVERIFY(r.Invites().join.error.isEmpty());
    QCOMPARE(r.Invites().join.words, QStringLiteral("acid bolt"));
}

void InvitesTest::OldAnswerIsDropped() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    const QString first = r.outbox.LastId(wire::kPairOnionAccept);
    const qint64 sentSecond = r.Invites().join.waitingSinceMs / kMsPerSecond;
    r.TickAt(sentSecond + (iv::kJoinTimeoutMs / kMsPerSecond) + 1);
    QVERIFY(r.dispatcher.IsPending(first));
    r.Type(SevenWords());
    r.Act(em::person_actions::kAccept);
    QCOMPARE(r.Sent(wire::kPairOnionAccept), 2);
    const QString second = r.outbox.LastId(wire::kPairOnionAccept);
    r.Frame(wire::kPairOnionAccepted, first, {{QStringLiteral("peer_id"), Bob()}});
    QCOMPARE(r.Invites().join.outId, second);
    QVERIFY(r.store.contacts.fresh.isEmpty());
    QVERIFY(r.Invites().join.error.isEmpty());
    r.Accept(SevenWords());
    const qint64 secondSecond = r.Invites().join.waitingSinceMs / kMsPerSecond;
    r.TickAt(secondSecond + (iv::kJoinTimeoutMs / kMsPerSecond) + 1);
    r.Type(SevenWords());
    r.Act(em::person_actions::kAccept);
    const QString third = r.outbox.LastId(wire::kPairOnionAccept);
    r.Frame(wire::kError, second, {{QStringLiteral("code"), QStringLiteral("join_words_invalid")}});
    QCOMPARE(r.Invites().join.outId, third);
    QVERIFY(r.Invites().join.error.isEmpty());
}

void InvitesTest::FramesAfterALockThatStopsHaomaBringNothingBack() {
    Rig r;
    r.Connect();
    r.Act(em::person_actions::kInvite);
    r.Mode(keeper::kModeSafeLock);
    r.Reply(wire::kPairOnionInvite, wire::kPairOnionStarted, Started(Handle()));
    QVERIFY(r.Invites().live.isEmpty());
    r.Push(wire::kPairOnionCompleted, Completed(Handle(), Bob()));
    QVERIFY(r.store.contacts.fresh.isEmpty());
}

void InvitesTest::NoWordAndNoKeyInTheLog() {
    const LogCapture capture;
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRenameInvite,
          {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("alias"), QStringLiteral("zelda")}});
    r.Push(wire::kPairOnionProbe, Probe(Handle(), true));
    QString typed;
    for (const QChar c : SevenWords()) {
        typed.append(c);
        r.Type(typed);
    }
    r.Act(em::person_actions::kAccept);
    r.Refuse(wire::kPairOnionAccept, QStringLiteral("onion_accept_failed"));
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(QStringLiteral("zelda")), qPrintable(line));
        QVERIFY2(!line.contains(Handle()), qPrintable(line));
        QVERIFY2(!line.contains(Word(em::person_actions::kEditJoinWords)), qPrintable(line));
        for (const QString& word : SevenWords().split(QLatin1Char(' '))) {
            const QRegularExpression whole(QStringLiteral("\\b%1\\b").arg(word),
                                           QRegularExpression::CaseInsensitiveOption);
            QVERIFY2(!whole.match(line).hasMatch(), qPrintable(line));
        }
    }
}

void InvitesTest::JoinTimesOutAsNoAnswer() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    const qint64 sentSecond = r.Invites().join.waitingSinceMs / kMsPerSecond;
    r.TickAt(sentSecond + (iv::kJoinTimeoutMs / kMsPerSecond) - 1);
    QVERIFY(!r.Invites().join.outId.isEmpty());
    r.TickAt(sentSecond + (iv::kJoinTimeoutMs / kMsPerSecond) + 1);
    QVERIFY(r.Invites().join.outId.isEmpty());
    QCOMPARE(r.Invites().join.error, QString::fromUtf8(iv::kJoinNoAnswer));
    QCOMPARE(r.Invites().join.words, SevenWords());
}

void InvitesTest::LostConnectionEndsTheJoinAndKeepsTheCards() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    r.Accept(SevenWords());
    r.System(em::system_events::kHaomaConnectionLost);
    QCOMPARE(r.Invites().join.error, QString::fromUtf8(iv::kJoinNoAnswer));
    QVERIFY(r.Invites().join.outId.isEmpty());
    QVERIFY(r.Invites().cancels.isEmpty());
    QCOMPARE(r.Invites().live.size(), 1);
}

void InvitesTest::AcceptOnlyThroughTheWant() {
    Rig r;
    r.Connect();
    const QString id = r.dispatcher.Request(Source::Haoma, wire::kPairOnionAccept,
                                            {{QStringLiteral("words"), QJsonArray{QStringLiteral("acid")}}});
    QVERIFY(id.isEmpty());
    QCOMPARE(r.Sent(wire::kPairOnionAccept), 0);
}

void InvitesTest::OpeningTheRowClearsTheFreshMark() {
    Rig r;
    r.Connect();
    r.Push(wire::kPairOnionCompleted, Completed(Handle(), Bob()));
    r.Push(wire::kPairOnionCompleted, Completed(OtherHandle(), QStringLiteral("peer-carol")));
    r.Act(em::person_actions::kOpenContactPage, {{QStringLiteral("peer_id"), Bob()}});
    QVERIFY(!r.store.contacts.fresh.contains(Bob()));
    QVERIFY(r.store.contacts.fresh.contains(QStringLiteral("peer-carol")));
    r.Act(em::person_actions::kOpenContactChat, {{QStringLiteral("peer_id"), QStringLiteral("peer-carol")}});
    QVERIFY(r.store.contacts.fresh.isEmpty());
}

void InvitesTest::SoftLockDropsOnlyTheTypedWords() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Push(wire::kPairOnionCompleted, Completed(OtherHandle(), Bob()));
    r.Accept(QStringLiteral("acid bolt"));
    r.Mode(keeper::kModeSoftLock);
    QVERIFY(r.Invites().join.words.isEmpty());
    QVERIFY(r.Invites().join.error.isEmpty());
    r.Mode(keeper::kModeUnlocked);
    r.Accept(SevenWords());
    const QString out = r.Invites().join.outId;
    r.Mode(keeper::kModeSoftLock);
    QCOMPARE(r.Invites().join.outId, out);
    QVERIFY(r.Invites().join.waitingSinceMs > 0);
    QVERIFY(r.Invites().join.words.isEmpty());
    QCOMPARE(r.Invites().live.size(), 1);
    QVERIFY(r.store.contacts.fresh.contains(Bob()));
    r.Reply(wire::kPairOnionAccept, wire::kPairOnionAccepted, {{QStringLiteral("peer_id"), Bob()}});
    QVERIFY(r.Invites().join.outId.isEmpty());
}

void InvitesTest::WordsDoNotChangeWhileAJoinWaits() {
    Rig r;
    r.Connect();
    r.Accept(SevenWords());
    r.Type(QStringLiteral("acid"));
    QCOMPARE(r.Invites().join.words, SevenWords());
}

void InvitesTest::FailureWhileACancelIsOutEndsAsCancelled() {
    Rig r;
    r.Connect();
    r.Invite(Handle());
    r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
    r.Push(wire::kPairOnionFailed,
           {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("reason"), QStringLiteral("wait_failed")}});
    QCOMPARE(r.Invites().ended.size(), 1);
    QCOMPARE(r.Invites().ended.first().outcome, InviteOutcome::Cancelled);
    QVERIFY(r.Invites().cancels.isEmpty());
    r.Reply(wire::kPairOnionCancel, wire::kPairOnionCancelled, {});
    QCOMPARE(r.Invites().ended.size(), 1);
}

void InvitesTest::LockThatStopsHaomaDropsTheTab() {
    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig r;
        r.Connect();
        r.Invite(Handle());
        r.Invite(OtherHandle());
        r.Push(wire::kPairOnionFailed, {{QStringLiteral("handle_id"), OtherHandle()}});
        r.Push(wire::kPairOnionCompleted, Completed(QStringLiteral("h-x"), Bob()));
        r.Act(em::person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), Handle()}});
        r.Accept(SevenWords());
        r.Mode(mode);
        QVERIFY(r.Invites().live.isEmpty());
        QVERIFY(r.Invites().ended.isEmpty());
        QVERIFY(r.Invites().cancels.isEmpty());
        const em::PairJoin& join = r.Invites().join;
        QVERIFY(join.outId.isEmpty());
        QCOMPARE(join.waitingSinceMs, 0);
        QVERIFY(join.words.isEmpty());
        QCOMPARE(join.error, QString::fromUtf8(iv::kJoinNoAnswer));
        QVERIFY(r.store.contacts.fresh.isEmpty());
    }
}

void InvitesTest::WordsLookValid() {
    QVERIFY(iv::LooksValid(iv::SplitWords(SevenWords())));
    QVERIFY(iv::LooksValid(iv::SplitWords(SevenWords().toUpper())));
    QVERIFY(!iv::LooksValid(iv::SplitWords(QStringLiteral("acid bolt cleat dent fable gown"))));
    QVERIFY(!iv::LooksValid(iv::SplitWords(SevenWords() + QStringLiteral(" acid"))));
    QVERIFY(!iv::LooksValid(iv::SplitWords(QStringLiteral("acid bolt cleat dent fable gown ") + NotAWord())));
    QCOMPARE(iv::SplitWords(QStringLiteral(" a  b\tc\n")), (QStringList{QStringLiteral("a"), QStringLiteral("b"),
                                                                         QStringLiteral("c")}));
    QVERIFY(iv::SplitWords(QStringLiteral("   ")).isEmpty());
}

void InvitesTest::TimesInThePhonesWords() {
    constexpr qint64 kMinute = 60;
    constexpr qint64 kHour = 3600;
    constexpr qint64 kDay = 86400;
    QCOMPARE(iv::Remaining(kNow, 0), QStringLiteral("—"));
    QCOMPARE(iv::Remaining(kNow, kNow), QStringLiteral("expired"));
    QCOMPARE(iv::Remaining(kNow, kNow + 30), QStringLiteral("in <1m"));
    QCOMPARE(iv::Remaining(kNow, kNow + (5 * kMinute) + 1), QStringLiteral("in 5m"));
    QCOMPARE(iv::Remaining(kNow, kNow + kHour + (5 * kMinute)), QStringLiteral("in 1h5m"));
    QCOMPARE(iv::EndedAgo(kNow, 0), QStringLiteral("—"));
    QCOMPARE(iv::EndedAgo(kNow, kNow + 5), QStringLiteral("now"));
    QCOMPARE(iv::EndedAgo(kNow, kNow - 59), QStringLiteral("now"));
    QCOMPARE(iv::EndedAgo(kNow, kNow - (5 * kMinute)), QStringLiteral("5m"));
    QCOMPARE(iv::EndedAgo(kNow, kNow - (3 * kHour)), QStringLiteral("3h"));
    QCOMPARE(iv::EndedAgo(kNow, kNow - (2 * kDay)), QStringLiteral("2d"));
    em::LiveInvite card;
    card.handleId = Handle();
    constexpr qint64 kFiveMinutes = 300;
    card.expiresAt = kNow + kFiveMinutes + 1;
    QCOMPARE(iv::HandleLine(card, kNow), QStringLiteral("Handle h-012345 · expires in 5m"));
    QCOMPARE(iv::ActiveTitle(2), QStringLiteral("Active invites (2)"));
    QCOMPARE(iv::DefaultNickBanner(QString()),
             QStringLiteral("Heads-up — your nick is still '(unset)'. Set it via Settings → Profile before pairing "
                            "for real (the joiner sees it as your label)."));
}

void InvitesTest::CountdownLines() {
    constexpr qint64 kSecond = 1000;
    QCOMPARE(iv::JoinSecondsLeft(kNowMs, kNowMs), iv::kJoinerDialSeconds);
    QCOMPARE(iv::JoinWaitLine(kNowMs, kNowMs + 1), QStringLiteral("Waiting for Tor: 120 seconds left."));
    QCOMPARE(iv::JoinWaitLine(kNowMs, kNowMs + (119 * kSecond)), QStringLiteral("Waiting for Tor: 1 second left."));
    QCOMPARE(iv::JoinWaitLine(kNowMs, kNowMs + (120 * kSecond)), QStringLiteral("Waiting for Tor: no answer yet."));
    QVERIFY(!iv::JoinFailureLine(QStringLiteral("import_failed")).has_value());
}

void InvitesTest::FreshToneComesAfterBusy() {
    em::PeerEntry peer;
    peer.id = Bob();
    peer.nick = QStringLiteral("bob");
    QCOMPARE(em::contacts::NameTone(peer, true), em::contacts::Tone::Fresh);
    peer.chatty = QStringLiteral("available");
    QCOMPARE(em::contacts::NameTone(peer, true), em::contacts::Tone::Fresh);
    peer.chatty = QStringLiteral("busy");
    QCOMPARE(em::contacts::NameTone(peer, true), em::contacts::Tone::Busy);
    peer.chatty.clear();
    peer.unreachable = true;
    QCOMPARE(em::contacts::NameTone(peer, true), em::contacts::Tone::Unreachable);
}

QTEST_GUILESS_MAIN(InvitesTest)
#include "invites_test.moc"
