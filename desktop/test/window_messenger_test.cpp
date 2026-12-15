
#include <QImage>
#include <QLabel>
#include <QListView>
#include <QMenuBar>
#include <QSignalSpy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QWheelEvent>

#include "src/ui/landing_page.h"
#include "src/ui/messenger/chat_list.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/status_light.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowMessengerTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void MessengerShowsTheLandingPage();
    void MessengerPageDroppedWhenTheScreenLeaves();
    void ChatTabNeverCloses();
    void SectionTabsKeepTheirOrder();
    void SectionTabClosesAndOpensAgain();
    void ChatListKeepsItsFloor();
    void CtrlWheelZoomsTheMessenger();
    void BarItemMarksTheShownSection();
    void ChatListSaysNoChatsYetWhenEmpty();
    void ChatListShowsTheStoreNewestFirst();
    void ChatListFollowsTheStore();
    void OpenChatKeepsItsMark();
    void ClickOpensTheChatThroughTheDispatcher();
    void ChatRowNameTakesTheCallFirst();
    void ChatRowsFollowTheTheme();
    void ChatRowTimesAreDrawnEachMinute();
};

namespace {

QWidget* Shown(NotesWindow& r) { return r.window.findChild<QStackedWidget*>()->currentWidget(); }
QTabWidget& Tabs(NotesWindow& r) { return *r.window.findChild<QTabWidget*>(QStringLiteral("messengerTabs")); }

QStringList TabTitles(NotesWindow& r) {
    QStringList titles;
    for (int index = 0; index < Tabs(r).count(); ++index) {
        titles.append(Tabs(r).tabToolTip(index));
    }
    return titles;
}

QStringList ShownMenus(NotesWindow& r) {
    QStringList titles;
    for (const QAction* action : r.window.menuBar()->actions()) {
        if (action->isVisible() && action->menu() != nullptr) {
            titles.append(action->text());
        }
    }
    return titles;
}

QAction* MenuItem(NotesWindow& r, const QString& menu, const QString& item) {
    for (const QAction* entry : r.window.menuBar()->actions()) {
        if (entry->text() == menu && entry->menu() != nullptr) {
            for (QAction* action : entry->menu()->actions()) {
                if (action->text() == item) {
                    return action;
                }
            }
        }
    }
    return nullptr;
}

void Click(NotesWindow& r, const char* button) {
    QTest::mouseClick(r.window.findChild<QToolButton*>(QLatin1StringView(button)), Qt::LeftButton);
}

QListView& ChatList(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerChats")); }
QLabel& NoChats(NotesWindow& r) { return *r.window.findChild<QLabel*>(QStringLiteral("messengerEmpty")); }

QStringList ChatNames(NotesWindow& r) {
    QStringList names;
    const QAbstractItemModel& model = *ChatList(r).model();
    for (int row = 0; row < model.rowCount(); ++row) {
        names.append(model.index(row, 0).data().toString());
    }
    return names;
}

QStringList StubNames() {
    return {QStringLiteral("Erin"),
            QStringLiteral("Alice"),
            QStringLiteral("Dave"),
            QStringLiteral("Bob"),
            QStringLiteral("Carol"),
            QStringLiteral("Book club"),
            QStringLiteral("Maximiliana Konstantinopoulou-Abernathy"),
            QStringLiteral("g-7d2e44"),
            QStringLiteral("k3f9a2c7")};
}

class PaintCount final : public QObject {
   public:
    [[nodiscard]] int Count() const { return count_; }

   protected:
    bool eventFilter(QObject*  , QEvent* event) override {
        if (event->type() == QEvent::Paint) {
            ++count_;
        }
        return false;
    }

   private:
    int count_ = 0;
};

em::ChatEntry Chat(const char* chatty, qint64 unread, em::ChatKind kind = em::ChatKind::Direct) {
    em::ChatEntry chat;
    chat.kind = kind;
    chat.chatty = QString::fromUtf8(chatty);
    chat.unreadCount = unread;
    return chat;
}

}  

void WindowMessengerTest::MessengerShowsTheLandingPage() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Messenger);
    QVERIFY(Messenger(r) != nullptr);
    QCOMPARE(Shown(r), Messenger(r));
    QCOMPARE(ShownMenus(r), QStringList({QStringLiteral("&File"), QStringLiteral("&Edit"), QStringLiteral("&View"),
                                         QStringLiteral("&Go")}));
    QCOMPARE(TabTitles(r), QStringList({QStringLiteral("Chat")}));
    const auto* chatTab = qobject_cast<QStackedWidget*>(Tabs(r).currentWidget());
    QVERIFY(chatTab != nullptr);
    QCOMPARE(chatTab->currentWidget(), Messenger(r)->findChild<em::LandingPage*>());
    QCOMPARE(r.window.findChild<QLabel*>(QStringLiteral("landingStatement"))->text(), em::LandingPage::Statement());
}

