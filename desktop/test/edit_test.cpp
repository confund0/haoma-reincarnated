
#include <QtTest/QtTest>

#include <QDateTime>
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

constexpr int kOwn = 20;
constexpr int kOwnToo = 21;
constexpr int kTheirs = 22;
constexpr int kOwnOld = 23;
constexpr int kOwnTombstone = 24;
constexpr int kOwnUnreadable = 25;
constexpr int kNotHeld = 3;
constexpr qint64 kRecvBase = 1000;
constexpr qint64 kDeletedAt = 5;
constexpr qint64 kFreshAge = 60;
constexpr qint64 kOldAge = em::kMutationWindowSec + 3600;

QString NotConnected() { return QStringLiteral("not connected to haoma"); }

QJsonObject Chat(const QString& chatId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("peer_id"), PeerOf(chatId)},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("retention_ttl"), 0},
            {QStringLiteral("created_at"), 1}};
}

struct RowShape {
    int n = 0;
    bool own = true;
    qint64 age = kFreshAge;
};

QJsonObject Event(const QString& chatId, const RowShape& shape) {
    return {{QStringLiteral("recv_seq"), kRecvBase + shape.n},
            {QStringLiteral("chat_id"), chatId},
            {QStringLiteral("direction"), shape.own ? QStringLiteral("out") : QStringLiteral("in")},
            {QStringLiteral("kind"), QStringLiteral("text")},
            {QStringLiteral("display_ts"), QDateTime::currentSecsSinceEpoch() - shape.age},
            {QStringLiteral("msg_id"), Msg(shape.n)},
            {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), TextOf(shape.n)}}}};
}

QJsonObject Tombstone(int n) {
    QJsonObject row = Event(Alice(), {.n = n});
    row.insert(QStringLiteral("deleted_at"), kDeletedAt);
    return row;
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
    void Select(const QString& chatId) { Act(person::kSelectChat, {{QStringLiteral("chat_id"), chatId}}); }
    void Start() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice()), Chat(Bob())}}});
        Select(Alice());
        QJsonObject unreadable = Event(Alice(), {.n = kOwnUnreadable});
        unreadable.insert(QStringLiteral("decrypt_status"), QStringLiteral("failed"));
        Frame(wire::kTimelinePage, LastId(wire::kListTimeline),
              {{QStringLiteral("peer_id"), PeerOf(Alice())},
               {QStringLiteral("events"),
                QJsonArray{Event(Alice(), {.n = kOwn}), Event(Alice(), {.n = kOwnToo}),
                           Event(Alice(), {.n = kTheirs, .own = false}), Event(Alice(), {.n = kOwnOld, .age = kOldAge}),
                           Tombstone(kOwnTombstone), unreadable}},
               {QStringLiteral("has_more"), false}});
        outbox.haoma.clear();
    }
    void Edit(const QString& chatId, int n) {
        Act(person::kStartEdit, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), Msg(n)}});
    }
    void Save(int n, const QString& text) {
        Act(person::kEditMessage, {{QStringLiteral("chat_id"), Alice()},
                                   {QStringLiteral("msg_id"), Msg(n)},
                                   {QStringLiteral("text"), text}});
    }
    void Type(const QString& text) {
        Act(person::kTypeMessage, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("text"), text}});
    }
    void Cancel() { Act(person::kCancelEdit, {{QStringLiteral("chat_id"), Alice()}}); }
    void Refuse(const QString& id, const QString& code) { Frame(wire::kError, id, {{QStringLiteral("code"), code}}); }
    [[nodiscard]] qsizetype Sent() const { return outbox.Of(wire::kSendEdit).size(); }
    [[nodiscard]] em::OpenEdit Open() const { return store.drafts.edit.value_or(em::OpenEdit{}); }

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

class EditTest : public QObject {
    Q_OBJECT

   private slots:
    void StartEditOpensOnAnOwnRow();
    void StartEditRefusedByTheGates();
    void EditAndReplyDropEachOther();
    void DraftStaysThroughTheEdit();
    void SaveSendsTheEdit();
    void SaveRefusedAfterTheRowWent();
    void EditSentEndsOnlyItsEdit();
    void RefusalKeepsTheEditOpen();
    void LateAnswerChangesNothing();
    void ClearForgetAndSelectDropIt();
    void SoftLockKeepsItOtherLocksDropIt();
    void SavingAcrossASoftLockEndsAtEditSent();
    void ConnectionLostEndsTheSaving();
    void RetentionBlanksTheOldText();
    void UntouchedEditEndsWithItsRow();
    void SelectAfterASoftLockDropsTheEdit();
};

