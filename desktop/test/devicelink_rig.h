
#pragma once

#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>

#include <string_view>

#include "src/core/devicelink.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace devicelink_rig {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace dl = haoma::desktop::devicelink;
using em::LinkMode;
using em::LinkOutcome;
using em::LinkPhase;
using em::LinkStep;
using em::Source;

inline QString Word(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

inline QString Handle() { return QStringLiteral("h-0123456789abcdef"); }
inline QString Bob() { return QStringLiteral("peer-bob-0123456789"); }
inline QString SevenWords() { return QStringLiteral("acid bolt cleat dent fable gown junky"); }

inline constexpr qint64 kNowMs = 2'000'000'000'000;
inline constexpr qint64 kSecondMs = 1000;
inline constexpr qint64 kLinkedAt = 100;
inline constexpr qint64 kHourLater = (kNowMs / 1000) + 3600;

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
    [[nodiscard]] QString LastId(std::string_view type) const {
        return Of(type).last().value(QStringLiteral("id")).toString();
    }

    QList<QJsonObject> haoma;
};

inline QJsonObject Started(const QString& handle, qint64 expiresAt = kHourLater) {
    return {{QStringLiteral("handle_id"), handle},
            {QStringLiteral("words"), QJsonArray::fromStringList(SevenWords().split(QLatin1Char(' ')))},
            {QStringLiteral("expires_at"), expiresAt}};
}

inline QJsonObject Probe(const QString& handle, bool ready, const QString& error = {}) {
    return {{QStringLiteral("handle_id"), handle},
            {QStringLiteral("attempt"), 1},
            {QStringLiteral("ready"), ready},
            {QStringLiteral("error"), error},
            {QStringLiteral("at"), kNowMs / kSecondMs}};
}

inline QJsonObject Completed(const QString& handle, const QString& peerId) {
    return {{QStringLiteral("handle_id"), handle}, {QStringLiteral("peer_id"), peerId}};
}

inline QJsonObject Failed(const QString& handle, const QString& reason) {
    return {{QStringLiteral("handle_id"), handle}, {QStringLiteral("reason"), reason}};
}

inline QJsonObject Accepted(const QString& peerId, const QString& fingerprint, bool contactsCleared = false) {
    return {{QStringLiteral("peer_id"), peerId},
            {QStringLiteral("adopted_fingerprint"), fingerprint},
            {QStringLiteral("contacts_cleared"), contactsCleared}};
}

inline QJsonObject PinSet(bool accepted) {
    return {{QStringLiteral("accepted"), accepted},
            {QStringLiteral("salt_pushed"), 0},
            {QStringLiteral("siblings"), 1}};
}

inline QJsonObject GuardListed(bool set, const QString& peerId = {}, bool saltHeld = false) {
    QJsonArray siblings;
    if (!peerId.isEmpty()) {
        siblings.append(
            QJsonObject{{QStringLiteral("peer_id"), peerId}, {QStringLiteral("salt_held"), saltHeld}});
    }
    return {{QStringLiteral("set"), set}, {QStringLiteral("siblings"), siblings}};
}

inline QJsonObject Verified(bool answered, bool verified, const QString& reason = {}) {
    return {{QStringLiteral("answered"), answered}, {QStringLiteral("verified"), verified},
            {QStringLiteral("reason"), reason}};
}

inline bool LogContains(const em::LinkRun& run, const QString& substring) {
    for (const em::LinkLogLine& line : run.log) {
        if (line.text.contains(substring)) {
            return true;
        }
    }
    return false;
}

inline QJsonObject DevicesListed(const QString& peerId = {}, qint64 linkedAt = 0) {
    QJsonArray devices;
    if (!peerId.isEmpty()) {
        devices.append(QJsonObject{{QStringLiteral("peer_id"), peerId}, {QStringLiteral("linked_at"), linkedAt}});
    }
    return {{QStringLiteral("devices"), devices}};
}

inline QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

