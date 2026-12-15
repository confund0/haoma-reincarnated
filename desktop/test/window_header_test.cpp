
#include <QAction>
#include <QContextMenuEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProxyStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>

#include <chrono>
#include <optional>

#include "src/ui/messenger/chat_header.h"
#include "src/ui/messenger/section_tabs.h"
#include "src/ui/messenger/reset_tor_dialog.h"
#include "src/ui/messenger/status_light.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowHeaderTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void HeaderNamesTheOpenChat();
    void HeaderFollowsAPushOfItsChat();
    void HeaderRightClickOffersMuteAndSendsIt();
    void RowMenuIsForItsRowsChat();
    void PickGoesToTheMenusChatAfterAnotherOpens();
    void LockDropsAnOpenMenu();
    void ClickOnARowFocusesTheMessageBox();
    void OneClickSendsOneSelectUnderASingleClickStyle();
    void HeaderShowsTheMarksAndThePeersOwnNick();
    void OwnStateChipAndThePlaceholder();
    void TabsAndMenusKeepTheAgreedLook();
    void EnterOnAFocusedRowOpensItsChat();
    void MenuKeyOnAFocusedRowShowsItsMenu();
    void LocalLampKeepsThePhonesBands();
    void BottomLightFollowsBackendStatus();
    void StatusFromBeforeTheLightHasNoAge();
    void ReachLampKeepsThePhonesBands();
    void ExternalBurstDueAtTheBorder();
    void TopReachPicksTheShownPeerElseTheFreshest();
    void TopAndMiddleLightsFollowTheStore();
    void EachTabSwitchProbes();
    void SoftLockAndUnlockProbes();
    void WindowShownProbes();
    void TakeResetDropsTheStatus();
    void ResetTorMenuDialogAndSend();
    void ResetTorEndsAtRefusalAndKeeperGone();
    void ResetTorDialogClosesAtALock();
    void LightMenuGoesAtALock();
    void FailedResetShowsTheWordsUntilAnUnlock();
    void FailedResetThenErasedShowsNoWords();
    void PanicDuringAResetEndsAtHardLock();
    void DefaultPanicDuringAResetKeepsTheNewAddress();
    void LateResetReplyAfterALockDialsNothing();
};

namespace {

constexpr int kWaitMs = 2000;
constexpr int kBootstrapDone = 100;
constexpr int kBootstrapPart = 40;

em::ChatHeader& Header(NotesWindow& r) { return *r.window.findChild<em::ChatHeader*>(); }
QListView& Chats(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerChats")); }

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    qsizetype count = 0;
    for (const Sent& sent : r.sent) {
        count += sent.name == nr::Word(action) ? 1 : 0;
    }
    return count;
}

class SingleClickStyle final : public QProxyStyle {
   public:
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* returned) const override {
        if (hint == QStyle::SH_ItemView_ActivateItemOnSingleClick) {
            return 1;
        }
        return QProxyStyle::styleHint(hint, option, widget, returned);
    }
};

}  

void WindowHeaderTest::HeaderNamesTheOpenChat() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(Header(r).isVisible());
    QCOMPARE(Header(r).ChatId(), kStubChatId);
    QCOMPARE(Header(r).accessibleName(), kStubChatName);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QCOMPARE(Header(r).ChatId(), QStringLiteral("c-bob"));
    QCOMPARE(Header(r).accessibleName(), QStringLiteral("Bob"));
}

void WindowHeaderTest::HeaderFollowsAPushOfItsChat() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushHaoma(r, haoma::wire::kChatUpdated,
              {{QStringLiteral("chat"), QJsonObject{{QStringLiteral("chat_id"), kStubChatId},
                                                    {QStringLiteral("kind"), QStringLiteral("direct")},
                                                    {QStringLiteral("peer_id"), QStringLiteral("p-alice")},
                                                    {QStringLiteral("label"), QStringLiteral("Alice B.")}}}});
    QCOMPARE(Header(r).accessibleName(), QStringLiteral("Alice B."));
}

void WindowHeaderTest::HeaderRightClickOffersMuteAndSendsIt() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    RightClickHeader(r);
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QAction* mute = Item(ShownMenu(), QStringLiteral("Mute"));
    QVERIFY(mute != nullptr);
    mute->trigger();
    const Sent* sent = LastSent(r, em::person_actions::kMuteChat);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, QJsonObject({{QStringLiteral("chat_id"), kStubChatId},
                                      {QStringLiteral("notifications_muted"), true}}));
}

