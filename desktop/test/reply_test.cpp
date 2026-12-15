
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

#include "src/core/chat_search.h"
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
QString PeerOf(const QString& chatId) { return QStringLiteral("p-") + chatId.mid(2); }
QString Msg(int n) { return QStringLiteral("m%1").arg(n); }
QString TextOf(int n) { return QStringLiteral("text %1").arg(n); }

constexpr int kOld = 10;
constexpr int kNew = 11;
constexpr int kTombstone = 12;
constexpr int kUnreadable = 13;
constexpr int kNotHeld = 3;
constexpr qint64 kTsBase = 1000;
constexpr qint64 kDeletedAt = 5;

QJsonObject Chat(const QString& chatId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("peer_id"), PeerOf(chatId)},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("retention_ttl"), 0},
            {QStringLiteral("created_at"), 1}};
}

QJsonObject Event(const QString& chatId, int n) {
    return {{QStringLiteral("recv_seq"), kTsBase + n},
            {QStringLiteral("chat_id"), chatId},
            {QStringLiteral("direction"), QStringLiteral("in")},
            {QStringLiteral("kind"), QStringLiteral("text")},
            {QStringLiteral("display_ts"), kTsBase + n},
            {QStringLiteral("msg_id"), Msg(n)},
            {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), TextOf(n)}}}};
}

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

struct Rig {
    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    void Push(std::string_view type, const QJsonObject& payload) { Frame(type, {}, payload); }
    [[nodiscard]] QString LastId(std::string_view request) const {
        const QList<QJsonObject> frames = outbox.Of(request);
        return frames.isEmpty() ? QString() : frames.last().value(QStringLiteral("id")).toString();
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
    void Page(const QJsonArray& events, bool hasMore) {
        Frame(wire::kTimelinePage, LastId(wire::kListTimeline),
              {{QStringLiteral("peer_id"), PeerOf(Alice())},
               {QStringLiteral("events"), events},
               {QStringLiteral("has_more"), hasMore}});
    }
    void Start(bool hasMore) {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice()), Chat(Bob())}}});
        Act(person::kSelectChat, {{QStringLiteral("chat_id"), Alice()}});
        QJsonObject tombstone = Event(Alice(), kTombstone);
        tombstone.insert(QStringLiteral("deleted_at"), kDeletedAt);
        QJsonObject unreadable = Event(Alice(), kUnreadable);
        unreadable.insert(QStringLiteral("decrypt_status"), QStringLiteral("failed"));
        Page({Event(Alice(), kOld), Event(Alice(), kNew), tombstone, unreadable}, hasMore);
        outbox.haoma.clear();
    }
    void Reply(const QString& chatId, int n) {
        Act(person::kStartReply, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), Msg(n)}});
    }
    void Send(const QString& chatId, const QString& text) {
        Act(person::kSend, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("text"), text}});
    }
    void Jump(int n) {
        Act(person::kOpenReply, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), Msg(n)}});
    }
    [[nodiscard]] QList<em::PendingText> Pending(const QString& chatId) const {
        return store.timeline.chats.value(chatId).pending;
    }
    [[nodiscard]] QJsonObject LastSend() const {
        const QList<QJsonObject> sends = outbox.Of(wire::kSendText);
        return sends.isEmpty() ? QJsonObject() : sends.last().value(QStringLiteral("payload")).toObject();
    }
    [[nodiscard]] em::ChatSearch Held() const { return store.timeline.search.value_or(em::ChatSearch{}); }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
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

bool Logged(const QString& part) {
    return std::ranges::any_of(CapturedLog(), [&part](const QString& line) { return line.contains(part); });
}

}  

class ReplyTest : public QObject {
    Q_OBJECT

   private slots:
    void StartReplyStagesTheRow();
    void StartReplyRefusedByTheGates();
    void SendCarriesTheReply();
    void SendWithoutReplyHasNoField();
    void CancelReplyDropsIt();
    void ClearAndForgetDropIt();
    void LockThatStopsHaomaDropsIt();
    void RefusedReplyFailsWithHaomaWords();
    void JumpMissRecordsReplyMiss();
    void QuerySearchMissLeavesReplyMiss();
    void JumpFoundLeavesReplyMiss();
    void OpenReplacesAJump();
    void ChipIntoAnEmptyBarKeepsTheBar();
    void ChipReplacesASearchStillOut();
    void DeletedTargetDropsTheStagedReply();
    void RemovedTargetDropsTheStagedReply();
};

