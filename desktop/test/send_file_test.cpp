
#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>
#include <QTemporaryDir>

#include <string_view>

#include "src/core/bubble_text.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/files.h"
#include "src/core/store.h"
#include "src/core/timeline.h"

namespace {

namespace em = haoma::desktop;
namespace files = haoma::desktop::files;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Alice() { return QStringLiteral("c-alice"); }
QString Bob() { return QStringLiteral("c-bob"); }
QString Group() { return QStringLiteral("c-group"); }
QString FileName() { return QStringLiteral("Zebra-Quartz-photo.pdf"); }
QString DirName() { return QStringLiteral("Yak-Folder"); }
QString Caption() { return QStringLiteral("Quokka-caption"); }

constexpr qint64 kFileSize = 1234;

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

struct SendArgs {
    QString chatId;
    QString path;
    QString caption;
    bool compressed = true;
};

struct Rig {
    Rig() {
        dir.setAutoRemove(true);
        QDir(dir.path()).mkdir(DirName());
        QFile file(Path());
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QByteArray(kFileSize, 'x'));
        }
    }
    [[nodiscard]] QString Folder() const { return dir.path() + QLatin1Char('/') + DirName(); }
    [[nodiscard]] QString Path() const { return Folder() + QLatin1Char('/') + FileName(); }

    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    [[nodiscard]] QList<QJsonObject> Out(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame);
            }
        }
        return found;
    }
    [[nodiscard]] QString LastId(std::string_view type) const {
        const QList<QJsonObject> found = Out(type);
        return found.isEmpty() ? QString() : found.last().value(QStringLiteral("id")).toString();
    }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Select(const QString& chatId) {
        dispatcher.OnAction(Source::Person, person::kSelectChat, {{QStringLiteral("chat_id"), chatId}});
    }
    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        dispatcher.OnAction(Source::System, system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice(), QStringLiteral("p-alice")),
                                                    Chat(Bob(), QStringLiteral("p-bob")), Chat(Group(), QString())}}});
        Select(Alice());
        store.timeline.chats[Alice()];
        store.timeline.chats[Bob()];
        Peer(QStringLiteral("p-alice"), false);
        outbox.haoma.clear();
    }
    void Peer(const QString& id, bool sibling) {
        em::PeerEntry peer;
        peer.id = id;
        peer.sibling = sibling;
        store.contacts.rows.removeIf([&](const em::PeerEntry& row) { return row.id == id; });
        store.contacts.rows.append(peer);
    }
    void Send(const SendArgs& args) {
        dispatcher.OnAction(Source::Person, person::kSendFile,
                            {{QStringLiteral("chat_id"), args.chatId},
                             {QStringLiteral("path"), args.path},
                             {QStringLiteral("compressed"), args.compressed},
                             {QStringLiteral("caption"), args.caption}});
    }
    void SendAlice() { Send({.chatId = Alice(), .path = Path(), .caption = Caption(), .compressed = true}); }
    void Sent(const QString& id) {
        Frame(wire::kFileSent, id,
              {{QStringLiteral("envelope_id"), QStringLiteral("e-1")},
               {QStringLiteral("msg_id"), QStringLiteral("m-sent")},
               {QStringLiteral("sender_seq"), 1},
               {QStringLiteral("name"), FileName()},
               {QStringLiteral("size"), kFileSize},
               {QStringLiteral("mime"), QStringLiteral("application/pdf")}});
    }
    void Refuse(const QString& id, const char* code) {
        Frame(wire::kError, id,
              {{QStringLiteral("code"), QString::fromLatin1(code)},
               {QStringLiteral("message"), QStringLiteral("stat ") + Path()}});
    }
    [[nodiscard]] QList<em::PendingFile> Strips(const QString& chatId) const {
        return store.timeline.chats.value(chatId).files;
    }

    QTemporaryDir dir;
    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

QString SentWords() { return QStringLiteral("Sent (%1).").arg(em::bubble::HumanBytes(kFileSize)); }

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
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

struct AskCase {
    const char* name = nullptr;
    QString chatId;
    QString path;
    bool connected = true;
    QString words;
};

}  

class SendFileTest : public QObject {
    Q_OBJECT