void WindowHeaderTest::RowMenuIsForItsRowsChat() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(RightClickRow(r, QStringLiteral("Carol")));
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QVERIFY(Item(ShownMenu(), QStringLiteral("Mute")) == nullptr);
    QAction* unmute = Item(ShownMenu(), QStringLiteral("Unmute"));
    QVERIFY(unmute != nullptr);
    unmute->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kMuteChat)->args,
             QJsonObject({{QStringLiteral("chat_id"), QStringLiteral("c-carol")},
                          {QStringLiteral("notifications_muted"), false}}));
    QCOMPARE(Header(r).ChatId(), kStubChatId);
}

void WindowHeaderTest::PickGoesToTheMenusChatAfterAnotherOpens() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    RightClickHeader(r);
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QPointer<QMenu> menu = ShownMenu();
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kSelectChat,
                               {{QStringLiteral("chat_id"), QStringLiteral("c-bob")}});
    QCOMPARE(Header(r).ChatId(), QStringLiteral("c-bob"));
    QVERIFY(!menu.isNull());
    QAction* mute = Item(menu, QStringLiteral("Mute"));
    QVERIFY(mute != nullptr);
    mute->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kMuteChat)->args,
             QJsonObject({{QStringLiteral("chat_id"), kStubChatId}, {QStringLiteral("notifications_muted"), true}}));
}

void WindowHeaderTest::LockDropsAnOpenMenu() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    RightClickHeader(r);
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QPointer<QMenu> menu = ShownMenu();
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(menu.isNull());
    QCOMPARE(ShownMenu(), nullptr);
}

void WindowHeaderTest::ClickOnARowFocusesTheMessageBox() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QCOMPARE(Chats(r).focusPolicy(), Qt::TabFocus);
    auto* text = r.window.findChild<QWidget*>(QStringLiteral("messengerComposeText"));
    QVERIFY(QTest::qWaitFor([&] { return text->hasFocus(); }, kWaitMs));
    Chats(r).setFocus(Qt::TabFocusReason);
    QVERIFY(QTest::qWaitFor([&] { return Chats(r).hasFocus(); }, kWaitMs));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QCOMPARE(Header(r).ChatId(), QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&] { return text->hasFocus(); }, kWaitMs));
}

void WindowHeaderTest::OneClickSendsOneSelectUnderASingleClickStyle() {
    SingleClickStyle style;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Chats(r).setStyle(&style);
    const qsizetype before = SentCount(r, em::person_actions::kSelectChat);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QCOMPARE(SentCount(r, em::person_actions::kSelectChat), before + 1);
}

void WindowHeaderTest::HeaderShowsTheMarksAndThePeersOwnNick() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(!Header(r).ShowsMuted());
    QCOMPARE(Header(r).RetentionShown(), QStringLiteral("1h"));
    QCOMPARE(Header(r).RenamedFrom(), kStubPeerNick);
    PushHaoma(r, haoma::wire::kChatSettings, {{QStringLiteral("chat_id"), kStubChatId}});
    QVERIFY(Header(r).RetentionShown().isEmpty());
    const QJsonObject peer{{QStringLiteral("id"), QStringLiteral("p-alice")},
                           {QStringLiteral("nick"), kStubPeerNick},
                           {QStringLiteral("label"), kStubPeerNick}};
    PushHaoma(r, haoma::wire::kPeerUpdated, {{QStringLiteral("peer"), peer}});
    QVERIFY(Header(r).RenamedFrom().isEmpty());
    QVERIFY(ClickChat(r, QStringLiteral("Carol")));
    QVERIFY(Header(r).ShowsMuted());
}