void WindowMessengerTest::MessengerPageDroppedWhenTheScreenLeaves() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    QPointer<em::MessengerPage> page = Messenger(r);
    QVERIFY(!page.isNull());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QVERIFY(Shown(r) != page.data());
    QVERIFY(!ShownMenus(r).contains(QStringLiteral("&Go")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(page.isNull());
    QCOMPARE(Messenger(r), nullptr);
}

void WindowMessengerTest::ChatTabNeverCloses() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    QCOMPARE(Tabs(r).tabBar()->tabButton(0, QTabBar::LeftSide), nullptr);
    QCOMPARE(Tabs(r).tabBar()->tabButton(0, QTabBar::RightSide), nullptr);
    QAction* closeTab = MenuItem(r, QStringLiteral("&File"), QStringLiteral("&Close tab"));
    QVERIFY(closeTab != nullptr);
    QVERIFY(!closeTab->isEnabled());
    QTest::keyClick(&r.window, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(TabTitles(r), QStringList({QStringLiteral("Chat")}));
    Click(r, "messengerSettingsButton");
    QVERIFY(closeTab->isEnabled());
}

void WindowMessengerTest::SectionTabsKeepTheirOrder() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    Click(r, "messengerSettingsButton");
    Click(r, "messengerContactsButton");
    QTest::mouseClick(r.window.findChild<em::StatusLight*>(), Qt::LeftButton);
    MenuItem(r, QStringLiteral("&Go"), QStringLiteral("&Add contact"))->trigger();
    const QStringList all = {QStringLiteral("Chat"), QStringLiteral("Contacts"), QStringLiteral("Add contact"),
                             QStringLiteral("Settings"), QStringLiteral("Status")};
    QCOMPARE(TabTitles(r), all);
    QCOMPARE(Tabs(r).tabToolTip(Tabs(r).currentIndex()), QStringLiteral("Add contact"));
    Click(r, "messengerSettingsButton");
    QCOMPARE(TabTitles(r), all);
    QCOMPARE(Tabs(r).tabToolTip(Tabs(r).currentIndex()), QStringLiteral("Settings"));
    MenuItem(r, QStringLiteral("&Go"), QStringLiteral("&Chat"))->trigger();
    QCOMPARE(Tabs(r).currentIndex(), 0);
}

void WindowMessengerTest::SectionTabClosesAndOpensAgain() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    QTest::keyClick(&r.window, Qt::Key_2, Qt::ControlModifier);
    Click(r, "messengerSettingsButton");
    QTest::keyClick(&r.window, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(TabTitles(r), QStringList({QStringLiteral("Chat"), QStringLiteral("Contacts")}));
    QCOMPARE(Tabs(r).currentIndex(), 1);
    QWidget* closeButton = Tabs(r).tabBar()->tabButton(1, QTabBar::RightSide);
    QVERIFY(closeButton != nullptr);
    QTest::mouseClick(closeButton, Qt::LeftButton);
    QCOMPARE(TabTitles(r), QStringList({QStringLiteral("Chat")}));
    Click(r, "messengerSettingsButton");
    Click(r, "messengerContactsButton");
    QCOMPARE(TabTitles(r), QStringList({QStringLiteral("Chat"), QStringLiteral("Contacts"), QStringLiteral("Settings")}));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(Tabs(r).count(), 3);
}