inline void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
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
    void ReplyId(const QString& id, std::string_view type, const QJsonObject& payload) { Frame(type, id, payload); }
    void Refuse(std::string_view request, const QString& code) {
        Frame(wire::kError, outbox.LastId(request), {{QStringLiteral("code"), code}});
    }
    void RefuseId(const QString& id, const QString& code) {
        Frame(wire::kError, id, {{QStringLiteral("code"), code}});
    }
    void Act(std::string_view action, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::Person, action, args);
    }
    void System(std::string_view event, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::System, event, args);
    }
    void TickAt(qint64 now) { System(em::system_events::kLinkTimer, {{QStringLiteral("now"), now}}); }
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
    void Pins(const QString& mine, const QString& other) {
        Act(em::person_actions::kLinkPins, {{QStringLiteral("mine"), mine}, {QStringLiteral("other"), other}});
    }
    void Words(const QString& text) { Act(em::person_actions::kLinkWords, {{QStringLiteral("text"), text}}); }
    void Invite() { Act(em::person_actions::kLinkInvite); }
    void Join() { Act(em::person_actions::kLinkJoin); }
    void CancelLink() { Act(em::person_actions::kLinkCancel); }
    void CloseLink() { Act(em::person_actions::kLinkClose); }
    void RetryPin() { Act(em::person_actions::kLinkRetryPin); }
    [[nodiscard]] qsizetype Sent(std::string_view type) const { return outbox.Of(type).size(); }
    [[nodiscard]] const em::LinkRun& Run() const {
        static const em::LinkRun kNone;
        const std::optional<em::LinkRun>& run = store.linkedDevices.run;
        return run.has_value() ? *run : kNone;
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

inline void StartInvite(Rig& r, const QString& mine = QStringLiteral("1234"),
                        const QString& other = QStringLiteral("5678")) {
    r.Connect();
    r.Pins(mine, other);
    r.Invite();
}

inline void StartJoin(Rig& r) {
    r.Connect();
    r.Pins(QStringLiteral("1234"), QStringLiteral("5678"));
    r.Words(SevenWords());
    r.Join();
}

inline void RunGuardToVerified(Rig& r, const QString& peerId) {
    r.Reply(wire::kSetDestroyPIN, wire::kDestroyPINSet, PinSet(true));
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, peerId, false));
    r.TickAt(r.Run().nextReadMs);
    r.Reply(wire::kGetDestroyPIN, wire::kDestroyPINListed, GuardListed(true, peerId, true));
    r.Reply(wire::kVerifyDestroyPIN, wire::kDestroyPINVerified, Verified(true, true));
}

class DeviceLinkTest : public QObject {
    Q_OBJECT

   private slots:
    void EachCheckRefusesAndKeepsCollecting();
    void NoDaemonRefusesTheButton();
    void OfferFailedPushEndsTheRun();
    void InvitePathLinksAndBothPinsCheckOut();
    void JoinPathLinksAndBothPinsCheckOut();
    void CompletionAsPushAndAgainClaimsOnce();
    void JoinRefusedRetriesLaterOrFails();
    void JoinNoAnswerByTimeoutAndByLostConnection();
    void EveryVerifyEnding();
    void PinRefusedThenRetryPin();
    void SaltWaitRunsOutWantsOneSync();
    void CloseReadOkThenFailedOkThenTwiceFailed();
    void CancelWithAndWithoutAHandle();
    void OldAnswerIsDroppedAlsoAfterANewRun();
    void ReconcileFourCases();
    void SoftLockDropsTypedSecrets();
    void LockThatStopsHaomaDropsEverything();
    void LockDuringTheSaltWaitEndsUnchecked();
    void NoPinNoWordAndNoKeyInTheLog();
    void CancelledOfferIsWithdrawnAndItsPushesDropped();
    void RefusedReconnectReadStillReconciles();
    void ExplainFailureBranches();
    void LogRowsSpinner();
    void PinNoteWord();
    void JoinWaitLineWord();
    void WaitingWinsAboveARun();
    void VerifyEveryEnding();
    void UnlinkAndDestroyEveryEnding();
    void PinShapeAndADestroyNeverWithoutItsPin();
    void OneActionAtATime();
    void NoDaemonRefusesAnAction();
    void StopWaitingOnlyWhileWaiting();
    void EachActionTimesOut();
    void LostConnectionAndOldAnswers();
    void LocksAndTheAction();
    void GuardOnlyRunSetsThePin();
    void NoActionPinInTheLog();
    void ActionWords();
};

}  