void WindowHeaderTest::OwnStateChipAndThePlaceholder() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    auto& chip = *r.window.findChild<QToolButton*>(QStringLiteral("messengerOwnState"));
    auto& compose = *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QVERIFY(chip.text().isEmpty());
    QCOMPARE(chip.toolTip(), QStringLiteral("My status: Available"));
    QCOMPARE(compose.placeholderText(), QStringLiteral("From: ") + kStubOwnNick);
    PushHaoma(r, haoma::wire::kNick, {{QStringLiteral("nick"), QString()}});
    QCOMPARE(compose.placeholderText(), QStringLiteral("Type a message"));
    PushHaoma(r, haoma::wire::kNick, {{QStringLiteral("nick"), QStringLiteral("Me2")}});
    QCOMPARE(compose.placeholderText(), QStringLiteral("From: Me2"));
    PushHaoma(r, haoma::wire::kChatSettings,
              {{QStringLiteral("chat_id"), kStubChatId}, {QStringLiteral("nick_override"), QStringLiteral("Boss")}});
    QCOMPARE(compose.placeholderText(), QStringLiteral("From: Boss"));

    auto* states = chip.findChild<QMenu*>(QStringLiteral("messengerOwnStateMenu"));
    QVERIFY(states != nullptr);
    QTest::mouseClick(&chip, Qt::LeftButton);
    QVERIFY(QTest::qWaitFor([&] { return states->isVisible(); }, kWaitMs));
    Item(states, QStringLiteral("Busy"))->trigger();
    QVERIFY(r.core.store.session.selfPresence.isEmpty());
    QCOMPARE(chip.toolTip(), QStringLiteral("My status: Available"));
    states->hide();
    QTest::mouseClick(&chip, Qt::LeftButton);
    QVERIFY(QTest::qWaitFor([&] { return states->isVisible(); }, kWaitMs));
    QVERIFY(Item(states, QStringLiteral("Available"))->isChecked());
    QVERIFY(!Item(states, QStringLiteral("Busy"))->isChecked());
    states->hide();

    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionMade);
    QTest::mouseClick(&chip, Qt::LeftButton);
    QVERIFY(QTest::qWaitFor([&] { return states->isVisible(); }, kWaitMs));
    QAction* away = Item(states, QStringLiteral("Away"));
    QVERIFY(away != nullptr);
    away->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kSetPresence)->args,
             QJsonObject({{QStringLiteral("state"), QStringLiteral("away")}}));
    QCOMPARE(r.core.store.session.selfPresence, QStringLiteral("away"));
    QCOMPARE(chip.toolTip(), QStringLiteral("My status: Away"));
    QCOMPARE(chip.accessibleName(), QStringLiteral("My status: Away"));
    QCOMPARE(chip.property("state").toString(), QStringLiteral("away"));
    QVERIFY(away->isChecked());
    auto* text = r.window.findChild<QWidget*>(QStringLiteral("messengerComposeText"));
    QVERIFY(text->styleSheet().contains(QStringLiteral("placeholder-text-color")));
    Item(states, QStringLiteral("Available"))->trigger();
    QVERIFY(text->styleSheet().isEmpty());
}

void WindowHeaderTest::EnterOnAFocusedRowOpensItsChat() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Chats(r).setFocus(Qt::TabFocusReason);
    QVERIFY(QTest::qWaitFor([&] { return Chats(r).hasFocus(); }, kWaitMs));
    Chats(r).setCurrentIndex(RowNamed(r, QStringLiteral("Bob")));
    QTest::keyClick(&Chats(r), Qt::Key_Down);
    const QString below = Chats(r).currentIndex().data().toString();
    QVERIFY(below != QStringLiteral("Bob"));
    QTest::keyClick(&Chats(r), Qt::Key_Return);
    QCOMPARE(LastSent(r, em::person_actions::kSelectChat)->args.value(QStringLiteral("chat_id")).toString(),
             r.core.store.timeline.openChat);
    QCOMPARE(Header(r).accessibleName(), below);
}

void WindowHeaderTest::MenuKeyOnAFocusedRowShowsItsMenu() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Chats(r).setFocus(Qt::TabFocusReason);
    QVERIFY(QTest::qWaitFor([&] { return Chats(r).hasFocus(); }, kWaitMs));
    Chats(r).setCurrentIndex(RowNamed(r, QStringLiteral("Carol")));
    const QModelIndex bob = RowNamed(r, QStringLiteral("Bob"));
    const QPoint overBob = Chats(r).viewport()->mapTo(&Chats(r), Chats(r).visualRect(bob).center());
    QContextMenuEvent key(QContextMenuEvent::Keyboard, overBob, Chats(r).mapToGlobal(overBob));
    QApplication::sendEvent(&Chats(r), &key);
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QAction* unmute = Item(ShownMenu(), QStringLiteral("Unmute"));
    QVERIFY(unmute != nullptr);
    unmute->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kMuteChat)->args.value(QStringLiteral("chat_id")).toString(),
             QStringLiteral("c-carol"));
}

void WindowHeaderTest::TabsAndMenusKeepTheAgreedLook() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    auto& tabs = *r.window.findChild<QTabWidget*>(QStringLiteral("messengerTabs"));
    r.window.findChild<QToolButton*>(QStringLiteral("messengerContactsButton"))->click();
    r.window.findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"))->click();
    QCOMPARE(tabs.count(), 3);
    QTabBar& bar = *tabs.tabBar();
    for (int index = 0; index < tabs.count(); ++index) {
        QVERIFY(tabs.tabText(index).isEmpty());
        QVERIFY(!tabs.tabIcon(index).isNull());
        QCOMPARE(bar.tabRect(index).width(), em::SectionTabs::kHandleWidth);
    }
    QCOMPARE(bar.tabButton(0, QTabBar::RightSide), nullptr);
    QCOMPARE(bar.tabButton(1, QTabBar::RightSide)->objectName(), QStringLiteral("messengerTabClose"));
    QCOMPARE(bar.tabButton(2, QTabBar::RightSide)->objectName(), QStringLiteral("messengerTabClose"));

    auto& chip = *r.window.findChild<QToolButton*>(QStringLiteral("messengerOwnState"));
    em::theme::Apply(Qapp(), em::theme::DefaultTheme(), 1.0);
    QApplication::processEvents();
    QCOMPARE(chip.width(), chip.height());
    auto* states = chip.findChild<QMenu*>(QStringLiteral("messengerOwnStateMenu"));
    QVERIFY(states->testAttribute(Qt::WA_TranslucentBackground));
    tabs.setCurrentIndex(0);
    RightClickHeader(r);
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QVERIFY(ShownMenu()->testAttribute(Qt::WA_TranslucentBackground));
    QVERIFY(ShownMenu()->windowFlags().testFlag(Qt::FramelessWindowHint));
}