void WindowMessengerTest::ChatListKeepsItsFloor() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    constexpr int kSmallestWidth = 1024;
    constexpr int kSmallestHeight = 768;
    constexpr int kFloor = 200;
    r.window.resize(kSmallestWidth, kSmallestHeight);
    QApplication::processEvents();
    auto* split = r.window.findChild<QSplitter*>(QStringLiteral("messengerSplit"));
    QSplitterHandle* handle = split->handle(1);
    const QPoint grab = handle->rect().center();
    QTest::mousePress(handle, Qt::LeftButton, {}, grab);
    QTest::mouseMove(handle, handle->mapFromGlobal(split->mapToGlobal(QPoint(1, grab.y()))));
    QTest::mouseRelease(handle, Qt::LeftButton, {}, handle->mapFromGlobal(split->mapToGlobal(QPoint(1, grab.y()))));
    QApplication::processEvents();
    QCOMPARE(split->sizes().constFirst(), kFloor);
    QVERIFY(split->widget(0)->isVisible());
}

void WindowMessengerTest::CtrlWheelZoomsTheMessenger() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    QWidget* target = Tabs(r).currentWidget();
    const QPointF at(4, 4);
    constexpr int kNotch = 120;
    QWheelEvent event(at, target->mapToGlobal(at), QPoint(), QPoint(0, kNotch), Qt::NoButton, Qt::ControlModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(target, &event);
    QVERIFY(!r.sent.isEmpty());
    QCOMPARE(r.sent.last().name, QStringLiteral("change_zoom"));
}

void WindowMessengerTest::BarItemMarksTheShownSection() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    const auto checked = [&r] {
        QStringList names;
        for (const char* name : {"messengerContactsButton", "messengerAddContactButton", "messengerSettingsButton",
                                 "messengerStatusLight"}) {
            if (r.window.findChild<QToolButton*>(QLatin1StringView(name))->isChecked()) {
                names.append(QLatin1StringView(name));
            }
        }
        return names;
    };
    QCOMPARE(checked(), QStringList());
    Click(r, "messengerSettingsButton");
    QCOMPARE(checked(), QStringList({QStringLiteral("messengerSettingsButton")}));
    Click(r, "messengerSettingsButton");
    QCOMPARE(checked(), QStringList({QStringLiteral("messengerSettingsButton")}));
    Click(r, "messengerStatusLight");
    QCOMPARE(checked(), QStringList({QStringLiteral("messengerStatusLight")}));
    QTest::keyClick(&r.window, Qt::Key_2, Qt::ControlModifier);
    QCOMPARE(checked(), QStringList({QStringLiteral("messengerContactsButton")}));
    MenuItem(r, QStringLiteral("&Go"), QStringLiteral("&Chat"))->trigger();
    QCOMPARE(checked(), QStringList());
    Click(r, "messengerSettingsButton");
    QTest::keyClick(&r.window, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(Tabs(r).tabToolTip(Tabs(r).currentIndex()), QStringLiteral("Status"));
    QCOMPARE(checked(), QStringList({QStringLiteral("messengerStatusLight")}));
}

void WindowMessengerTest::ChatListSaysNoChatsYetWhenEmpty() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    QVERIFY(r.window.findChild<QLabel*>(QStringLiteral("messengerChatsTitle"))->isVisible());
    QCOMPARE(r.window.findChild<QLabel*>(QStringLiteral("messengerChatsTitle"))->text(),
             QStringLiteral("Conversations"));
    QVERIFY(NoChats(r).isVisible());
    QCOMPARE(NoChats(r).text(), QStringLiteral("No chats yet"));
    QVERIFY(!ChatList(r).isVisible());
    QCOMPARE(ChatList(r).model()->rowCount(), 0);
}

void WindowMessengerTest::ChatListShowsTheStoreNewestFirst() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.store.chats.rows = StubChats();
    OpenMessenger(r);
    QVERIFY(ChatList(r).isVisible());
    QVERIFY(!NoChats(r).isVisible());
    QCOMPARE(ChatNames(r), StubNames());
    QCOMPARE(ChatList(r).model()->index(0, 0).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Erin"));
    constexpr int kSmallestWidth = 1024;
    constexpr int kSmallestHeight = 768;
    r.window.resize(kSmallestWidth, kSmallestHeight);
    QApplication::processEvents();
    const QModelIndex last = ChatList(r).model()->index(ChatList(r).model()->rowCount() - 1, 0);
    QVERIFY(ChatList(r).viewport()->rect().contains(ChatList(r).visualRect(last)));
    QVERIFY(!ChatList(r).viewport()->grab().isNull());
}