   private slots:
    void PickChecksRefuseWithNoRequest();
    void LockedSendsNothingAndSaysNothing();
    void WireShapes();
    void StripAtTheWriteThenSent();
    void RefusalWordsForEachCode();
    void SoftLockKeepsTheStripAndMatchesAfterUnlock();
    void SafeAndHardLockDropTheStrips();
    void LockDropsTheAsk();
    void LostConnectionFailsUnansweredSends();
    void LeavingTheChatDropsFailedSends();
    void SentWithNoStripSaysNothing();
    void NoNamePathOrCaptionInTheLog();
    void SendsOutFollowsTheWriteAndItsAnswer();
};

void SendFileTest::PickChecksRefuseWithNoRequest() {
    Rig probe;
    const QString big = probe.dir.path() + QStringLiteral("/big.bin");
    {
        QFile file(big);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(files::kMaxSendBytes + 1));
    }
    const QString exact = probe.dir.path() + QStringLiteral("/exact.bin");
    {
        QFile file(exact);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(files::kMaxSendBytes));
    }
    const QList<AskCase> cases{
        {.name = "chat gone", .chatId = QStringLiteral("c-none"), .path = probe.Path(), .connected = true,
         .words = QStringLiteral("The chat is gone.")},
        {.name = "no peer id", .chatId = Group(), .path = probe.Path(), .connected = true,
         .words = QStringLiteral("This chat has no peer to send to.")},
        {.name = "not connected", .chatId = Alice(), .path = probe.Path(), .connected = false,
         .words = QStringLiteral("Not connected to haoma.")},
        {.name = "a folder", .chatId = Alice(), .path = probe.Folder(), .connected = true,
         .words = QString(files::kNotReadable)},
        {.name = "missing", .chatId = Alice(), .path = probe.Folder() + QStringLiteral("/none"), .connected = true,
         .words = QString(files::kNotReadable)},
        {.name = "over 10 MiB", .chatId = Alice(), .path = big, .connected = true,
         .words = QString(files::kTooLarge)}};
    for (const AskCase& item : cases) {
        Rig r;
        r.Messenger();
        r.store.session.haomaConnected = item.connected;
        r.Send({.chatId = item.chatId, .path = item.path, .caption = {}, .compressed = true});
        QVERIFY2(r.Out(wire::kSendFile).isEmpty(), item.name);
        QCOMPARE(r.store.files.words, item.words);
        QVERIFY2(!r.store.timeline.fileAsk.has_value(), item.name);
        QVERIFY2(r.Strips(Alice()).isEmpty(), item.name);
    }
    Rig r;
    r.Messenger();
    r.Send({.chatId = Alice(), .path = exact, .caption = {}, .compressed = true});
    QCOMPARE(r.Out(wire::kSendFile).size(), 1);
}

void SendFileTest::LockedSendsNothingAndSaysNothing() {
    Rig r;
    r.Messenger();
    r.Mode(keeper::kModeSoftLock);
    r.SendAlice();
    QVERIFY(r.Out(wire::kSendFile).isEmpty());
    QVERIFY(r.store.files.words.isEmpty());
    QVERIFY(!r.store.timeline.fileAsk.has_value());
}

void SendFileTest::WireShapes() {
    Rig r;
    r.Messenger();
    r.Send({.chatId = Alice(), .path = r.Path(), .caption = QStringLiteral("  ") + Caption() + QStringLiteral(" \n"),
            .compressed = true});
    QCOMPARE(r.Out(wire::kSendFile).size(), 1);
    const QJsonObject first = r.Out(wire::kSendFile).last().value(QStringLiteral("payload")).toObject();
    QCOMPARE(first,
             (QJsonObject{{QStringLiteral("peer_id"), QStringLiteral("p-alice")},
                          {QStringLiteral("path"), r.Path()},
                          {QStringLiteral("image_mode"), QStringLiteral("compressed")},
                          {QStringLiteral("caption"), Caption()}}));
    QVERIFY(!r.store.timeline.fileAsk.has_value());
    r.Send({.chatId = Bob(), .path = r.Path(), .caption = QStringLiteral(" \t "), .compressed = false});
    QCOMPARE(r.Out(wire::kSendFile).size(), 2);
    const QJsonObject second = r.Out(wire::kSendFile).last().value(QStringLiteral("payload")).toObject();
    QCOMPARE(second,
             (QJsonObject{{QStringLiteral("peer_id"), QStringLiteral("p-bob")},
                          {QStringLiteral("path"), r.Path()},
                          {QStringLiteral("image_mode"), QStringLiteral("original")}}));
    QVERIFY(!r.store.timeline.fileAsk.has_value());
}