void ReplyTest::StartReplyStagesTheRow() {
    Rig rig;
    rig.Start(false);
    rig.Reply(Alice(), kOld);
    QCOMPARE(rig.store.drafts.replies.value(Alice()), (em::StagedReply{.msgId = Msg(kOld), .text = TextOf(kOld)}));
    rig.Reply(Alice(), kNew);
    QCOMPARE(rig.store.drafts.replies.size(), 1);
    QCOMPARE(rig.store.drafts.replies.value(Alice()).msgId, Msg(kNew));
    QCOMPARE(rig.store.drafts.replies.value(Alice()).text, TextOf(kNew));
}

void ReplyTest::StartReplyRefusedByTheGates() {
    {
        const LogCapture capture;
        Rig rig;
        rig.Start(false);
        rig.Reply(Bob(), kOld);
        QVERIFY(rig.store.drafts.replies.isEmpty());
        QVERIFY(Logged(QStringLiteral("not unlocked or not open; dropped")));
        CapturedLog().clear();
        for (const int n : {kNotHeld, kTombstone, kUnreadable}) {
            rig.Reply(Alice(), n);
            QVERIFY2(rig.store.drafts.replies.isEmpty(), qPrintable(Msg(n)));
            QVERIFY2(Logged(QStringLiteral("row gone or refused; dropped")), qPrintable(Msg(n)));
            CapturedLog().clear();
        }
    }
    const LogCapture capture;
    Rig rig;
    rig.Start(false);
    rig.Mode(keeper::kModeSoftLock);
    rig.Reply(Alice(), kOld);
    QVERIFY(rig.store.drafts.replies.isEmpty());
    QVERIFY(Logged(QStringLiteral("not unlocked or not open; dropped")));
    Rig open;
    open.Start(false);
    open.store.lock.mode = Word(keeper::kModeSoftLock);
    open.Reply(Alice(), kOld);
    QVERIFY(open.store.drafts.replies.isEmpty());
}

void ReplyTest::SendCarriesTheReply() {
    Rig rig;
    rig.Start(false);
    rig.Reply(Alice(), kOld);
    rig.Send(Alice(), QStringLiteral("answer"));
    QCOMPARE(rig.LastSend(), (QJsonObject{{QStringLiteral("peer_id"), PeerOf(Alice())},
                                          {QStringLiteral("text"), QStringLiteral("answer")},
                                          {QStringLiteral("reply_to_msg_id"), Msg(kOld)}}));
    QCOMPARE(rig.Pending(Alice()).size(), 1);
    QCOMPARE(rig.Pending(Alice()).at(0).replyTo, Msg(kOld));
    QVERIFY(!rig.store.drafts.replies.contains(Alice()));
    rig.Send(Alice(), QStringLiteral("again"));
    QVERIFY(!rig.LastSend().contains(QStringLiteral("reply_to_msg_id")));
    QVERIFY(rig.Pending(Alice()).at(1).replyTo.isEmpty());
}

void ReplyTest::SendWithoutReplyHasNoField() {
    Rig rig;
    rig.Start(false);
    rig.Send(Alice(), QStringLiteral("plain"));
    QCOMPARE(rig.outbox.Of(wire::kSendText).size(), 1);
    QVERIFY(!rig.LastSend().contains(QStringLiteral("reply_to_msg_id")));
    QCOMPARE(rig.LastSend().value(QStringLiteral("text")).toString(), QStringLiteral("plain"));
}

void ReplyTest::CancelReplyDropsIt() {
    Rig rig;
    rig.Start(false);
    rig.Reply(Alice(), kOld);
    rig.Act(person::kCancelReply, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!rig.store.drafts.replies.contains(Alice()));
    rig.Send(Alice(), QStringLiteral("plain"));
    QVERIFY(!rig.LastSend().contains(QStringLiteral("reply_to_msg_id")));
}