void WindowHeaderTest::LocalLampKeepsThePhonesBands() {
    using Lamp = em::StatusLight::Lamp;
    using std::chrono::seconds;
    em::StatusPart ready;
    ready.backend.torReady = true;
    em::StatusPart booting;
    em::StatusPart unreachable;
    unreachable.backend.torUnreachable = true;
    QCOMPARE(em::StatusLight::LocalLamp(ready, std::nullopt), Lamp::Expired);
    QCOMPARE(em::StatusLight::LocalLamp(unreachable, std::nullopt), Lamp::Bad);
    QCOMPARE(em::StatusLight::LocalLamp(unreachable, seconds(600)), Lamp::Bad);
    QCOMPARE(em::StatusLight::LocalLamp(ready, seconds(0)), Lamp::Ok);
    QCOMPARE(em::StatusLight::LocalLamp(ready, seconds(15)), Lamp::Ok);
    QCOMPARE(em::StatusLight::LocalLamp(ready, seconds(16)), Lamp::Warn);
    QCOMPARE(em::StatusLight::LocalLamp(ready, seconds(60)), Lamp::Warn);
    QCOMPARE(em::StatusLight::LocalLamp(ready, seconds(61)), Lamp::Expired);
    QCOMPARE(em::StatusLight::LocalLamp(booting, seconds(0)), Lamp::Warn);
    QCOMPARE(em::StatusLight::LocalLamp(booting, seconds(61)), Lamp::Expired);
}

void WindowHeaderTest::BottomLightFollowsBackendStatus() {
    using Lamp = em::StatusLight::Lamp;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto& light = *r.window.findChild<em::StatusLight*>();
    QCOMPARE(light.Local(), Lamp::Expired);
    const auto push = [&r](const QJsonObject& tor) {
        PushHaoma(r, haoma::wire::kBackendStatus,
                  {{QStringLiteral("backend_reachable"), true},
                   {QStringLiteral("tor"), tor},
                   {QStringLiteral("onion_count"), 2}});
    };
    push({{QStringLiteral("bootstrap"), kBootstrapDone}, {QStringLiteral("ready"), true}});
    QCOMPARE(r.core.store.status.backendPushes, 1U);
    QCOMPARE(r.core.store.status.backend.onionCount, 2);
    QCOMPARE(light.Local(), Lamp::Ok);
    push({{QStringLiteral("bootstrap"), kBootstrapPart}});
    QCOMPARE(r.core.store.status.backend.torBootstrap, kBootstrapPart);
    QCOMPARE(light.Local(), Lamp::Warn);
    push({{QStringLiteral("unreachable"), true}});
    QCOMPARE(light.Local(), Lamp::Bad);
    QCOMPARE(r.core.store.status.backendPushes, 3U);
}

void WindowHeaderTest::StatusFromBeforeTheLightHasNoAge() {
    using Lamp = em::StatusLight::Lamp;
    NotesWindow r;
    const QJsonObject ready{{QStringLiteral("tor"), QJsonObject{{QStringLiteral("ready"), true}}}};
    PushHaoma(r, haoma::wire::kBackendStatus, ready);
    QVERIFY(OpenAlice(r));
    const auto& light = *r.window.findChild<em::StatusLight*>();
    QCOMPARE(light.Local(), Lamp::Expired);
    PushHaoma(r, haoma::wire::kBackendStatus, ready);
    QCOMPARE(light.Local(), Lamp::Ok);
}

void WindowHeaderTest::ReachLampKeepsThePhonesBands() {
    using haoma::desktop::status::ReachLamp;
    using Lamp = haoma::desktop::status::Lamp;
    using haoma::desktop::ReachState;
    constexpr qint64 kNow = 1000;

    QCOMPARE(ReachLamp(std::nullopt, kNow), Lamp::Expired);
    QCOMPARE(ReachLamp(ReachState{.ok = false, .at = kNow}, kNow), Lamp::Bad);
    QCOMPARE(ReachLamp(ReachState{.ok = false, .at = kNow - 180}, kNow), Lamp::Bad);
    QCOMPARE(ReachLamp(ReachState{.ok = false, .at = kNow - 181}, kNow), Lamp::Expired);
    QCOMPARE(ReachLamp(ReachState{.ok = true, .at = kNow}, kNow), Lamp::Ok);
    QCOMPARE(ReachLamp(ReachState{.ok = true, .at = kNow - 30}, kNow), Lamp::Ok);
    QCOMPARE(ReachLamp(ReachState{.ok = true, .at = kNow - 31}, kNow), Lamp::Warn);
    QCOMPARE(ReachLamp(ReachState{.ok = true, .at = kNow - 180}, kNow), Lamp::Warn);
    QCOMPARE(ReachLamp(ReachState{.ok = true, .at = kNow - 181}, kNow), Lamp::Expired);
}