void EditTest::StartEditOpensOnAnOwnRow() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    QVERIFY(rig.store.drafts.edit.has_value());
    QCOMPARE(rig.Open(), (em::OpenEdit{.chatId = Alice(),
                                       .msgId = Msg(kOwn),
                                       .before = TextOf(kOwn),
                                       .text = TextOf(kOwn),
                                       .requestId = {},
                                       .saving = false,
                                       .refused = {}}));
    rig.Type(QStringLiteral("new words"));
    rig.Edit(Alice(), kOwn);
    QCOMPARE(rig.Open().text, QStringLiteral("new words"));
    rig.Edit(Alice(), kOwnToo);
    QVERIFY(rig.store.drafts.edit.has_value());
    QCOMPARE(rig.Open().msgId, Msg(kOwnToo));
    QCOMPARE(rig.Open().before, TextOf(kOwnToo));
}

void EditTest::StartEditRefusedByTheGates() {
    {
        const LogCapture capture;
        Rig rig;
        rig.Start();
        rig.Edit(Bob(), kOwn);
        QVERIFY(!rig.store.drafts.edit.has_value());
        QVERIFY(Logged(QStringLiteral("not unlocked or not open; dropped")));
        CapturedLog().clear();
        for (const int n : {kNotHeld, kTheirs, kOwnOld, kOwnTombstone, kOwnUnreadable}) {
            rig.Edit(Alice(), n);
            QVERIFY2(!rig.store.drafts.edit.has_value(), qPrintable(Msg(n)));
            QVERIFY2(Logged(QStringLiteral("row gone or refused; dropped")), qPrintable(Msg(n)));
            CapturedLog().clear();
        }
    }
    const LogCapture capture;
    Rig rig;
    rig.Start();
    rig.store.lock.mode = Word(keeper::kModeSoftLock);
    rig.Edit(Alice(), kOwn);
    QVERIFY(!rig.store.drafts.edit.has_value());
    QVERIFY(Logged(QStringLiteral("not unlocked or not open; dropped")));
}

void EditTest::EditAndReplyDropEachOther() {
    Rig rig;
    rig.Start();
    rig.Act(person::kStartReply, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), Msg(kTheirs)}});
    QVERIFY(rig.store.drafts.replies.contains(Alice()));
    rig.Edit(Alice(), kOwn);
    QVERIFY(rig.store.drafts.edit.has_value());
    QVERIFY(!rig.store.drafts.replies.contains(Alice()));
    rig.Act(person::kStartReply, {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), Msg(kTheirs)}});
    QVERIFY(rig.store.drafts.replies.contains(Alice()));
    QVERIFY(!rig.store.drafts.edit.has_value());
}

void EditTest::DraftStaysThroughTheEdit() {
    Rig rig;
    rig.Start();
    rig.Type(QStringLiteral("draft"));
    rig.Edit(Alice(), kOwn);
    rig.Type(QStringLiteral("new words"));
    QCOMPARE(rig.Open().text, QStringLiteral("new words"));
    QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral("draft"));
    rig.Cancel();
    QVERIFY(!rig.store.drafts.edit.has_value());
    QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral("draft"));

    rig.Edit(Alice(), kOwn);
    rig.Save(kOwn, QStringLiteral("new words"));
    rig.Frame(wire::kEditSent, rig.LastId(wire::kSendEdit), {});
    QVERIFY(!rig.store.drafts.edit.has_value());
    QCOMPARE(rig.store.drafts.messages.value(Alice()), QStringLiteral("draft"));
}

void EditTest::SaveSendsTheEdit() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Save(kOwn, QStringLiteral("  new words "));
    QCOMPARE(rig.Sent(), 1);
    QCOMPARE(rig.outbox.Of(wire::kSendEdit).last().value(QStringLiteral("payload")).toObject(),
             (QJsonObject{{QStringLiteral("peer_id"), PeerOf(Alice())},
                          {QStringLiteral("target_msg_id"), Msg(kOwn)},
                          {QStringLiteral("text"), QStringLiteral("new words")}}));
    QVERIFY(rig.Open().saving);
    QCOMPARE(rig.Open().requestId, rig.LastId(wire::kSendEdit));
    const em::OpenEdit saving = rig.Open();
    rig.Save(kOwn, QStringLiteral("again"));
    QCOMPARE(rig.Sent(), 1);
    QCOMPARE(rig.Open(), saving);

    Rig blank;
    blank.Start();
    blank.Edit(Alice(), kOwn);
    blank.Save(kOwn, QStringLiteral("   "));
    QCOMPARE(blank.Sent(), 0);
    QVERIFY(blank.store.drafts.edit.has_value());
    QVERIFY(!blank.Open().saving);
    QCOMPARE(blank.Open().refused, QStringLiteral("edit text is empty"));
}