void ReplyTest::ClearAndForgetDropIt() {
    Rig rig;
    rig.Start(false);
    rig.Reply(Alice(), kOld);
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Bob()}});
    QCOMPARE(rig.store.drafts.replies.value(Alice()).msgId, Msg(kOld));
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!rig.store.drafts.replies.contains(Alice()));

    Rig deleted;
    deleted.Start(false);
    deleted.Reply(Alice(), kOld);
    QVERIFY(deleted.store.drafts.replies.contains(Alice()));
    deleted.Push(wire::kChatDeleted, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!deleted.store.drafts.replies.contains(Alice()));
}

void ReplyTest::LockThatStopsHaomaDropsIt() {
    {
        Rig rig;
        rig.Start(false);
        rig.Reply(Alice(), kOld);
        rig.Mode(keeper::kModeSoftLock);
        QCOMPARE(rig.store.drafts.replies.value(Alice()).msgId, Msg(kOld));
    }
    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Start(false);
        rig.Reply(Alice(), kOld);
        rig.Mode(mode);
        QVERIFY2(rig.store.drafts.replies.isEmpty(), mode.data());
    }
}

void ReplyTest::RefusedReplyFailsWithHaomaWords() {
    const QList<std::pair<QString, QString>> words{
        {QStringLiteral("reply_target_deleted"), QStringLiteral("reply target has been deleted")},
        {QStringLiteral("unknown_target"), QStringLiteral("reply target message not found")},
        {QStringLiteral("wrong_chat"), QStringLiteral("reply target belongs to a different chat")},
        {QStringLiteral("unsupported_kind"), QStringLiteral("can only reply to text messages")}};
    Rig rig;
    rig.Start(false);
    for (qsizetype i = 0; i < words.size(); ++i) {
        rig.Reply(Alice(), kOld);
        rig.Send(Alice(), QStringLiteral("answer"));
        rig.Frame(wire::kError, rig.LastId(wire::kSendText), {{QStringLiteral("code"), words.at(i).first}});
        QCOMPARE(rig.Pending(Alice()).at(i).failReason, words.at(i).second);
        QCOMPARE(rig.Pending(Alice()).at(i).replyTo, Msg(kOld));
    }
}

void ReplyTest::JumpMissRecordsReplyMiss() {
    Rig rig;
    rig.Start(false);
    rig.Jump(kNotHeld);
    QVERIFY(!rig.store.timeline.search.has_value());
    QCOMPARE(rig.store.timeline.replyMiss.chatId, Alice());
    QCOMPARE(rig.store.timeline.replyMiss.msgId, Msg(kNotHeld));
    QCOMPARE(rig.store.timeline.replyMiss.count, std::uint64_t{1});
    QVERIFY(rig.outbox.Of(wire::kListTimeline).isEmpty());
    rig.Jump(kNotHeld);
    QCOMPARE(rig.store.timeline.replyMiss.count, std::uint64_t{2});

    Rig paging;
    paging.Start(true);
    paging.Jump(kNotHeld);
    QCOMPARE(paging.outbox.Of(wire::kListTimeline).size(), 1);
    QVERIFY(paging.store.timeline.search.has_value());
    QCOMPARE(paging.store.timeline.replyMiss.count, std::uint64_t{0});
    paging.Page({Event(Alice(), kNotHeld + 1)}, false);
    QVERIFY(!paging.store.timeline.search.has_value());
    QCOMPARE(paging.store.timeline.replyMiss.msgId, Msg(kNotHeld));
    QCOMPARE(paging.store.timeline.replyMiss.count, std::uint64_t{1});
}

void ReplyTest::QuerySearchMissLeavesReplyMiss() {
    Rig rig;
    rig.Start(false);
    rig.Act(person::kOpenChatSearch, {{QStringLiteral("chat_id"), Alice()}});
    rig.Act(person::kSearchChat, {{QStringLiteral("chat_id"), Alice()},
                                  {QStringLiteral("query"), QStringLiteral("words")},
                                  {QStringLiteral("delta"), 1}});
    rig.Frame(wire::kChatSearched, rig.LastId(wire::kChatSearch), {{QStringLiteral("matches"), QJsonArray{}}});
    rig.Jump(kNotHeld);
    QVERIFY(rig.store.timeline.search.has_value());
    QCOMPARE(rig.Held().query, QStringLiteral("words"));
    QVERIFY(rig.Held().target.isEmpty());
    QCOMPARE(rig.store.timeline.replyMiss, em::ReplyMiss{});
}

