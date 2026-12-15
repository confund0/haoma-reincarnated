
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>

#include <string_view>

#include "src/core/chat_search.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Alice() { return QStringLiteral("c-alice"); }
QString Bob() { return QStringLiteral("c-bob"); }
QString PeerOf(const QString& chatId) { return QStringLiteral("p-") + chatId.mid(2); }
QString Msg(int n) { return QStringLiteral("m%1").arg(n); }

constexpr int kHeldOld = 10;
constexpr int kHeldNew = 11;
constexpr int kOlderFrom = 9;
constexpr qint64 kTsStep = 10;
constexpr qint64 kTsBase = 1000;
qint64 Ts(int n) { return (kTsBase + n) * kTsStep; }
QString Query() { return QStringLiteral("secret words"); }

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

QJsonObject Chat(const QString& chatId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("peer_id"), PeerOf(chatId)},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("created_at"), 1}};
}

QJsonObject Event(const QString& chatId, int n) {
    return {{QStringLiteral("recv_seq"), kTsBase + n},
            {QStringLiteral("chat_id"), chatId},
            {QStringLiteral("direction"), QStringLiteral("in")},
            {QStringLiteral("kind"), QStringLiteral("text")},
            {QStringLiteral("display_ts"), Ts(n)},
            {QStringLiteral("msg_id"), Msg(n)},
            {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")}}}};
}

QJsonObject Match(int n) {
    return {{QStringLiteral("msg_id"), Msg(n)}, {QStringLiteral("display_ts"), Ts(n)}, {QStringLiteral("body_offset"), 0}};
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
    [[nodiscard]] QString LastId(std::string_view request) const {
        return outbox.Of(request).last().value(QStringLiteral("id")).toString();
    }
    void Reply(std::string_view request, std::string_view type, const QJsonObject& payload) {
        Frame(type, LastId(request), payload);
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
    void Select(const QString& chatId) { Act(em::person_actions::kSelectChat, {{QStringLiteral("chat_id"), chatId}}); }
    void Page(const QJsonArray& events, bool hasMore) {
        Reply(wire::kListTimeline, wire::kTimelinePage,
              {{QStringLiteral("peer_id"), PeerOf(Alice())},
               {QStringLiteral("events"), events},
               {QStringLiteral("has_more"), hasMore}});
    }
    void Start() {
        System(em::system_events::kHaomaConnectionMade);
        Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Reply(wire::kListChats, wire::kChatsListed, {{QStringLiteral("chats"), QJsonArray{Chat(Alice()), Chat(Bob())}}});
        Select(Alice());
        Page({Event(Alice(), kHeldOld), Event(Alice(), kHeldNew)}, true);
        Act(em::person_actions::kOpenChatSearch, {{QStringLiteral("chat_id"), Alice()}});
    }
    void Search(const QString& query, int delta = 1) {
        Act(em::person_actions::kSearchChat,
            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("query"), query}, {QStringLiteral("delta"), delta}});
    }
    void Found(const QJsonArray& matches, bool truncated = false) {
        Reply(wire::kChatSearch, wire::kChatSearched,
              {{QStringLiteral("chat_id"), Alice()},
               {QStringLiteral("query"), Query()},
               {QStringLiteral("matches"), matches},
               {QStringLiteral("truncated"), truncated}});
    }
    [[nodiscard]] qsizetype Searches() const { return outbox.Of(wire::kChatSearch).size(); }
    [[nodiscard]] qsizetype Pages() const { return outbox.Of(wire::kListTimeline).size(); }
    [[nodiscard]] em::ChatSearch Held() const { return store.timeline.search.value_or(em::ChatSearch{}); }
    [[nodiscard]] QString Counter() const { return em::chat_search::Counter(Held()); }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

QStringList* gLines = nullptr;
void Keep(QtMsgType  , const QMessageLogContext&  , const QString& text) {
    if (gLines != nullptr) {
        gLines->append(text);
    }
}

QtMessageHandler KeepLines(QStringList* lines) {
    gLines = lines;
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    return qInstallMessageHandler(Keep);
}

struct LogLines {
    LogLines() : before(KeepLines(&lines)) {}
    ~LogLines() {
        qInstallMessageHandler(before);
        QLoggingCategory::setFilterRules(QString());
        gLines = nullptr;
    }
    LogLines(const LogLines&) = delete;
    LogLines& operator=(const LogLines&) = delete;
    LogLines(LogLines&&) = delete;
    LogLines& operator=(LogLines&&) = delete;

    QStringList lines;
    QtMessageHandler before;
};

}  

class ChatSearchTest : public QObject {
    Q_OBJECT

   private slots:
    void OpensOnlyForTheOpenChat();
    void NewQueryAsksChatSearch();
    void EmptyQueryClearsAndSendsNothing();
    void ReplyTargetsTheNewestMatch();
    void TruncatedCounterEndsInAPlus();
    void ReplyToAnOldQueryIsDropped();
    void ReplyAfterCloseIsDropped();
    void SameQueryStepsAndWraps();
    void SameQueryWithNoMatchesAsksAgain();
    void SameQueryWhileOutSendsNothing();
    void RefusedSearchStopsLoading();
    void ConnectionLostStopsLoading();
    void NotSentShowsNoResult();
    void FoundRowAsksNoPageAgain();
    void LostConnectionKeepsTheMatch();
    void RefusedPageChasesAgain();
    void ClosesWhenAnotherChatOpens();
    void StaysWhenTheSameChatIsSelected();
    void ClosesAtClearAndDelete();
    void ClosesAtEveryLock();
    void MatchNotHeldAsksOlderPages();
    void MatchMissedWhenNoOlderRowIsLeft();
    void ChaseStopsAtTheCap();
    void ChaseWaitsForAPageOut();
    void QueryIsNeverLogged();
};

void ChatSearchTest::OpensOnlyForTheOpenChat() {
    Rig rig;
    rig.Start();
    QVERIFY(rig.store.timeline.search.has_value());
    QCOMPARE(rig.Held().chatId, Alice());
    QCOMPARE(rig.Counter(), QStringLiteral("—/—"));
    rig.Act(em::person_actions::kCloseChatSearch);
    QVERIFY(!rig.store.timeline.search.has_value());
    rig.Act(em::person_actions::kOpenChatSearch, {{QStringLiteral("chat_id"), Bob()}});
    QVERIFY(!rig.store.timeline.search.has_value());
}

void ChatSearchTest::NewQueryAsksChatSearch() {
    Rig rig;
    rig.Start();
    rig.Search(QStringLiteral("  ") + Query() + QStringLiteral(" "));
    QCOMPARE(rig.Searches(), 1);
    const QJsonObject payload = rig.outbox.Of(wire::kChatSearch).last().value(QStringLiteral("payload")).toObject();
    QCOMPARE(payload.value(QStringLiteral("chat_id")).toString(), Alice());
    QCOMPARE(payload.value(QStringLiteral("query")).toString(), Query());
    QCOMPARE(rig.Held().requestId, rig.LastId(wire::kChatSearch));
    QCOMPARE(rig.Counter(), QStringLiteral("…"));
}

void ChatSearchTest::EmptyQueryClearsAndSendsNothing() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kHeldNew)});
    rig.Search(QStringLiteral("   "));
    QCOMPARE(rig.Searches(), 1);
    QVERIFY(rig.Held().matches.isEmpty());
    QVERIFY(rig.Held().target.isEmpty());
    QCOMPARE(rig.Counter(), QStringLiteral("—/—"));
}