void WindowMessengerTest::ChatListFollowsTheStore() {
    NotesWindow r;
    QVERIFY(Activate(r));
    OpenMessenger(r);
    r.core.store.chats.rows = StubChats();
    r.window.FollowChats();
    QCOMPARE(ChatNames(r), StubNames());
    QVERIFY(ChatList(r).isVisible());
    QList<em::ChatEntry>& rows = r.core.store.chats.rows;
    for (em::ChatEntry& chat : rows) {
        if (chat.chatId == QStringLiteral("g-7d2e44b0a1")) {
            chat.lastActivityAt = QDateTime::currentSecsSinceEpoch() + 1;
        }
    }
    rows.removeIf([](const em::ChatEntry& chat) { return chat.chatId == QStringLiteral("c-alice"); });
    r.window.FollowChats();
    QStringList names = StubNames();
    names.removeOne(QStringLiteral("Alice"));
    names.move(names.indexOf(QStringLiteral("g-7d2e44")), 0);
    QCOMPARE(ChatNames(r), names);
    rows.clear();
    r.window.FollowChats();
    QCOMPARE(ChatList(r).model()->rowCount(), 0);
    QVERIFY(NoChats(r).isVisible());
    QVERIFY(!ChatList(r).isVisible());
}

void WindowMessengerTest::OpenChatKeepsItsMark() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto marked = [&r] {
        QStringList names;
        for (const QModelIndex& index : ChatList(r).selectionModel()->selectedRows()) {
            names.append(index.data(Qt::DisplayRole).toString());
        }
        return names;
    };
    QCOMPARE(marked(), QStringList{kStubChatName});
    const QAbstractItemModel* model = ChatList(r).model();
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy moves(model, &QAbstractItemModel::rowsMoved);
    PushHaoma(r, haoma::wire::kChatActivityChanged,
              {{QStringLiteral("chat_id"), QStringLiteral("g-7d2e44b0a1")},
               {QStringLiteral("last_activity_at"), QDateTime::currentSecsSinceEpoch() + 1}});
    QCOMPARE(ChatNames(r).first(), QStringLiteral("g-7d2e44"));
    QCOMPARE(marked(), QStringList{kStubChatName});
    QCOMPARE(resets.size(), 0);
    QCOMPARE(moves.size(), 1);
    const QPoint first = ChatList(r).visualRect(ChatList(r).model()->index(0, 0)).center();
    const QPoint second = ChatList(r).visualRect(ChatList(r).model()->index(1, 0)).center();
    QTest::mousePress(ChatList(r).viewport(), Qt::LeftButton, Qt::NoModifier, first);
    QTest::mouseMove(ChatList(r).viewport(), second);
    QTest::mouseRelease(ChatList(r).viewport(), Qt::LeftButton, Qt::NoModifier, second);
    QCOMPARE(marked(), QStringList{kStubChatName});
    DeleteChat(r, kStubChatId);
    QVERIFY(marked().isEmpty());
    QCOMPARE(resets.size(), 0);
}

void WindowMessengerTest::ClickOpensTheChatThroughTheDispatcher() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto selects = [&r] {
        QStringList chats;
        for (const Sent& action : r.sent) {
            if (action.name == nr::Word(em::person_actions::kSelectChat)) {
                chats.append(action.args.value(QStringLiteral("chat_id")).toString());
            }
        }
        return chats;
    };
    QCOMPARE(selects(), QStringList{kStubChatId});
    QCOMPARE(r.core.store.timeline.openChat, kStubChatId);
    r.window.findChild<em::MessengerPage*>()->OpenChat(QStringLiteral("c-none"));
    QCOMPARE(r.core.store.timeline.openChat, kStubChatId);
    QCOMPARE(selects().size(), 2);
}