void ReplyTest::JumpFoundLeavesReplyMiss() {
    Rig rig;
    rig.Start(false);
    rig.Jump(kOld);
    QVERIFY(rig.store.timeline.search.has_value());
    QCOMPARE(rig.Held().target, Msg(kOld));
    QVERIFY(rig.Held().targetFound);
    QVERIFY(rig.Held().query.isEmpty());
    QCOMPARE(rig.store.timeline.replyMiss, em::ReplyMiss{});
    rig.Jump(kTombstone);
    QCOMPARE(rig.Held().target, Msg(kTombstone));
    QVERIFY(rig.Held().targetFound);
}

void ReplyTest::OpenReplacesAJump() {
    Rig rig;
    rig.Start(false);
    rig.Jump(kOld);
    QVERIFY(rig.store.timeline.search.has_value());
    rig.Act(person::kOpenChatSearch, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(rig.store.timeline.search.has_value());
    em::ChatSearch fresh;
    fresh.chatId = Alice();
    QCOMPARE(rig.Held(), fresh);
}

void ReplyTest::ChipIntoAnEmptyBarKeepsTheBar() {
    Rig rig;
    rig.Start(false);
    rig.Act(person::kOpenChatSearch, {{QStringLiteral("chat_id"), Alice()}});
    rig.Jump(kOld);
    QVERIFY(rig.store.timeline.search.has_value());
    QCOMPARE(rig.Held().target, Msg(kOld));
    QVERIFY(!rig.Held().jump);
    QVERIFY(!em::chat_search::Jump(rig.Held()));
}

void ReplyTest::ChipReplacesASearchStillOut() {
    Rig rig;
    rig.Start(false);
    rig.Act(person::kOpenChatSearch, {{QStringLiteral("chat_id"), Alice()}});
    rig.Act(person::kSearchChat, {{QStringLiteral("chat_id"), Alice()},
                                  {QStringLiteral("query"), QStringLiteral("words")},
                                  {QStringLiteral("delta"), 1}});
    const QString out = rig.LastId(wire::kChatSearch);
    QVERIFY(!out.isEmpty());
    rig.Jump(kOld);
    QVERIFY(rig.store.timeline.search.has_value());
    QVERIFY(em::chat_search::Jump(rig.Held()));
    QVERIFY(rig.Held().query.isEmpty());
    rig.Frame(wire::kChatSearched, out,
              {{QStringLiteral("matches"),
                QJsonArray{QJsonObject{{QStringLiteral("msg_id"), Msg(kNew)},
                                       {QStringLiteral("display_ts"), kTsBase + kNew}}}}});
    QCOMPARE(rig.Held().target, Msg(kOld));
}

void ReplyTest::DeletedTargetDropsTheStagedReply() {
    Rig rig;
    rig.Start(false);
    rig.Reply(Alice(), kOld);
    QJsonObject other = Event(Alice(), kNew);
    other.insert(QStringLiteral("deleted_at"), kDeletedAt);
    rig.Push(wire::kTimelineEvent, {{QStringLiteral("event"), other}});
    QCOMPARE(rig.store.drafts.replies.value(Alice()).msgId, Msg(kOld));
    QJsonObject deleted = Event(Alice(), kOld);
    deleted.insert(QStringLiteral("deleted_at"), kDeletedAt);
    rig.Push(wire::kTimelineEvent, {{QStringLiteral("event"), deleted}});
    QVERIFY(!rig.store.drafts.replies.contains(Alice()));
}

void ReplyTest::RemovedTargetDropsTheStagedReply() {
    Rig rig;
    rig.Start(false);
    rig.Reply(Alice(), kOld);
    rig.Push(wire::kTimelineEventDeleted,
             {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kTsBase + kNew}});
    QCOMPARE(rig.store.drafts.replies.value(Alice()).msgId, Msg(kOld));
    rig.Push(wire::kTimelineEventDeleted,
             {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kTsBase + kOld}});
    QVERIFY(!rig.store.drafts.replies.contains(Alice()));
}

QTEST_GUILESS_MAIN(ReplyTest)
#include "reply_test.moc"