void WindowHeaderTest::ExternalBurstDueAtTheBorder() {
    using haoma::desktop::status::ExternalBurstDue;
    em::StatusPart status;
    constexpr qint64 kNow = 1000;
    constexpr qint64 kStillFresh = 29;
    constexpr qint64 kFresh = 30;
    QVERIFY(ExternalBurstDue(status, kNow));  
    status.externalReach = em::ReachState{.ok = false, .at = kNow};
    QVERIFY(ExternalBurstDue(status, kNow));  
    status.externalReach = em::ReachState{.ok = true, .at = kNow - kStillFresh};
    QVERIFY(!ExternalBurstDue(status, kNow));
    status.externalReach = em::ReachState{.ok = true, .at = kNow - kFresh};
    QVERIFY(ExternalBurstDue(status, kNow));
}

void WindowHeaderTest::TopReachPicksTheShownPeerElseTheFreshest() {
    using haoma::desktop::status::TopReach;
    em::StatusPart status;
    constexpr qint64 kOldAt = 100;
    constexpr qint64 kNewAt = 200;
    status.selfReach.insert(QStringLiteral("old"), em::ReachState{.ok = true, .at = kOldAt});
    status.selfReach.insert(QStringLiteral("new"), em::ReachState{.ok = true, .at = kNewAt});
    QCOMPARE(TopReach(status, QString()).value_or(em::ReachState{}).at, kNewAt);
    QVERIFY(!TopReach(status, QStringLiteral("absent")).has_value());
    QCOMPARE(TopReach(status, QStringLiteral("old")).value_or(em::ReachState{}).at, kOldAt);
}

void WindowHeaderTest::TopAndMiddleLightsFollowTheStore() {
    using Lamp = em::StatusLight::Lamp;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto& light = *r.window.findChild<em::StatusLight*>();
    QCOMPARE(light.Top(), Lamp::Expired);
    QCOMPARE(light.Middle(), Lamp::Expired);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    r.core.store.status.selfReach.insert(QStringLiteral("p-alice"), em::ReachState{.ok = true, .at = now - 1});
    r.core.store.status.selfReach.insert(QStringLiteral("p-carol"), em::ReachState{.ok = false, .at = now});
    r.core.store.status.externalReach = em::ReachState{.ok = false, .at = now};
    QCOMPARE(light.Top(), Lamp::Ok);
    QCOMPARE(light.Middle(), Lamp::Bad);
}

namespace {

qsizetype Probes(NotesWindow& r) { return HaomaFrames(r, haoma::wire::kPeerSelfProbe).size(); }

void ClickSection(NotesWindow& r, const char* name) {
    r.window.findChild<QToolButton*>(QLatin1StringView(name))->click();
    QApplication::processEvents();
}

}  

void WindowHeaderTest::EachTabSwitchProbes() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    ClickSection(r, "messengerSettingsButton");
    const qsizetype before = Probes(r);
    ClickSection(r, "messengerAddContactButton");
    QCOMPARE(Probes(r), before + 1);
    ClickSection(r, "messengerSettingsButton");
    QCOMPARE(Probes(r), before + 2);
    ClickSection(r, "messengerSettingsButton");
    QCOMPARE(Probes(r), before + 2);
}

void WindowHeaderTest::SoftLockAndUnlockProbes() {
    NotesWindow r;
    FillStubs(r);
    QVERIFY(Activate(r));
    OpenMessenger(r);
    SearchConnected(r);
    QApplication::processEvents();
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("idle")}});
    QApplication::processEvents();
    r.sent.clear();
    r.core.outbox.haoma.clear();
    OpenMessenger(r);
    QVERIFY(QTest::qWaitFor([&r] { return Probes(r) > 0; }, kWaitMs));
    QVERIFY(LastSent(r, em::person_actions::kShownPeer) != nullptr);
}

void WindowHeaderTest::WindowShownProbes() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    r.window.hide();
    QApplication::processEvents();
    r.core.outbox.haoma.clear();
    r.window.show();
    QVERIFY(QTest::qWaitFor([&r] { return Probes(r) > 0; }, kWaitMs));
    QCOMPARE(HaomaFrames(r, haoma::wire::kExternalProbeBurst).size(), 1);
}

