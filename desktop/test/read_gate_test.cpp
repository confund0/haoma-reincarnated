
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QStringList>

#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/read_gate.h"
#include "src/core/secret_text.h"
#include "src/core/store.h"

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

QJsonObject Chat(const QString& chatId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("peer_id"), QStringLiteral("p-") + chatId.mid(2)},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("retention_ttl"), 0},
            {QStringLiteral("created_at"), 1}};
}

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override {
        const QJsonObject object = QJsonDocument::fromJson(frame).object();
        haoma.append(object);
        order.append(QStringLiteral("haoma ") + object.value(QStringLiteral("type")).toString());
    }
    void ToKeeper(const QByteArray& line) override {
        const QJsonObject object = QJsonDocument::fromJson(line).object();
        order.append(QStringLiteral("keeper ") + object.value(QStringLiteral("verb")).toString());
        keeperIds.append(object.value(QStringLiteral("id")).toString());
    }
    void ToDisk(const QJsonObject&  ) override {}

    [[nodiscard]] QList<QJsonObject> Of(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame.value(QStringLiteral("payload")).toObject());
            }
        }
        return found;
    }

    QList<QJsonObject> haoma;
    QStringList order;
    QStringList keeperIds;
};

QJsonObject Focus(const QString& chatId, int scrollPosition) {
    return {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("scroll_position"), scrollPosition}};
}

QJsonObject Mark(const QString& chatId) { return {{QStringLiteral("chat_id"), chatId}}; }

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
    void Welcome() {
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    }
    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        Welcome();
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice()), Chat(Bob())}}});
        System(system_events::kWindowActive);
        Clear();
    }
    void Select(const QString& chatId) { Act(person::kSelectChat, {{QStringLiteral("chat_id"), chatId}}); }
    void Bottom(const QString& chatId) { Act(person::kScrollToBottom, {{QStringLiteral("chat_id"), chatId}}); }
    void Up(const QString& chatId) { Act(person::kScrollUp, {{QStringLiteral("chat_id"), chatId}}); }
    void Tab(std::string_view section) { Act(person::kSwitchTab, {{QStringLiteral("section"), Word(section)}}); }
    void Holding() {
        Messenger();
        Select(Alice());
        Bottom(Alice());
        Clear();
    }
    void PinBack() {
        System(system_events::kArmKeys);
        Act(person::kSubmitUnlockPin);
        em::SecretText pin(em::SecretText::kPinBytes);
        QVERIFY(pin.Append(QStringLiteral("0000")));
        dispatcher.RequestSecret(keeper::kCheckPin, pin);
        const QJsonObject match{{QStringLiteral("id"), outbox.keeperIds.last()},
                                {QStringLiteral("ok"), true},
                                {QStringLiteral("match"), true}};
        dispatcher.OnKeeperLine(QJsonDocument(match).toJson(QJsonDocument::Compact));
    }
    void Clear() {
        outbox.haoma.clear();
        outbox.order.clear();
    }
    [[nodiscard]] QList<QJsonObject> Marks() const { return outbox.Of(wire::kMarkRead); }
    [[nodiscard]] QList<QJsonObject> Focuses() const { return outbox.Of(wire::kClientFocus); }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

}  

class ReadGateTest : public QObject {
    Q_OBJECT

   private slots:
    void OpensWithAllFour();
    void StaysClosedWithoutOne_data();
    void StaysClosedWithoutOne();
    void SelectAloneSendsNoMark();
    void NothingAgainWhileItHolds();
    void OpensAgainAfterTheWindowWasInactive();
    void AnotherChatWhileItHolds();
    void ScrollOfAnotherChatIsDropped();
    void UpTellsHaomaNotAtTheBottom();
    void LockSendsNoFocusBeforeTheVerb_data();
    void LockSendsNoFocusBeforeTheVerb();
    void KeeperLockClosesTheGate();
    void SecondLaunchClosesTheGate();
    void PinBackOpensOnlyAtTheBottom();
    void DroppedPageReportsAreDropped();
    void HeldBackMarkKeepsTheFocusUp();
    void OpenChatDeletedTellsHaoma();
    void EveryActionLeavesHaomaTold();
    void SafeLockKeepsWhatHaomaWasTold();
    void WelcomeSendsTheGateAgain();
    void NothingWhileNotConnected();
};

void ReadGateTest::OpensWithAllFour() {
    Rig rig;
    rig.Messenger();
    rig.Select(Alice());
    rig.Bottom(Alice());
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
    QCOMPARE(rig.Focuses().last(), Focus(Alice(), 0));
}