void ChatSearchTest::ReplyTargetsTheNewestMatch() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    const qsizetype pages = rig.Pages();
    rig.Found({Match(kHeldNew), Match(kHeldOld)});
    QCOMPARE(rig.Held().matches.size(), 2);
    QCOMPARE(rig.Held().target, Msg(kHeldNew));
    QCOMPARE(rig.Counter(), QStringLiteral("1/2"));
    QVERIFY(rig.Held().requestId.isEmpty());
    QCOMPARE(rig.Pages(), pages);
}

void ChatSearchTest::TruncatedCounterEndsInAPlus() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kHeldNew), Match(kHeldOld)}, true);
    QCOMPARE(rig.Counter(), QStringLiteral("1/2+"));
}

void ChatSearchTest::ReplyToAnOldQueryIsDropped() {
    Rig rig;
    rig.Start();
    rig.Search(QStringLiteral("first"));
    const QString firstId = rig.LastId(wire::kChatSearch);
    rig.Search(Query());
    rig.Frame(wire::kChatSearched, firstId,
              {{QStringLiteral("chat_id"), Alice()},
               {QStringLiteral("query"), QStringLiteral("first")},
               {QStringLiteral("matches"), QJsonArray{Match(kHeldNew)}}});
    QVERIFY(rig.Held().matches.isEmpty());
    QCOMPARE(rig.Counter(), QStringLiteral("…"));
    rig.Found({Match(kHeldOld)});
    QCOMPARE(rig.Held().target, Msg(kHeldOld));
}