namespace {

QMenu* LightMenu() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* menu = qobject_cast<QMenu*>(widget);
        if (menu != nullptr && menu->objectName() == QStringLiteral("statusLightMenu") && menu->isVisible()) {
            return menu;
        }
    }
    return nullptr;
}

QMenu* RightClickLight(NotesWindow& r) {
    auto* light = r.window.findChild<em::StatusLight*>();
    const QPoint at = light->rect().center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, at, light->mapToGlobal(at));
    QApplication::sendEvent(light, &event);
    return LightMenu();
}

em::ResetTorDialog* AskReset(NotesWindow& r) {
    QMenu* menu = RightClickLight(r);
    if (menu == nullptr) {
        return nullptr;
    }
    menu->findChild<QAction*>(QStringLiteral("statusLightResetTor"))->trigger();
    menu->close();
    QApplication::processEvents();
    return r.window.findChild<em::ResetTorDialog*>();
}

bool ResetSent(NotesWindow& r) {
    em::ResetTorDialog* dialog = AskReset(r);
    if (dialog == nullptr) {
        return false;
    }
    dialog->findChild<QPushButton*>(QStringLiteral("resetTorReset"))->click();
    QApplication::processEvents();
    return KeeperLines(r, em::keeper::kResetTor).size() == 1;
}

void Refuse(NotesWindow& r, std::string_view verb, std::string_view code) {
    AnswerKeeper(r, verb, {{QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(code)}});
}

void HardLock(NotesWindow& r, const char* reason) {
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("hard-lock")},
               {QStringLiteral("reason"), QString::fromUtf8(reason)}});
    QApplication::processEvents();
}

bool PinMatch(NotesWindow& r) {
    if (!Activate(r)) {
        return false;
    }
    auto& search = *r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    search.setFocus();
    QTest::keyClick(&search, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClicks(&search, QStringLiteral("1"));
    QTest::keyClick(&search, Qt::Key_Return);
    AnswerKeeper(r, em::keeper::kCheckPin, {{QStringLiteral("match"), true}});
    QApplication::processEvents();
    return r.core.store.lock.screen == em::screens::Screen::PassphraseWindow;
}

const QLabel& PassphraseError(NotesWindow& r) {
    return *r.window.findChild<QLabel*>(QStringLiteral("passphraseError"));
}

}  

void WindowHeaderTest::TakeResetDropsTheStatus() {
    constexpr int kSomePushes = 5;
    em::Store store;
    const auto fill = [&store] {
        store.status.backend.torReady = true;
        store.status.backendPushes = kSomePushes;
        store.status.selfReach.insert(QStringLiteral("p-alice"), em::ReachState{.ok = true, .at = 1});
        store.status.externalReach = em::ReachState{.ok = true, .at = 1};
    };
    fill();
    QVERIFY(em::status::TakeReset(store));
    QCOMPARE(store.status.backend, em::BackendStatus{});
    QCOMPARE(store.status.backendPushes, 0U);
    QVERIFY(store.status.selfReach.isEmpty());
    QCOMPARE(store.status.externalReach, em::ReachState{});
    fill();
    store.status.resetId = QStringLiteral("k-9");
    const em::StatusPart before = store.status;
    QVERIFY(!em::status::TakeReset(store));
    QCOMPARE(store.status, before);
}

