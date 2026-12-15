
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>

#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"
#include "src/core/timeline.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Alice() { return QStringLiteral("c-alice"); }
QString Bob() { return QStringLiteral("c-bob"); }

QJsonObject Chat(const QString& chatId, const QString& peerId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("peer_id"), peerId},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("retention_ttl"), 0},
            {QStringLiteral("created_at"), 1}};
}

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray&  ) override {}
    void ToDisk(const QJsonObject&  ) override {}

    QList<QJsonObject> haoma;
};

struct Rig {
    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    [[nodiscard]] QString LastId(std::string_view request) const {
        QString id;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(request)) {
                id = frame.value(QStringLiteral("id")).toString();
            }
        }
        return id;
    }
    [[nodiscard]] QList<QJsonObject> Sends() const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(wire::kSendText)) {
                found.append(frame);
            }
        }
        return found;
    }
    void System(std::string_view event) { dispatcher.OnAction(Source::System, event); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice(), QStringLiteral("p-alice")),
                                                    Chat(Bob(), QStringLiteral("p-bob"))}}});
        outbox.haoma.clear();
        heard.clear();
    }
    void Type(const QString& chatId, const QString& text) {
        dispatcher.OnAction(Source::Person, person::kTypeMessage,
                            {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("text"), text}});
    }
    void Send(const QString& chatId, const QString& text) {
        dispatcher.OnAction(Source::Person, person::kSend,
                            {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("text"), text}});
    }
    [[nodiscard]] QList<em::PendingText> Pending(const QString& chatId) const {
        return store.timeline.chats.value(chatId).pending;
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    QList<em::PartSet> heard;
    Rig() {
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet  ) { heard.append(parts); });
    }
};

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

}  

class SendTest : public QObject {
    Q_OBJECT

   private slots:
    void SendAsksSendTextToThePeer();
    void BlankTextSendsNothing();
    void NotConnectedFailsAtOnce();
    void ChatNotHeldOrWithNoPeerFails();
    void RefusalFailsWithWordsForTheCode();
    void TextSentThenItsRowReplaceTheText();
    void ConnectionLostFailsTheUnanswered();
    void DraftIsKeptPerChat();
    void SoftLockKeepsTheDraftsSafeAndHardDropThem();
    void NothingWhileLocked();
    void ChatGoneDropsItsDraft();
    void NoTextInTheLog();
};

void SendTest::SendAsksSendTextToThePeer() {
    Rig rig;
    rig.Messenger();
    rig.Type(Alice(), QStringLiteral("  hello  "));
    rig.Send(Alice(), QStringLiteral("  hello  "));
    QCOMPARE(rig.Sends().size(), 1);
    const QJsonObject payload = rig.Sends().at(0).value(QStringLiteral("payload")).toObject();
    QCOMPARE(payload, (QJsonObject{{QStringLiteral("peer_id"), QStringLiteral("p-alice")},
                                   {QStringLiteral("text"), QStringLiteral("hello")}}));
    const QList<em::PendingText> pending = rig.Pending(Alice());
    QCOMPARE(pending.size(), 1);
    QCOMPARE(pending.at(0).requestId, rig.LastId(wire::kSendText));
    QCOMPARE(pending.at(0).text, QStringLiteral("hello"));
    QCOMPARE(pending.at(0).serial, 1U);
    QVERIFY(pending.at(0).at > 0);
    QVERIFY(pending.at(0).failReason.isEmpty());
    QVERIFY(!rig.store.drafts.messages.contains(Alice()));
    QVERIFY(!rig.store.timeline.sendAsk);
    QVERIFY(!rig.heard.isEmpty() && rig.heard.last().Has(em::Part::Timeline));
    rig.Send(Alice(), QStringLiteral("again"));
    QCOMPARE(rig.Sends().size(), 2);
    QCOMPARE(rig.Pending(Alice()).at(1).serial, 2U);
    QCOMPARE(rig.Pending(Alice()).at(1).requestId, rig.LastId(wire::kSendText));
    QVERIFY(rig.Pending(Alice()).at(0).requestId != rig.Pending(Alice()).at(1).requestId);
}

void SendTest::BlankTextSendsNothing() {
    Rig rig;
    rig.Messenger();
    rig.Type(Alice(), QStringLiteral(" \n "));
    rig.Send(Alice(), QStringLiteral(" \n "));
    QVERIFY(rig.Sends().isEmpty());
    QVERIFY(rig.Pending(Alice()).isEmpty());
    QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral(" \n "));
}

void SendTest::NotConnectedFailsAtOnce() {
    Rig rig;
    rig.Messenger();
    rig.System(system_events::kHaomaConnectionLost);
    QString seen;
    rig.dispatcher.SetListener([&rig, &seen](em::PartSet  , em::ViewSet  ) {
        const QList<em::PendingText> pending = rig.Pending(Alice());
        seen = pending.isEmpty() ? QStringLiteral("none") : pending.last().failReason;
    });
    rig.Send(Alice(), QStringLiteral("hello"));
    QCOMPARE(seen, QString(em::kNotConnected));
    rig.dispatcher.SetListener([&rig](em::PartSet parts, em::ViewSet  ) { rig.heard.append(parts); });
    QVERIFY(rig.Sends().isEmpty());
    QCOMPARE(rig.Pending(Alice()).size(), 1);
    QCOMPARE(rig.Pending(Alice()).at(0).failReason, em::kNotConnected);
    QVERIFY(rig.Pending(Alice()).at(0).requestId.isEmpty());
}