void SendFileTest::StripAtTheWriteThenSent() {
    Rig r;
    r.Messenger();
    r.SendAlice();
    const QString id = r.LastId(wire::kSendFile);
    QVERIFY(!id.isEmpty());
    QCOMPARE(r.Strips(Alice()).size(), 1);
    QCOMPARE(r.Strips(Alice()).first().requestId, id);
    QCOMPARE(r.Strips(Alice()).first().size, kFileSize);
    QVERIFY(r.Strips(Alice()).first().failReason.isEmpty());
    QCOMPARE(em::bubble::FileStripOf(em::bubble::RowOfPendingFile(r.Strips(Alice()).first())).name,
             em::bubble::HumanBytes(kFileSize) + QStringLiteral(" · sending"));
    r.Sent(id);
    QVERIFY(r.Strips(Alice()).isEmpty());
    QCOMPARE(r.store.files.words, SentWords());
}

void SendFileTest::RefusalWordsForEachCode() {
    struct RefusalCase {
        const char* code;
        bool sibling;
        QString words;
    };
    const QList<RefusalCase> cases{
        {.code = "too_large", .sibling = false, .words = QString(files::kTooLarge)},
        {.code = "file_open", .sibling = false, .words = QString(files::kNotReadable)},
        {.code = "bad_request", .sibling = true, .words = QString(files::kLinkedDeviceChat)},
        {.code = "bad_request", .sibling = false, .words = em::RefusalReason(QStringLiteral("bad_request"))},
        {.code = "backend_send", .sibling = false, .words = em::RefusalReason(QStringLiteral("backend_send"))}};
    for (const RefusalCase& item : cases) {
        Rig r;
        r.Messenger();
        r.Peer(QStringLiteral("p-alice"), item.sibling);
        r.SendAlice();
        r.Refuse(r.LastId(wire::kSendFile), item.code);
        QCOMPARE(r.store.files.words, item.words);
        QCOMPARE(r.Strips(Alice()).size(), 1);
        QCOMPARE(r.Strips(Alice()).first().failReason, item.words);
        QCOMPARE(em::bubble::FailedLine(r.Strips(Alice()).first()), QStringLiteral("Failed: ") + item.words);
    }
}

void SendFileTest::SoftLockKeepsTheStripAndMatchesAfterUnlock() {
    Rig r;
    r.Messenger();
    r.SendAlice();
    const QString first = r.LastId(wire::kSendFile);
    r.SendAlice();
    const QString second = r.LastId(wire::kSendFile);
    r.Mode(keeper::kModeSoftLock);
    QCOMPARE(r.Strips(Alice()).size(), 2);
    r.store.files.words.clear();
    r.Sent(first);
    QCOMPARE(r.Strips(Alice()).size(), 1);
    QVERIFY(r.store.files.words.isEmpty());
    r.Mode(keeper::kModeUnlocked);
    QCOMPARE(r.Strips(Alice()).size(), 1);
    r.Sent(second);
    QVERIFY(r.Strips(Alice()).isEmpty());
    QCOMPARE(r.store.files.words, SentWords());
}

void SendFileTest::SafeAndHardLockDropTheStrips() {
    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig r;
        r.Messenger();
        r.SendAlice();
        QCOMPARE(r.Strips(Alice()).size(), 1);
        r.Mode(mode);
        QVERIFY(r.Strips(Alice()).isEmpty());
    }
}