void EditTest::SaveRefusedAfterTheRowWent() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Type(QStringLiteral("new words"));
    rig.Push(wire::kTimelineEvent, {{QStringLiteral("event"), Tombstone(kOwn)}});
    QVERIFY(rig.store.drafts.edit.has_value());
    QCOMPARE(rig.Open().text, QStringLiteral("new words"));
    rig.Save(kOwn, QStringLiteral("new words"));
    QCOMPARE(rig.Sent(), 0);
    QVERIFY(!rig.Open().saving);
    QCOMPARE(rig.Open().refused, QStringLiteral("message to edit not found"));
    QCOMPARE(rig.Open().text, QStringLiteral("new words"));

    Rig swept;
    swept.Start();
    swept.Edit(Alice(), kOwn);
    swept.Type(QStringLiteral("new words"));
    swept.Push(wire::kTimelineEventDeleted,
               {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvBase + kOwn}});
    QVERIFY(swept.store.drafts.edit.has_value());
    swept.Save(kOwn, QStringLiteral("new words"));
    QCOMPARE(swept.Sent(), 0);
    QCOMPARE(swept.Open().refused, QStringLiteral("message to edit not found"));
}

void EditTest::EditSentEndsOnlyItsEdit() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Save(kOwn, QStringLiteral("new words"));
    const QString id = rig.LastId(wire::kSendEdit);
    QVERIFY(!id.isEmpty());
    rig.Frame(wire::kEditSent, id + QStringLiteral("-other"), {});
    QVERIFY(rig.store.drafts.edit.has_value());
    QVERIFY(rig.Open().saving);
    rig.Frame(wire::kEditSent, id, {});
    QVERIFY(!rig.store.drafts.edit.has_value());
}

void EditTest::RefusalKeepsTheEditOpen() {
    const QList<std::pair<QString, QString>> words{
        {QStringLiteral("not_author"), QStringLiteral("can only edit your own messages")},
        {QStringLiteral("bad_request"), QStringLiteral("bad_request")},
        {QStringLiteral("edit_window_expired"), QStringLiteral("edit window (24h) has passed")},
        {QStringLiteral("unknown_target"), QStringLiteral("message to edit not found")},
        {QStringLiteral("wrong_chat"), QStringLiteral("message to edit belongs to a different chat")},
        {QStringLiteral("unsupported_kind"), QStringLiteral("only text messages can be edited")},
        {QStringLiteral("encrypt_failed"), QStringLiteral("no session with the contact yet")},
        {QStringLiteral("odd_code"), QStringLiteral("odd_code")}};
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    for (const auto& [code, said] : words) {
        rig.Save(kOwn, QStringLiteral("new words"));
        QVERIFY2(rig.Open().saving, qPrintable(code));
        rig.Refuse(rig.LastId(wire::kSendEdit), code);
        QVERIFY2(rig.store.drafts.edit.has_value(), qPrintable(code));
        QCOMPARE(rig.Open().refused, said);
        QVERIFY(!rig.Open().saving);
        QVERIFY(rig.Open().requestId.isEmpty());
        QCOMPARE(rig.Open().text, QStringLiteral("new words"));
    }
    QCOMPARE(rig.Sent(), words.size());
}

void EditTest::LateAnswerChangesNothing() {
    const em::OpenEdit fresh{.chatId = Alice(),
                             .msgId = Msg(kOwn),
                             .before = TextOf(kOwn),
                             .text = TextOf(kOwn),
                             .requestId = {},
                             .saving = false,
                             .refused = {}};
    for (const bool refused : {false, true}) {
        for (const bool cancel : {true, false}) {
            const QString what = QStringLiteral("cancel %1 refused %2").arg(cancel).arg(refused);
            Rig rig;
            rig.Start();
            rig.Edit(Alice(), kOwn);
            rig.Save(kOwn, QStringLiteral("new words"));
            const QString id = rig.LastId(wire::kSendEdit);
            if (cancel) {
                rig.Cancel();
            } else {
                rig.Select(Bob());
                rig.Select(Alice());
            }
            QVERIFY2(!rig.store.drafts.edit.has_value(), qPrintable(what));
            rig.Edit(Alice(), kOwn);
            if (refused) {
                rig.Refuse(id, QStringLiteral("not_author"));
            } else {
                rig.Frame(wire::kEditSent, id, {});
            }
            QVERIFY2(rig.store.drafts.edit.has_value(), qPrintable(what));
            QVERIFY2(rig.Open() == fresh, qPrintable(what));
        }
    }
}

void EditTest::ClearForgetAndSelectDropIt() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Bob()}});
    QVERIFY(rig.store.drafts.edit.has_value());
    rig.Push(wire::kChatCleared, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!rig.store.drafts.edit.has_value());

    Rig deleted;
    deleted.Start();
    deleted.Edit(Alice(), kOwn);
    deleted.Push(wire::kChatDeleted, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(!deleted.store.drafts.edit.has_value());

    Rig other;
    other.Start();
    other.Edit(Alice(), kOwn);
    other.Select(Alice());
    QVERIFY(other.store.drafts.edit.has_value());
    other.Select(Bob());
    QVERIFY(!other.store.drafts.edit.has_value());
}