void SendTest::ChatNotHeldOrWithNoPeerFails() {
    Rig rig;
    rig.Messenger();
    rig.Send(QStringLiteral("c-gone"), QStringLiteral("hello"));
    QCOMPARE(rig.Pending(QStringLiteral("c-gone")).size(), 1);
    QCOMPARE(rig.Pending(QStringLiteral("c-gone")).at(0).failReason, em::kChatNotFound);
    rig.Frame(wire::kChatUpdated, {}, {{QStringLiteral("chat"), Chat(QStringLiteral("c-inherited"), QString())}});
    QVERIFY(rig.store.chats.rows.size() == 3);
    rig.Send(QStringLiteral("c-inherited"), QStringLiteral("hello"));
    QCOMPARE(rig.Pending(QStringLiteral("c-inherited")).at(0).failReason, em::kChatNotFound);
    QVERIFY(rig.Sends().isEmpty());
    QVERIFY(!rig.store.timeline.sendAsk);
}

void SendTest::RefusalFailsWithWordsForTheCode() {
    Rig rig;
    rig.Messenger();
    rig.Send(Alice(), QStringLiteral("one"));
    const QString first = rig.LastId(wire::kSendText);
    rig.Send(Alice(), QStringLiteral("two"));
    const QString second = rig.LastId(wire::kSendText);
    rig.heard.clear();
    rig.Frame(wire::kError, first,
              {{QStringLiteral("code"), QStringLiteral("encrypt_failed")},
               {QStringLiteral("message"), QStringLiteral("no session at abc.onion")}});
    QCOMPARE(rig.Pending(Alice()).at(0).failReason, QStringLiteral("no session with the contact yet"));
    QVERIFY(rig.Pending(Alice()).at(1).failReason.isEmpty());
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard.at(0).Has(em::Part::Timeline));
    rig.Frame(wire::kError, second, {{QStringLiteral("code"), QStringLiteral("internal")}});
    QCOMPARE(rig.Pending(Alice()).at(1).failReason, QStringLiteral("internal"));
    rig.Send(Alice(), QStringLiteral("three"));
    rig.dispatcher.OnAction(Source::Person, person::kSelectChat, {{QStringLiteral("chat_id"), Alice()}});
    rig.Frame(wire::kError, rig.LastId(wire::kListTimeline), {{QStringLiteral("code"), QStringLiteral("internal")}});
    QVERIFY(rig.Pending(Alice()).at(2).failReason.isEmpty());
}

void SendTest::TextSentThenItsRowReplaceTheText() {
    Rig rig;
    rig.Messenger();
    rig.Send(Alice(), QStringLiteral("hello"));
    rig.Frame(wire::kTextSent, rig.LastId(wire::kSendText),
              {{QStringLiteral("msg_id"), QStringLiteral("m1")}, {QStringLiteral("envelope_id"), QStringLiteral("e1")}});
    QCOMPARE(rig.Pending(Alice()).size(), 1);
    QCOMPARE(rig.Pending(Alice()).at(0).msgId, QStringLiteral("m1"));
    const QJsonObject row{{QStringLiteral("recv_seq"), 1},
                          {QStringLiteral("chat_id"), Alice()},
                          {QStringLiteral("direction"), QStringLiteral("out")},
                          {QStringLiteral("kind"), QStringLiteral("text")},
                          {QStringLiteral("display_ts"), 1},
                          {QStringLiteral("msg_id"), QStringLiteral("m1")},
                          {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), QStringLiteral("hello")}}}};
    rig.Frame(wire::kTimelineEvent, {}, {{QStringLiteral("event"), row}});
    QVERIFY(rig.Pending(Alice()).isEmpty());
    QCOMPARE(rig.store.timeline.chats.value(Alice()).rows.size(), 1);
}

void SendTest::ConnectionLostFailsTheUnanswered() {
    Rig rig;
    rig.Messenger();
    rig.Send(Alice(), QStringLiteral("answered"));
    rig.Frame(wire::kTextSent, rig.LastId(wire::kSendText), {{QStringLiteral("msg_id"), QStringLiteral("m1")}});
    rig.Send(Alice(), QStringLiteral("refused"));
    rig.Frame(wire::kError, rig.LastId(wire::kSendText), {{QStringLiteral("code"), QStringLiteral("unknown_peer")}});
    rig.Send(Bob(), QStringLiteral("out"));
    rig.heard.clear();
    rig.System(system_events::kHaomaConnectionLost);
    QVERIFY(rig.Pending(Alice()).at(0).failReason.isEmpty());
    QCOMPARE(rig.Pending(Alice()).at(1).failReason, QStringLiteral("contact not found"));
    QCOMPARE(rig.Pending(Bob()).at(0).failReason, em::kNoAnswer);
    QVERIFY(!rig.heard.isEmpty() && rig.heard.last().Has(em::Part::Timeline));
    rig.System(system_events::kHaomaConnectionMade);
    QCOMPARE(rig.Pending(Bob()).at(0).failReason, em::kNoAnswer);
}