void WindowHeaderTest::ResetTorMenuDialogAndSend() {
    using Lamp = em::StatusLight::Lamp;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto& light = *r.window.findChild<em::StatusLight*>();
    PushHaoma(r, haoma::wire::kBackendStatus,
              {{QStringLiteral("tor"), QJsonObject{{QStringLiteral("bootstrap"), kBootstrapDone},
                                                   {QStringLiteral("ready"), true}}}});
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    r.core.store.status.selfReach.insert(QStringLiteral("p-alice"), em::ReachState{.ok = true, .at = now});
    r.core.store.status.externalReach = em::ReachState{.ok = true, .at = now};
    QCOMPARE(light.Local(), Lamp::Ok);
    QCOMPARE(light.Middle(), Lamp::Ok);
    r.core.store.session.haomaConnected = false;

    QMenu* menu = RightClickLight(r);
    QVERIFY(menu != nullptr);
    QAction* item = menu->findChild<QAction*>(QStringLiteral("statusLightResetTor"));
    QCOMPARE(item->text(), QStringLiteral("Reset Tor"));
    QVERIFY(item->isEnabled());
    menu->close();
    QApplication::processEvents();

    QPointer<em::ResetTorDialog> dialog = AskReset(r);
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Reset Tor?"));
    QCOMPARE(dialog->text(), QStringLiteral("Reset Tor?"));
    QCOMPARE(dialog->informativeText(),
             QStringLiteral("This device's tor and daemons restart. Contacts cannot reach it for a short while, "
                            "and calls and file transfers in progress end."));
    auto* cancel = dialog->findChild<QPushButton*>(QStringLiteral("resetTorCancel"));
    QCOMPARE(dialog->defaultButton(), cancel);
    QCOMPARE(dialog->escapeButton(), cancel);
    QCOMPARE(dialog->findChild<QPushButton*>(QStringLiteral("resetTorReset"))->text(), QStringLiteral("Reset"));
    QTest::keyClick(dialog, Qt::Key_Escape);
    QVERIFY(QTest::qWaitFor([&dialog] { return dialog.isNull(); }, kWaitMs));
    QVERIFY(KeeperLines(r, em::keeper::kResetTor).isEmpty());
    QCOMPARE(light.Local(), Lamp::Ok);

    QVERIFY(ResetSent(r));
    const QString id = KeeperLines(r, em::keeper::kResetTor).first().value(QStringLiteral("id")).toString();
    QCOMPARE(r.core.store.status.resetId, id);
    QCOMPARE(r.core.store.status.backendPushes, 0U);
    QCOMPARE(light.Top(), Lamp::Expired);
    QCOMPARE(light.Middle(), Lamp::Expired);
    QCOMPARE(light.Local(), Lamp::Expired);

    menu = RightClickLight(r);
    QVERIFY(menu != nullptr);
    QVERIFY(!menu->findChild<QAction*>(QStringLiteral("statusLightResetTor"))->isEnabled());
    menu->close();
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kResetTor);
    QCOMPARE(KeeperLines(r, em::keeper::kResetTor).size(), 1);
    QCOMPARE(r.core.store.status.resetId, id);

    AnswerKeeper(r, em::keeper::kResetTor, {});
    QVERIFY(r.core.store.status.resetId.isEmpty());
}

void WindowHeaderTest::ResetTorEndsAtRefusalAndKeeperGone() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(ResetSent(r));
    QVERIFY(!r.core.store.status.resetId.isEmpty());
    Refuse(r, em::keeper::kResetTor, em::keeper::kCodeLocked);
    QVERIFY(r.core.store.status.resetId.isEmpty());
    QCOMPARE(r.core.store.lock.refusedVerb, QStringLiteral("reset_tor"));
    QVERIFY(!r.core.store.lock.resetFailed);

    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kResetTor);
    QCOMPARE(KeeperLines(r, em::keeper::kResetTor).size(), 2);
    QVERIFY(!r.core.store.status.resetId.isEmpty());
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kKeeperGone);
    QVERIFY(r.core.store.status.resetId.isEmpty());
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kResetTor);
    QCOMPARE(KeeperLines(r, em::keeper::kResetTor).size(), 2);
    QVERIFY(r.core.store.status.resetId.isEmpty());
}

void WindowHeaderTest::ResetTorDialogClosesAtALock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QPointer<em::ResetTorDialog> dialog = AskReset(r);
    QVERIFY(dialog != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("hard-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(dialog != nullptr);
    QVERIFY(!dialog->isVisible());
    QVERIFY(KeeperLines(r, em::keeper::kResetTor).isEmpty());

    NotesWindow soft;
    QVERIFY(OpenAlice(soft));
    QPointer<em::ResetTorDialog> softDialog = AskReset(soft);
    QVERIFY(softDialog != nullptr);
    Keeper(soft, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
                  {QStringLiteral("mode"), QStringLiteral("soft-lock")},
                  {QStringLiteral("reason"), QStringLiteral("idle")}});
    QVERIFY(softDialog == nullptr || !softDialog->isVisible());
    QVERIFY(KeeperLines(soft, em::keeper::kResetTor).isEmpty());

    NotesWindow gone;
    QVERIFY(OpenAlice(gone));
    QPointer<em::ResetTorDialog> goneDialog = AskReset(gone);
    QVERIFY(goneDialog != nullptr);
    gone.core.dispatcher.OnAction(em::Source::System, em::system_events::kKeeperGone);
    QApplication::processEvents();
    QVERIFY(goneDialog == nullptr || !goneDialog->isVisible());
    QVERIFY(KeeperLines(gone, em::keeper::kResetTor).isEmpty());

    NotesWindow s;
    QVERIFY(OpenAlice(s));
    QVERIFY(ResetSent(s));
    Keeper(s, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("idle")}});
    QVERIFY(s.core.store.status.resetId.isEmpty());
}