void WindowMessengerTest::ChatRowNameTakesTheCallFirst() {
    using em::theme::Role;
    using Delegate = em::ChatRowDelegate;
    QCOMPARE(Delegate::NameRole(Chat("available", 3), {.inCall = true}), Role::CCallRed);
    QCOMPARE(Delegate::NameRole(Chat("", 2), {.inCall = true}), Role::CCallRed);
    QCOMPARE(Delegate::NameRole(Chat("available", 3), {.inCall = false}), Role::CPresenceAvailable);
    QCOMPARE(Delegate::NameRole(Chat("away", 0), {.inCall = false}), Role::CPresenceAway);
    QCOMPARE(Delegate::NameRole(Chat("busy", 1), {.inCall = false}), Role::CPresenceBusy);
    QCOMPARE(Delegate::NameRole(Chat("", 1), {.inCall = false}), Role::FgUnread);
    QCOMPARE(Delegate::NameRole(Chat("dnd", 1), {.inCall = false}), Role::FgUnread);
    QCOMPARE(Delegate::NameRole(Chat("", 0), {.inCall = false}), Role::FgPrimary);
    QCOMPARE(Delegate::NameRole(Chat("busy", 2, em::ChatKind::Group), {.inCall = false}), Role::FgUnread);
    QCOMPARE(Delegate::NameRole(Chat("away", 0, em::ChatKind::Group), {.inCall = false}), Role::FgPrimary);
}

void WindowMessengerTest::ChatRowsFollowTheTheme() {
    NotesWindow r;
    QVERIFY(Activate(r));
    em::ChatEntry chat = Chat("available", 4);
    chat.chatId = QStringLiteral("c1");
    chat.label = QStringLiteral("Al");
    r.core.store.chats.rows = {chat};
    OpenMessenger(r);
    const auto badgeDrawn = [&r](const QString& id) {
        constexpr int kStep = 2;
        const QImage image = ChatList(r).viewport()->grab().toImage();
        const QRect row = ChatList(r).visualRect(ChatList(r).model()->index(0, 0));
        const QColor fill = em::theme::Color(em::theme::FindTheme(id), em::theme::Role::BgUnreadCount);
        const auto near = [&fill](const QColor& c) {
            return std::abs(c.red() - fill.red()) <= kStep && std::abs(c.green() - fill.green()) <= kStep &&
                   std::abs(c.blue() - fill.blue()) <= kStep;
        };
        for (int y = row.top(); y <= row.bottom(); ++y) {
            for (int x = row.right() - (row.width() / 4); x <= row.right(); ++x) {
                if (near(image.pixelColor(x, y))) {
                    return true;
                }
            }
        }
        return false;
    };
    QVERIFY(PickTheme(r, QStringLiteral("light_grey")));
    QVERIFY(badgeDrawn(QStringLiteral("light_grey")));
    QVERIFY(!badgeDrawn(QStringLiteral("gruvbox")));
    QVERIFY(PickTheme(r, QStringLiteral("gruvbox")));
    QVERIFY(badgeDrawn(QStringLiteral("gruvbox")));
    QVERIFY(!badgeDrawn(QStringLiteral("light_grey")));
}

void WindowMessengerTest::ChatRowTimesAreDrawnEachMinute() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.store.chats.rows = StubChats();
    OpenMessenger(r);
    auto* clock = Messenger(r)->findChild<QTimer*>(QStringLiteral("messengerClock"));
    QVERIFY(clock != nullptr);
    QVERIFY(clock->isActive());
    QCOMPARE(clock->intervalAsDuration(), std::chrono::milliseconds(em::MessengerPage::kClockTick));
    constexpr int kWaitMs = 200;
    QTest::qWait(kWaitMs);
    PaintCount paints;
    ChatList(r).viewport()->installEventFilter(&paints);
    QTest::qWait(kWaitMs);
    QCOMPARE(paints.Count(), 0);
    clock->setInterval(std::chrono::milliseconds(1));
    QTest::qWait(kWaitMs);
    QVERIFY(paints.Count() > 0);
}

namespace {
const Area kArea{&MakeArea<WindowMessengerTest>};
}  

}  

#include "window_messenger_test.moc"