void SendFileTest::LockDropsTheAsk() {
    for (const std::string_view mode : {keeper::kModeSoftLock, keeper::kModeSafeLock}) {
        Rig r;
        r.Messenger();
        r.store.timeline.fileAsk = em::FileAsk{.chatId = Alice(), .path = r.Path(), .caption = {}, .size = 1,
                                               .compressed = true};
        r.Mode(mode);
        QVERIFY(!r.store.timeline.fileAsk.has_value());
    }
    Rig r;
    r.Messenger();
    r.store.timeline.fileAsk = em::FileAsk{.chatId = Alice(), .path = r.Path(), .caption = {}, .size = 1,
                                           .compressed = true};
    r.dispatcher.OnAction(Source::System, system_events::kKeeperGone);
    QVERIFY(!r.store.timeline.fileAsk.has_value());
}

void SendFileTest::LostConnectionFailsUnansweredSends() {
    Rig r;
    r.Messenger();
    r.SendAlice();
    r.dispatcher.OnAction(Source::System, system_events::kHaomaConnectionLost);
    QCOMPARE(r.Strips(Alice()).size(), 1);
    QCOMPARE(r.Strips(Alice()).first().failReason, QString(em::kNoAnswer));
}

void SendFileTest::LeavingTheChatDropsFailedSends() {
    Rig r;
    r.Messenger();
    r.SendAlice();
    r.Refuse(r.LastId(wire::kSendFile), "file_open");
    r.SendAlice();
    const QString waiting = r.LastId(wire::kSendFile);
    QCOMPARE(r.Strips(Alice()).size(), 2);
    r.Select(Bob());
    QCOMPARE(r.Strips(Alice()).size(), 1);
    QCOMPARE(r.Strips(Alice()).first().requestId, waiting);
    r.Refuse(waiting, "file_open");
    r.Select(Alice());
    QCOMPARE(r.Strips(Alice()).size(), 1);
    QVERIFY(!r.Strips(Alice()).first().failReason.isEmpty());
}

void SendFileTest::SentWithNoStripSaysNothing() {
    Rig r;
    r.Messenger();
    r.SendAlice();
    QVERIFY(!files::TakeFileSent(r.store, QStringLiteral("other"), {{QStringLiteral("size"), kFileSize}}));
    QCOMPARE(r.Strips(Alice()).size(), 1);
    QVERIFY(r.store.files.words.isEmpty());
}

void SendFileTest::NoNamePathOrCaptionInTheLog() {
    const LogCapture capture;
    Rig r;
    r.Messenger();
    r.SendAlice();
    r.Sent(r.LastId(wire::kSendFile));
    r.SendAlice();
    r.Refuse(r.LastId(wire::kSendFile), "file_open");
    r.Send({.chatId = Alice(), .path = r.Folder(), .caption = Caption(), .compressed = false});
    r.dispatcher.OnAction(Source::System, system_events::kHaomaConnectionLost);
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(FileName()) && !line.contains(DirName()) && !line.contains(Caption()),
                 qPrintable(line));
    }
}

void SendFileTest::SendsOutFollowsTheWriteAndItsAnswer() {
    {
        Rig r;
        r.Messenger();
        r.SendAlice();
        const QString id = r.LastId(wire::kSendFile);
        QCOMPARE(r.store.files.sendsOut, QSet<QString>{id});
        r.Frame(wire::kChatCleared, QString(), {{QStringLiteral("chat_id"), Alice()}});
        QCOMPARE(r.store.files.sendsOut, QSet<QString>{id});
        QVERIFY(files::TakeFileSent(r.store, id, QJsonObject{}));
        QVERIFY(r.store.files.sendsOut.isEmpty());
    }
    {
        Rig r;
        r.Messenger();
        r.SendAlice();
        QVERIFY(!r.store.files.sendsOut.isEmpty());
        r.Refuse(r.LastId(wire::kSendFile), "too_large");
        QVERIFY(r.store.files.sendsOut.isEmpty());
    }
    {
        Rig r;
        r.Messenger();
        r.SendAlice();
        QVERIFY(!r.store.files.sendsOut.isEmpty());
        r.dispatcher.OnAction(Source::System, system_events::kHaomaConnectionLost);
        QVERIFY(r.store.files.sendsOut.isEmpty());
    }
}

QTEST_GUILESS_MAIN(SendFileTest)
#include "send_file_test.moc"