void EditTest::SoftLockKeepsItOtherLocksDropIt() {
    Rig soft;
    soft.Start();
    soft.Edit(Alice(), kOwn);
    soft.Type(QStringLiteral("new words"));
    QVERIFY(soft.store.drafts.edit.has_value());
    const em::OpenEdit open = soft.Open();
    soft.Mode(keeper::kModeSoftLock);
    QVERIFY(soft.store.drafts.edit.has_value());
    QCOMPARE(soft.Open(), open);
    soft.Mode(keeper::kModeUnlocked);
    QVERIFY(soft.store.drafts.edit.has_value());
    QCOMPARE(soft.Open().text, QStringLiteral("new words"));

    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Start();
        rig.Edit(Alice(), kOwn);
        QVERIFY(rig.store.drafts.edit.has_value());
        rig.Mode(mode);
        QVERIFY2(!rig.store.drafts.edit.has_value(), mode.data());
    }
}

void EditTest::SavingAcrossASoftLockEndsAtEditSent() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Save(kOwn, QStringLiteral("new words"));
    const QString id = rig.LastId(wire::kSendEdit);
    QVERIFY(!id.isEmpty());
    rig.Mode(keeper::kModeSoftLock);
    rig.Mode(keeper::kModeUnlocked);
    QVERIFY(rig.store.drafts.edit.has_value());
    QVERIFY(rig.Open().saving);
    QCOMPARE(rig.Open().requestId, id);
    rig.Frame(wire::kEditSent, id, {});
    QVERIFY(!rig.store.drafts.edit.has_value());
}

void EditTest::ConnectionLostEndsTheSaving() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Save(kOwn, QStringLiteral("new words"));
    QVERIFY(rig.Open().saving);
    rig.System(system_events::kHaomaConnectionLost);
    QVERIFY(rig.store.drafts.edit.has_value());
    QVERIFY(!rig.Open().saving);
    QVERIFY(rig.Open().requestId.isEmpty());
    QCOMPARE(rig.Open().refused, NotConnected());
    QCOMPARE(rig.Open().text, QStringLiteral("new words"));
    {
        const LogCapture capture;
        rig.Save(kOwn, QStringLiteral("new words"));
        QVERIFY(Logged(QStringLiteral(": not written; the edit stays open")));
    }
    QCOMPARE(rig.Sent(), 1);
    QVERIFY(!rig.Open().saving);
    QCOMPARE(rig.Open().refused, NotConnected());

    Rig idle;
    idle.Start();
    idle.Edit(Alice(), kOwn);
    idle.System(system_events::kHaomaConnectionLost);
    QVERIFY(idle.store.drafts.edit.has_value());
    QVERIFY(idle.Open().refused.isEmpty());
}

void EditTest::RetentionBlanksTheOldText() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Type(QStringLiteral("new words"));
    rig.Push(wire::kTimelineEventDeleted,
             {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvBase + kOwnToo}});
    QCOMPARE(rig.Open().before, TextOf(kOwn));
    rig.Push(wire::kTimelineEventDeleted,
             {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvBase + kOwn}});
    QVERIFY(rig.store.drafts.edit.has_value());
    QVERIFY(rig.Open().before.isEmpty());
    QCOMPARE(rig.Open().text, QStringLiteral("new words"));
}

void EditTest::UntouchedEditEndsWithItsRow() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Push(wire::kTimelineEvent, {{QStringLiteral("event"), Tombstone(kOwnToo)}});
    QVERIFY(rig.store.drafts.edit.has_value());
    rig.Push(wire::kTimelineEvent, {{QStringLiteral("event"), Tombstone(kOwn)}});
    QVERIFY(!rig.store.drafts.edit.has_value());

    Rig swept;
    swept.Start();
    swept.Edit(Alice(), kOwn);
    swept.Push(wire::kTimelineEventDeleted,
               {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvBase + kOwn}});
    QVERIFY(!swept.store.drafts.edit.has_value());
}

void EditTest::SelectAfterASoftLockDropsTheEdit() {
    Rig rig;
    rig.Start();
    rig.Edit(Alice(), kOwn);
    rig.Mode(keeper::kModeSoftLock);
    rig.Mode(keeper::kModeUnlocked);
    QVERIFY(rig.store.drafts.edit.has_value());
    rig.Select(Bob());
    QVERIFY(!rig.store.drafts.edit.has_value());
}

QTEST_GUILESS_MAIN(EditTest)
#include "edit_test.moc"