void ReadGateTest::StaysClosedWithoutOne_data() {
    QTest::addColumn<QString>("missing");
    QTest::newRow("window") << QStringLiteral("window");
    QTest::newRow("unlocked") << QStringLiteral("unlocked");
    QTest::newRow("chat tab") << QStringLiteral("tab");
    QTest::newRow("bottom") << QStringLiteral("bottom");
    QTest::newRow("chat") << QStringLiteral("chat");
}

void ReadGateTest::StaysClosedWithoutOne() {
    QFETCH(QString, missing);
    Rig rig;
    rig.Messenger();
    if (missing == QLatin1StringView("window")) {
        rig.System(system_events::kWindowInactive);
    } else if (missing == QLatin1StringView("unlocked")) {
        rig.store.lock.screen = em::screens::Screen::Cover;
    } else if (missing == QLatin1StringView("tab")) {
        rig.Tab("contacts");
    }
    if (missing != QLatin1StringView("chat")) {
        rig.Select(Alice());
    }
    if (missing != QLatin1StringView("bottom")) {
        rig.Bottom(Alice());
    }
    QVERIFY(rig.Marks().isEmpty());
    const QJsonObject expected = missing == QLatin1StringView("bottom") ? Focus(Alice(), 1) : Focus({}, 0);
    for (const QJsonObject& focus : rig.Focuses()) {
        QCOMPARE(focus, expected);
    }
}

void ReadGateTest::SelectAloneSendsNoMark() {
    Rig rig;
    rig.Messenger();
    rig.Select(Alice());
    QVERIFY(rig.Marks().isEmpty());
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus(Alice(), 1)});
    QVERIFY(!rig.store.timeline.gate.atBottom);
}

void ReadGateTest::NothingAgainWhileItHolds() {
    Rig rig;
    rig.Holding();
    rig.Bottom(Alice());
    rig.Tab(person::kChatSection);
    rig.System(system_events::kWindowActive);
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void ReadGateTest::OpensAgainAfterTheWindowWasInactive() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kWindowInactive);
    QVERIFY(rig.Marks().isEmpty());
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus({}, 0)});
    rig.Clear();
    rig.System(system_events::kWindowActive);
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus(Alice(), 0)});
}

void ReadGateTest::AnotherChatWhileItHolds() {
    Rig rig;
    rig.Holding();
    rig.Select(Bob());
    QVERIFY(rig.Marks().isEmpty());
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus(Bob(), 1)});
    rig.Bottom(Bob());
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Bob())});
    QCOMPARE(rig.Focuses().last(), Focus(Bob(), 0));
}

void ReadGateTest::ScrollOfAnotherChatIsDropped() {
    Rig rig;
    rig.Messenger();
    rig.Select(Alice());
    rig.Clear();
    rig.Bottom(Bob());
    QVERIFY(!rig.store.timeline.gate.atBottom);
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void ReadGateTest::UpTellsHaomaNotAtTheBottom() {
    Rig rig;
    rig.Holding();
    rig.Up(Alice());
    QVERIFY(rig.Marks().isEmpty());
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus(Alice(), 1)});
    rig.Clear();
    rig.Bottom(Alice());
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
}

void ReadGateTest::LockSendsNoFocusBeforeTheVerb_data() {
    QTest::addColumn<QString>("event");
    QTest::addColumn<bool>("system");
    QTest::addColumn<QString>("verb");
    const QString idle = Word(keeper::kIdle);
    for (const std::string_view event :
         {system_events::kIdleTimer, system_events::kScreensaver, system_events::kScreenLock,
          system_events::kLidClosed, system_events::kSessionEnding, system_events::kSuspend,
          system_events::kCloseWindow}) {
        QTest::newRow(Word(event).toUtf8().constData()) << Word(event) << true << idle;
    }
    QTest::newRow("triple_escape") << Word(system_events::kTripleEscape) << true << Word(keeper::kPanic);
    QTest::newRow("file_quit") << Word(person::kFileQuit) << false << Word(keeper::kLock);
}

void ReadGateTest::LockSendsNoFocusBeforeTheVerb() {
    QFETCH(QString, event);
    QFETCH(bool, system);
    QFETCH(QString, verb);
    Rig rig;
    rig.Holding();
    const QByteArray name = event.toUtf8();
    rig.dispatcher.OnAction(system ? Source::System : Source::Person, std::string_view(name.constData()));
    QCOMPARE(rig.outbox.order, QStringList({QStringLiteral("haoma ") + Word(wire::kClientFocus),
                                            QStringLiteral("keeper ") + verb}));
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus({}, 0)});
}