void SendTest::DraftIsKeptPerChat() {
    Rig rig;
    rig.Messenger();
    rig.Type(Alice(), QStringLiteral("a"));
    rig.Type(Bob(), QStringLiteral("b"));
    QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral("a"));
    QCOMPARE(rig.store.drafts.messages.value(Bob()), QStringLiteral("b"));
    rig.heard.clear();
    rig.Type(Alice(), QStringLiteral("a"));
    QVERIFY(rig.heard.isEmpty());
    rig.Type(Alice(), QStringLiteral("ab"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(!rig.heard.at(0).Has(em::Part::Timeline));
    rig.Type(Alice(), QString());
    QVERIFY(!rig.store.drafts.messages.contains(Alice()));
    QVERIFY(rig.Sends().isEmpty());
}

void SendTest::SoftLockKeepsTheDraftsSafeAndHardDropThem() {
    {
        Rig rig;
        rig.Messenger();
        rig.Type(Alice(), QStringLiteral("a"));
        rig.Send(Bob(), QStringLiteral("b"));
        rig.Mode(keeper::kModeSoftLock);
        QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral("a"));
        QCOMPARE(rig.Pending(Bob()).size(), 1);
    }
    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Messenger();
        rig.Type(Alice(), QStringLiteral("a"));
        rig.Send(Bob(), QStringLiteral("b"));
        rig.Mode(mode);
        QVERIFY2(rig.store.drafts.messages.isEmpty(), mode.data());
        QVERIFY2(rig.Pending(Bob()).isEmpty(), mode.data());
    }
}

void SendTest::NothingWhileLocked() {
    for (const std::string_view mode : {keeper::kModeSoftLock, keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Messenger();
        rig.Mode(mode);
        rig.outbox.haoma.clear();
        rig.Type(Alice(), QStringLiteral("a"));
        rig.Send(Alice(), QStringLiteral("b"));
        QVERIFY2(rig.store.drafts.messages.isEmpty(), mode.data());
        QVERIFY2(rig.Pending(Alice()).isEmpty(), mode.data());
        QVERIFY2(rig.Sends().isEmpty(), mode.data());
    }
}

void SendTest::ChatGoneDropsItsDraft() {
    Rig rig;
    rig.Messenger();
    rig.Type(Alice(), QStringLiteral("a"));
    rig.Send(Alice(), QStringLiteral("sent"));
    rig.Type(Alice(), QStringLiteral("a"));
    rig.Frame(wire::kChatCleared, {}, {{QStringLiteral("chat_id"), Alice()}});
    QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral("a"));
    QVERIFY(rig.Pending(Alice()).isEmpty());
    rig.Frame(wire::kChatDeleted, {}, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!rig.store.drafts.messages.contains(Alice()));

    rig.Type(Bob(), QStringLiteral("b"));
    rig.Frame(wire::kPeerDeleted, {}, {{QStringLiteral("peer_id"), QStringLiteral("p-bob")}});
    QVERIFY(!rig.store.drafts.messages.contains(Bob()));

    Rig listed;
    listed.Messenger();
    listed.Type(Bob(), QStringLiteral("b"));
    listed.dispatcher.Request(Source::Haoma, wire::kListChats);
    listed.Frame(wire::kChatsListed, listed.LastId(wire::kListChats),
                 {{QStringLiteral("chats"), QJsonArray{Chat(Alice(), QStringLiteral("p-alice"))}}});
    QVERIFY(!listed.store.drafts.messages.contains(Bob()));
}

void SendTest::NoTextInTheLog() {
    const QString typed = QStringLiteral("typed-5d1e");
    const QString sent = QStringLiteral("sent-8a2c");
    const QString message = QStringLiteral("message-onion-3f7b");
    {
        const LogCapture capture;
        Rig rig;
        rig.Messenger();
        rig.Type(Alice(), typed);
        rig.Send(Alice(), sent);
        rig.Frame(wire::kError, rig.LastId(wire::kSendText),
                  {{QStringLiteral("code"), QStringLiteral("backend_send")}, {QStringLiteral("message"), message}});
        rig.System(system_events::kHaomaConnectionLost);
        rig.Send(Bob(), sent);
    }
    const QString log = CapturedLog().join(QLatin1Char('\n'));
    QVERIFY(log.contains(QStringLiteral("send to chat")));
    QVERIFY(log.contains(QStringLiteral("refused, code \"backend_send\"")));
    QVERIFY(!log.contains(Word(person::kTypeMessage)));
    for (const QString& secret : {typed, sent, message}) {
        QVERIFY2(!log.contains(secret), qPrintable(secret));
    }
}

QTEST_GUILESS_MAIN(SendTest)
#include "send_test.moc"