void WindowHeaderTest::FailedResetShowsTheWordsUntilAnUnlock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(ResetSent(r));
    HardLock(r, "daemon_failed");
    QVERIFY(r.core.store.status.resetId.isEmpty());
    Refuse(r, em::keeper::kResetTor, em::keeper::kCodeDaemonFailed);
    QCOMPARE(r.core.store.lock.refusedVerb, QStringLiteral("reset_tor"));
    QCOMPARE(r.core.store.lock.refusedCode, QStringLiteral("daemon_failed"));
    QVERIFY(PinMatch(r));
    QVERIFY(PassphraseError(r).isVisible());
    QCOMPARE(PassphraseError(r).text(), QStringLiteral("The messenger did not start. Try again."));
    QTest::keyClicks(QApplication::focusWidget(), QStringLiteral("p"));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
    QCOMPARE(KeeperLines(r, em::keeper::kUnlock).size(), 1);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("unlocked")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    AnswerKeeper(r, em::keeper::kUnlock, {});
    QVERIFY(!r.core.store.lock.resetFailed);
    HardLock(r, "person");
    QVERIFY(PinMatch(r));
    QVERIFY(!PassphraseError(r).isVisible());
}

void WindowHeaderTest::FailedResetThenErasedShowsNoWords() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(ResetSent(r));
    HardLock(r, "daemon_failed");
    Refuse(r, em::keeper::kResetTor, em::keeper::kCodeDaemonFailed);
    QVERIFY(r.core.store.lock.resetFailed);
    Keeper(r, {{QStringLiteral("event"), nr::Word(em::keeper::kErased)},
               {QStringLiteral("first_run"), true},
               {QStringLiteral("vault_exists"), false},
               {QStringLiteral("mode"), nr::Word(em::keeper::kModeHardLock)},
               {QStringLiteral("arm_keys"), QString()},
               {QStringLiteral("system_tor"), false},
               {QStringLiteral("complete"), true},
               {QStringLiteral("self_destruct"), false}});
    QVERIFY(!r.core.store.lock.resetFailed);
    QVERIFY(PinMatch(r));
    QVERIFY(!PassphraseError(r).isVisible());
}

void WindowHeaderTest::LightMenuGoesAtALock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(RightClickLight(r) != nullptr);
    HardLock(r, "person");
    QVERIFY(QTest::qWaitFor([] { return LightMenu() == nullptr; }, kWaitMs));
}

void WindowHeaderTest::PanicDuringAResetEndsAtHardLock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(ResetSent(r));
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kTripleEscape);
    QCOMPARE(KeeperLines(r, em::keeper::kPanic).size(), 1);
    QVERIFY(!r.core.store.status.resetId.isEmpty());
    AnswerKeeper(r, em::keeper::kResetTor, {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:40001")}});
    QVERIFY(r.core.store.status.resetId.isEmpty());
    QCOMPARE(r.core.store.session.apiAddr, QStringLiteral("127.0.0.1:40001"));
    HardLock(r, "panic");
    QVERIFY(r.core.store.session.apiAddr.isEmpty());
    AnswerKeeper(r, em::keeper::kPanic, {});
    QVERIFY(PinMatch(r));
    QVERIFY(!PassphraseError(r).isVisible());
}

void WindowHeaderTest::DefaultPanicDuringAResetKeepsTheNewAddress() {
    const QJsonObject softLock{{QStringLiteral("event"), QStringLiteral("mode_changed")},
                               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
                               {QStringLiteral("reason"), QStringLiteral("panic")}};
    const QJsonObject reply{{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:40001")}};
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QString before = r.core.store.session.apiAddr;
    QVERIFY(ResetSent(r));
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kTripleEscape);
    QCOMPARE(KeeperLines(r, em::keeper::kPanic).size(), 1);
    AnswerKeeper(r, em::keeper::kResetTor, reply);
    QVERIFY(r.core.store.status.resetId.isEmpty());
    Keeper(r, softLock);
    AnswerKeeper(r, em::keeper::kPanic, {});
    QCOMPARE(r.core.store.session.apiAddr, QStringLiteral("127.0.0.1:40001"));
    QVERIFY(r.core.store.status.resetId.isEmpty());

    NotesWindow early;
    QVERIFY(OpenAlice(early));
    QVERIFY(ResetSent(early));
    Keeper(early, softLock);
    QVERIFY(early.core.store.status.resetId.isEmpty());
    AnswerKeeper(early, em::keeper::kResetTor, reply);
    QCOMPARE(early.core.store.session.apiAddr, before);
}

void WindowHeaderTest::LateResetReplyAfterALockDialsNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(ResetSent(r));
    HardLock(r, "person");
    QVERIFY(r.core.store.status.resetId.isEmpty());
    QVERIFY(r.core.store.session.apiAddr.isEmpty());
    AnswerKeeper(r, em::keeper::kResetTor, {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:40001")}});
    QVERIFY(r.core.store.session.apiAddr.isEmpty());
    QVERIFY(r.core.store.status.resetId.isEmpty());
}

namespace {
const Area kArea{&MakeArea<WindowHeaderTest>};
}  

}  

#include "window_header_test.moc"