void ChatSearchTest::ReplyAfterCloseIsDropped() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Act(em::person_actions::kCloseChatSearch);
    rig.Act(em::person_actions::kOpenChatSearch, {{QStringLiteral("chat_id"), Alice()}});
    rig.Found({Match(kHeldNew)});
    QVERIFY(rig.Held().matches.isEmpty());
    QCOMPARE(rig.Counter(), QStringLiteral("—/—"));
}

void ChatSearchTest::SameQueryStepsAndWraps() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kHeldNew), Match(kHeldOld)});
    const auto count = rig.Held().targetCount;
    rig.Search(Query());  
    QCOMPARE(rig.Searches(), 1);
    QCOMPARE(rig.Held().cursor, 1);
    QCOMPARE(rig.Held().target, Msg(kHeldOld));
    QCOMPARE(rig.Counter(), QStringLiteral("2/2"));
    rig.Search(Query());  
    QCOMPARE(rig.Held().cursor, 0);
    rig.Search(Query(), -1);  
    QCOMPARE(rig.Held().cursor, 1);
    QCOMPARE(rig.Held().targetCount, count + 3);
}

void ChatSearchTest::SameQueryWithNoMatchesAsksAgain() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({});
    QCOMPARE(rig.Counter(), QStringLiteral("0/0"));
    rig.Search(Query());
    QCOMPARE(rig.Searches(), 2);
}

void ChatSearchTest::SameQueryWhileOutSendsNothing() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Search(Query());
    QCOMPARE(rig.Searches(), 1);
}

void ChatSearchTest::RefusedSearchStopsLoading() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Reply(wire::kChatSearch, wire::kError, {{QStringLiteral("code"), QStringLiteral("internal")}});
    QCOMPARE(rig.Counter(), QStringLiteral("—/—"));
    QVERIFY(!em::chat_search::Loading(rig.Held()));
    rig.Search(Query());
    QCOMPARE(rig.Searches(), 2);
    QCOMPARE(rig.Counter(), QStringLiteral("…"));
}

void ChatSearchTest::ConnectionLostStopsLoading() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.System(em::system_events::kHaomaConnectionLost);
    QVERIFY(!em::chat_search::Loading(rig.Held()));
    QCOMPARE(rig.Counter(), QStringLiteral("—/—"));
}

void ChatSearchTest::NotSentShowsNoResult() {
    Rig rig;
    rig.Start();
    rig.System(em::system_events::kHaomaConnectionLost);
    rig.Search(Query());
    QCOMPARE(rig.Searches(), 0);
    QVERIFY(!em::chat_search::Loading(rig.Held()));
    QCOMPARE(rig.Counter(), QStringLiteral("—/—"));
}

void ChatSearchTest::FoundRowAsksNoPageAgain() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kHeldNew)});
    QVERIFY(rig.Held().targetFound);
    rig.store.timeline.chats[Alice()].rows.removeIf(
        [](const em::TimelineRow& row) { return row.msgId == Msg(kHeldNew); });
    rig.Act(em::person_actions::kLoadOlder, {{QStringLiteral("chat_id"), Alice()}});
    const qsizetype pages = rig.Pages();
    rig.Page({Event(Alice(), kOlderFrom)}, true);
    QCOMPARE(rig.Pages(), pages);
    QCOMPARE(rig.Held().target, Msg(kHeldNew));
}

void ChatSearchTest::LostConnectionKeepsTheMatch() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kHeldNew), Match(kOlderFrom - 1)});
    rig.System(em::system_events::kHaomaConnectionLost);
    const qsizetype pages = rig.Pages();
    rig.Search(Query());  
    QCOMPARE(rig.Held().target, Msg(kOlderFrom - 1));
    QCOMPARE(rig.Pages(), pages);
    rig.System(em::system_events::kHaomaConnectionMade);
    rig.Reply(wire::kHello, wire::kWelcome, {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    QCOMPARE(rig.Pages(), pages + 1);  
    rig.Page({Event(Alice(), kHeldOld), Event(Alice(), kHeldNew)}, true);
    QCOMPARE(rig.Pages(), pages + 2);  
    QCOMPARE(rig.Held().pagesAsked, 1);
}

void ChatSearchTest::RefusedPageChasesAgain() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kOlderFrom - 1)});
    const qsizetype pages = rig.Pages();
    rig.Reply(wire::kListTimeline, wire::kError, {{QStringLiteral("code"), QStringLiteral("storage_error")}});
    QCOMPARE(rig.Pages(), pages + 1);
    QCOMPARE(rig.Held().pagesAsked, 2);
}