void ReadGateTest::KeeperLockClosesTheGate() {
    Rig rig;
    rig.Holding();
    rig.Mode(keeper::kModeSoftLock);
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus({}, 0)});
    QVERIFY(rig.Marks().isEmpty());
    QVERIFY(!rig.store.timeline.gate.atBottom);
    QVERIFY(rig.store.timeline.gate.chatTabShown);
}

void ReadGateTest::SecondLaunchClosesTheGate() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kSecondLaunch);
    QVERIFY(rig.store.lock.screen != em::screens::Screen::Messenger);
    QCOMPARE(rig.store.lock.mode, Word(keeper::kModeUnlocked));
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus({}, 0)});
    QVERIFY(!rig.store.timeline.gate.atBottom);
}

void ReadGateTest::PinBackOpensOnlyAtTheBottom() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kSecondLaunch);
    rig.Clear();
    rig.PinBack();
    QCOMPARE(rig.store.lock.screen, em::screens::Screen::Messenger);
    QCOMPARE(rig.store.timeline.openChat, Alice());
    QVERIFY(rig.Marks().isEmpty());
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus(Alice(), 1)});
    rig.Bottom(Alice());
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
}

void ReadGateTest::DroppedPageReportsAreDropped() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kSecondLaunch);
    rig.Bottom(Alice());
    rig.Tab("contacts");
    QVERIFY(!rig.store.timeline.gate.atBottom);
    QVERIFY(rig.store.timeline.gate.chatTabShown);
    rig.Clear();
    rig.PinBack();
    rig.Bottom(Alice());
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
}

void ReadGateTest::HeldBackMarkKeepsTheFocusUp() {
    Rig rig;
    rig.Holding();
    rig.store.session.gateSent.heldChat.clear();
    em::read_gate::Follow(rig.store, false);
    QVERIFY(!rig.store.session.gateSent.markAsk);
    QCOMPARE(em::read_gate::Wanted(rig.store), (em::ClientFocus{Alice(), 1}));
    em::read_gate::Follow(rig.store, true);
    QCOMPARE(rig.store.session.gateSent.markAsk, std::optional<QString>(Alice()));
    QCOMPARE(em::read_gate::Wanted(rig.store), (em::ClientFocus{Alice(), 0}));
}

void ReadGateTest::OpenChatDeletedTellsHaoma() {
    Rig rig;
    rig.Holding();
    rig.Frame(wire::kChatDeleted, {}, {{QStringLiteral("chat_id"), Alice()}});
    QVERIFY(rig.store.timeline.openChat.isEmpty());
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus({}, 0)});
}

void ReadGateTest::EveryActionLeavesHaomaTold() {
    for (const em::Row& row : em::kEventsMap) {
        if (row.kind != em::Kind::Action) {
            continue;
        }
        Rig rig;
        rig.Holding();
        rig.dispatcher.OnAction(row.source, row.name, {});
        const QString name = Word(row.name);
        if (!rig.store.session.haomaConnected) {
            continue;
        }
        QVERIFY2(rig.store.session.gateSent.focus == em::read_gate::Wanted(rig.store),
                 qPrintable(name + QStringLiteral(": haoma holds another focus than the gate's")));
        if (em::read_gate::Holds(rig.store)) {
            QVERIFY2(rig.store.session.gateSent.heldChat == rig.store.timeline.openChat,
                     qPrintable(name + QStringLiteral(": the gate holds with no mark")));
        }
    }
}

void ReadGateTest::SafeLockKeepsWhatHaomaWasTold() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kIdleTimer);
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus({}, 0)});
    rig.Clear();
    rig.store.timeline.chats.insert(Alice(), em::ChatTimeline{});
    rig.Mode(keeper::kModeSafeLock);
    QVERIFY(rig.store.timeline.chats.isEmpty());
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void ReadGateTest::WelcomeSendsTheGateAgain() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kHaomaConnectionLost);
    rig.Welcome();
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
    QCOMPARE(rig.Focuses(), QList<QJsonObject>{Focus(Alice(), 0)});
}

void ReadGateTest::NothingWhileNotConnected() {
    Rig rig;
    rig.Holding();
    rig.System(system_events::kHaomaConnectionLost);
    rig.System(system_events::kWindowInactive);
    rig.System(system_events::kWindowActive);
    QVERIFY(rig.outbox.haoma.isEmpty());
    rig.Welcome();
    QCOMPARE(rig.Marks(), QList<QJsonObject>{Mark(Alice())});
}

QTEST_GUILESS_MAIN(ReadGateTest)
#include "read_gate_test.moc"