void ChatSearchTest::ClosesWhenAnotherChatOpens() {
    Rig rig;
    rig.Start();
    rig.Select(Bob());
    QVERIFY(!rig.store.timeline.search.has_value());
}

void ChatSearchTest::StaysWhenTheSameChatIsSelected() {
    Rig rig;
    rig.Start();
    rig.Select(Alice());
    QVERIFY(rig.store.timeline.search.has_value());
}

void ChatSearchTest::ClosesAtClearAndDelete() {
    Rig rig;
    rig.Start();
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Bob()}});
    QVERIFY(rig.store.timeline.search.has_value());
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!rig.store.timeline.search.has_value());

    Rig other;
    other.Start();
    other.Push(wire::kChatDeleted, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!other.store.timeline.search.has_value());
}

void ChatSearchTest::ClosesAtEveryLock() {
    Rig rig;
    rig.Start();
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(!rig.store.timeline.search.has_value());
}

void ChatSearchTest::MatchNotHeldAsksOlderPages() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    const qsizetype pages = rig.Pages();
    rig.Found({Match(kOlderFrom - 1)});
    QCOMPARE(rig.Pages(), pages + 1);
    QCOMPARE(rig.outbox.Of(wire::kListTimeline).last().value(QStringLiteral("payload")).toObject()
                 .value(QStringLiteral("before_display_ts")).toInteger(),
             Ts(kHeldOld) + 1);
    rig.Page({Event(Alice(), kOlderFrom)}, true);  
    QCOMPARE(rig.Pages(), pages + 2);
    rig.Page({Event(Alice(), kOlderFrom - 1)}, true);  
    QCOMPARE(rig.Pages(), pages + 2);
    QCOMPARE(rig.Held().target, Msg(kOlderFrom - 1));
    QCOMPARE(rig.Held().pagesAsked, 2);
}

void ChatSearchTest::MatchMissedWhenNoOlderRowIsLeft() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(1)});
    const qsizetype pages = rig.Pages();
    rig.Page({Event(Alice(), kOlderFrom)}, false);
    QCOMPARE(rig.Pages(), pages);
    QVERIFY(rig.Held().target.isEmpty());
    QCOMPARE(rig.Counter(), QStringLiteral("1/1"));
}

void ChatSearchTest::ChaseStopsAtTheCap() {
    Rig rig;
    rig.Start();
    rig.Search(Query());
    rig.Found({Match(kOlderFrom - 2 * em::chat_search::kChasePages)});
    const qsizetype pages = rig.Pages();
    for (int n = kOlderFrom; n > kOlderFrom - em::chat_search::kChasePages; --n) {
        rig.Page({Event(Alice(), n)}, true);
    }
    QCOMPARE(rig.Pages(), pages + em::chat_search::kChasePages - 1);
    QCOMPARE(rig.Held().pagesAsked, em::chat_search::kChasePages);
    QVERIFY(rig.Held().target.isEmpty());
}

void ChatSearchTest::ChaseWaitsForAPageOut() {
    Rig rig;
    rig.Start();
    rig.Act(em::person_actions::kLoadOlder, {{QStringLiteral("chat_id"), Alice()}});
    const qsizetype pages = rig.Pages();
    rig.Search(Query());
    rig.Found({Match(kOlderFrom - 1)});
    QCOMPARE(rig.Pages(), pages);
    QCOMPARE(rig.Held().pagesAsked, 0);
    rig.Page({Event(Alice(), kOlderFrom)}, true);
    QCOMPARE(rig.Pages(), pages + 1);
    QCOMPARE(rig.Held().pagesAsked, 1);
}

void ChatSearchTest::QueryIsNeverLogged() {
    LogLines log;
    {
        Rig rig;
        rig.Start();
        rig.Search(Query());
        rig.Found({Match(kHeldNew), Match(kOlderFrom)});
        rig.Search(Query());
        rig.Page({Event(Alice(), kOlderFrom)}, true);
        rig.Reply(wire::kChatSearch, wire::kError, {{QStringLiteral("code"), QStringLiteral("internal")}});
    }
    QVERIFY(!log.lines.isEmpty());
    for (const QString& line : std::as_const(log.lines)) {
        QVERIFY2(!line.contains(QStringLiteral("secret")), qPrintable(line));
    }
}

QTEST_GUILESS_MAIN(ChatSearchTest)
#include "chat_search_test.moc"
