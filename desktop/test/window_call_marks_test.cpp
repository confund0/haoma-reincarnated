
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QImage>
#include <QJsonObject>
#include <QMenu>
#include <QLabel>
#include <QListView>
#include <QLoggingCategory>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <algorithm>
#include <cstdlib>

#include "src/core/chat_list.h"
#include "src/core/events_map.h"
#include "src/ui/messenger/call_popups.h"
#include "src/ui/messenger/chat_list.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowCallMarksTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void CallMarksTheChatAndContactRows();
    void ContactsOpenedDuringACallShowTheMark();
    void ContactRowNameTakesTheCallFirst();
    void StatsSampleChangesNoRow();
    void HeaderChipForACallElsewhere();
    void PhoneFollowsTheCallState();
    void PhoneClickStartsOrEnds();
    void PhonePopupPickDroppedOnceACallCame();
    void PhoneMenuStartOrEnd();
    void RowClickAwayFromThePhoneLeavesTheCall();
    void PhoneDrawsTheCallColour();
    void PhoneShowsACameraForVideo();
    void PhoneClickOnARingOpensTheChatOnly();
    void PhoneMenuAnswersOrDeclinesARing();
    void PhoneMenuSilencesARing();
    void ChatMenuNewTorCircuit();
    void RingIsNewOnlyForANewCall();
    void RingAlertOnlyForANewRingInTheBackground();
};

namespace {

em::ChatListModel* ChatModel(NotesWindow& r) {
    return qobject_cast<em::ChatListModel*>(r.window.findChild<QListView*>(QStringLiteral("messengerChats"))->model());
}

em::ContactListModel* ContactModel(NotesWindow& r) {
    auto* list = r.window.findChild<QListView*>(QStringLiteral("contactsList"));
    return list == nullptr ? nullptr : qobject_cast<em::ContactListModel*>(list->model());
}

void ShowContacts(NotesWindow& r) {
    r.window.findChild<QToolButton*>(QStringLiteral("messengerContactsButton"))->click();
    QApplication::processEvents();
}

int ChatRow(const em::ChatListModel* model, const QString& chatId) {
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).chatId == chatId) {
            return row;
        }
    }
    return -1;
}

int ContactRow(const em::ContactListModel* model, const QString& peerId) {
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).id == peerId) {
            return row;
        }
    }
    return -1;
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

QListView* ChatList(NotesWindow& r) { return r.window.findChild<QListView*>(QStringLiteral("messengerChats")); }

QRect PhoneOf(NotesWindow& r, const QString& chatId) {
    em::ChatListModel* model = ChatModel(r);
    const int row = ChatRow(model, chatId);
    if (row < 0) {
        return {};
    }
    QListView* list = ChatList(r);
    return em::ChatRowDelegate::PhoneBox(list->visualRect(model->index(row)), list->font(), model->At(row));
}

void ClickPhone(NotesWindow& r, const QString& chatId) {
    QTest::mouseClick(ChatList(r)->viewport(), Qt::LeftButton, {}, PhoneOf(r, chatId).center());
    QApplication::processEvents();
}

void RightClickPhone(NotesWindow& r, const QString& chatId) {
    QWidget* viewport = ChatList(r)->viewport();
    const QPoint at = PhoneOf(r, chatId).center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at));
    QApplication::sendEvent(viewport, &event);
}

QPushButton* ElsewhereChip(NotesWindow& r) {
    return r.window.findChild<QPushButton*>(QStringLiteral("messengerCallElsewhere"));
}

void PushSample(NotesWindow& r, const QString& callId) {
    constexpr int kFramesOut = 100;
    PushHaoma(r, haoma::wire::kCallStreamEvent,
              {{QStringLiteral("call_id"), callId},
               {QStringLiteral("side"), QStringLiteral("mic")},
               {QStringLiteral("type"), QStringLiteral("stats")},
               {QStringLiteral("frames_in"), 0},
               {QStringLiteral("frames_out"), kFramesOut}});
    QApplication::processEvents();
}

struct MessengerLog {
    MessengerLog() : previous(Begin()) {}
    MessengerLog(const MessengerLog&) = delete;
    MessengerLog& operator=(const MessengerLog&) = delete;
    MessengerLog(MessengerLog&&) = delete;
    MessengerLog& operator=(MessengerLog&&) = delete;
    ~MessengerLog() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Begin() {
        ClearWindowLines();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.messenger.debug=true"));
        return KeepAndForwardWindowLines();
    }

    [[nodiscard]] static qsizetype Alerts() {
        const QStringList lines = WindowLinesNow();
        return std::ranges::count_if(lines, [](const QString& line) { return line.startsWith(u"ring alert"); });
    }

    QtMessageHandler previous = nullptr;
};

}  

void WindowCallMarksTest::CallMarksTheChatAndContactRows() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    ShowContacts(r);
    em::ChatListModel* chats = ChatModel(r);
    em::ContactListModel* contacts = ContactModel(r);
    QVERIFY(chats != nullptr && contacts != nullptr);
    const int bobChat = ChatRow(chats, QStringLiteral("c-bob"));
    const int bobContact = ContactRow(contacts, QStringLiteral("p-bob"));
    const int aliceChat = ChatRow(chats, QStringLiteral("c-alice"));
    QVERIFY(bobChat >= 0 && bobContact >= 0 && aliceChat >= 0);
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(!chats->InCall(bobChat));
    QVERIFY(!contacts->InCall(bobContact));
    QSignalSpy chatChanged(chats, &QAbstractItemModel::dataChanged);
    QSignalSpy contactChanged(contacts, &QAbstractItemModel::dataChanged);
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "accepted"});
    QVERIFY(chats->InCall(bobChat));
    QVERIFY(contacts->InCall(bobContact));
    QVERIFY(!chats->InCall(aliceChat));
    QCOMPARE(chatChanged.size(), 1);
    QCOMPARE(chatChanged.first().first().value<QModelIndex>().row(), bobChat);
    QCOMPARE(contactChanged.size(), 1);
    QCOMPARE(contactChanged.first().first().value<QModelIndex>().row(), bobContact);
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ended"});
    QVERIFY(!chats->InCall(bobChat));
    QVERIFY(!contacts->InCall(bobContact));
}

void WindowCallMarksTest::ContactsOpenedDuringACallShowTheMark() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "accepted"});
    QVERIFY(ContactModel(r) == nullptr);
    ShowContacts(r);
    em::ContactListModel* contacts = ContactModel(r);
    QVERIFY(contacts != nullptr);
    const int bobContact = ContactRow(contacts, QStringLiteral("p-bob"));
    QVERIFY(bobContact >= 0);
    QVERIFY(contacts->InCall(bobContact));
}

void WindowCallMarksTest::ContactRowNameTakesTheCallFirst() {
    using em::theme::Role;
    using Delegate = em::ContactRowDelegate;
    const em::PeerEntry alice = StubPeers().first();
    QCOMPARE(Delegate::NameRole(alice, {.fresh = true, .inCall = true}), Role::CCallRed);
    QCOMPARE(Delegate::NameRole(alice, {.fresh = false, .inCall = true}), Role::CCallRed);
    QCOMPARE(Delegate::NameRole(alice, {.fresh = true, .inCall = false}), Role::FgFresh);
    QVERIFY(Delegate::NameRole(alice, {.fresh = false, .inCall = false}) != Role::CCallRed);
}

void WindowCallMarksTest::StatsSampleChangesNoRow() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    ShowContacts(r);
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "accepted"});
    QSignalSpy chatChanged(ChatModel(r), &QAbstractItemModel::dataChanged);
    QSignalSpy contactChanged(ContactModel(r), &QAbstractItemModel::dataChanged);
    PushSample(r, QStringLiteral("k-1"));
    QVERIFY(r.core.store.calls.streams.value(QStringLiteral("k-1")).mic.has_value());
    QCOMPARE(chatChanged.size(), 0);
    QCOMPARE(contactChanged.size(), 0);
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "accepted"});
    QCOMPARE(chatChanged.size(), 0);
    QCOMPARE(contactChanged.size(), 0);
}

void WindowCallMarksTest::HeaderChipForACallElsewhere() {
    constexpr int kFocusWaitMs = 2000;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    QPushButton* chip = ElsewhereChip(r);
    QVERIFY(chip != nullptr);
    QVERIFY(!chip->isVisible());
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    QVERIFY(!chip->isVisible());
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(chip->isVisible());
    QCOMPARE(chip->toolTip(), QStringLiteral("Call in another chat"));
    const auto bob =
        std::ranges::find(r.core.store.chats.rows, QStringLiteral("c-bob"), &haoma::desktop::ChatEntry::chatId);
    QVERIFY(bob != r.core.store.chats.rows.cend());
    QCOMPARE(chip->text(), QStringLiteral("☎  Call with %1").arg(haoma::desktop::chatlist::Label(*bob)));
    auto* pill = r.window.findChild<QWidget*>(QStringLiteral("messengerCallPill"));
    auto* callButton = r.window.findChild<QWidget*>(QStringLiteral("messengerChatCallButton"));
    QVERIFY(pill != nullptr && callButton != nullptr && pill->isVisible());
    QVERIFY(chip->x() > pill->x() + pill->width());
    QVERIFY(chip->x() + chip->width() < callButton->x());
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "ended"});
    QVERIFY(chip->isVisible());
    QVERIFY(chip->x() + chip->width() < callButton->x() - chip->width());
    auto* box = r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    auto* chatList = r.window.findChild<QListView*>(QStringLiteral("messengerChats"));
    QVERIFY(box != nullptr && chatList != nullptr);
    chatList->setFocus();
    QVERIFY(QTest::qWaitFor([chatList] { return chatList->hasFocus(); }, kFocusWaitMs));
    const qsizetype before = r.sent.size();
    QTest::mouseClick(chip, Qt::LeftButton, {}, chip->rect().center());
    QApplication::processEvents();
    const auto select =
        std::ranges::find(r.sent.cbegin() + before, r.sent.cend(), QStringLiteral("select_chat"), &Sent::name);
    QVERIFY(select != r.sent.cend());
    QCOMPARE(select->args.value(QStringLiteral("chat_id")).toString(), QStringLiteral("c-bob"));
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([box] { return box->hasFocus(); }, kFocusWaitMs));
    const QModelIndexList marked = chatList->selectionModel()->selectedRows();
    QCOMPARE(marked.size(), 1);
    QCOMPARE(marked.first().row(), ChatRow(ChatModel(r), QStringLiteral("c-bob")));
    QVERIFY(!chip->isVisible());
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ended"});
    QVERIFY(!chip->isVisible());
}

void WindowCallMarksTest::PhoneFollowsTheCallState() {
    using em::calls::CallMark;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::ChatListModel* chats = ChatModel(r);
    const int bob = ChatRow(chats, QStringLiteral("c-bob"));
    QVERIFY(bob >= 0);
    QVERIFY(chats->Call(bob) == nullptr);
    QVERIFY(PhoneOf(r, QStringLiteral("c-bob")).isValid());
    QVERIFY(!PhoneOf(r, QStringLiteral("c-club")).isValid());
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "offered", false, now});
    QCOMPARE(chats->Call(bob)->mark, CallMark::RingingOut);
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ringing", false, now + 1});
    QCOMPARE(chats->Call(bob)->mark, CallMark::RingingIn);
    QCOMPARE(chats->Call(bob)->callId, QStringLiteral("k-2"));
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "accepted", false, now});
    QCOMPARE(chats->Call(bob)->mark, CallMark::Accepted);
    QCOMPARE(chats->Call(bob)->callId, QStringLiteral("k-2"));
    QVERIFY(chats->InCall(bob));
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "ended"});
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ended"});
    QVERIFY(chats->Call(bob) == nullptr);
}

void WindowCallMarksTest::PhoneClickStartsOrEnds() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    ClickPhone(r, QStringLiteral("c-bob"));
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("c-bob"));
    auto* popup = r.window.findChild<em::StartCallPopup*>();
    QVERIFY(popup != nullptr && popup->isVisible());
    emit popup->Picked(QStringLiteral("c-bob"), false);
    const Sent* call = LastSent(r, em::person_actions::kCall);
    QVERIFY(call != nullptr);
    QCOMPARE(call->args, QJsonObject({{QStringLiteral("chat_id"), QStringLiteral("c-bob")},
                                      {QStringLiteral("video"), false}}));
    popup->close();
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "accepted"});
    ClickPhone(r, QStringLiteral("c-bob"));
    const Sent* end = LastSent(r, em::person_actions::kHangUp);
    QVERIFY(end != nullptr);
    QCOMPARE(end->args, QJsonObject({{QStringLiteral("call_id"), QStringLiteral("k-1")}}));
}

void WindowCallMarksTest::PhonePopupPickDroppedOnceACallCame() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    ClickPhone(r, QStringLiteral("c-bob"));
    auto* popup = r.window.findChild<em::StartCallPopup*>();
    QVERIFY(popup != nullptr);
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    emit popup->Picked(QStringLiteral("c-bob"), false);
    QVERIFY(LastSent(r, em::person_actions::kCall) == nullptr);
    popup->close();
}

void WindowCallMarksTest::PhoneMenuStartOrEnd() {
    constexpr int kWaitMs = 2000;
    const QString phoneMenu = QStringLiteral("messengerPhoneMenu");
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    RightClickPhone(r, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
    QVERIFY(Item(ShownMenu(phoneMenu), QStringLiteral("Start call")) != nullptr);
    QVERIFY(Item(ShownMenu(phoneMenu), QStringLiteral("End call")) == nullptr);
    QVERIFY(ShownMenu() == nullptr);
    ShownMenu(phoneMenu)->close();
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "accepted"});
    RightClickPhone(r, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
    QAction* end = Item(ShownMenu(phoneMenu), QStringLiteral("End call"));
    QVERIFY(end != nullptr);
    end->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kHangUp)->args,
             QJsonObject({{QStringLiteral("call_id"), QStringLiteral("k-1")}}));
    ShownMenu(phoneMenu)->close();
    const qsizetype before = r.sent.size();
    RightClickPhone(r, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
    QAction* late = Item(ShownMenu(phoneMenu), QStringLiteral("End call"));
    QVERIFY(late != nullptr);
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "ended"});
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ringing"});
    late->trigger();
    QCOMPARE(r.sent.size(), before);
    QVERIFY(r.window.findChild<em::StartCallPopup*>() == nullptr);
    ShownMenu(phoneMenu)->close();
}

void WindowCallMarksTest::RowClickAwayFromThePhoneLeavesTheCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "out", "accepted"});
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("c-bob"));
    QWidget* viewport = ChatList(r)->viewport();
    const QRect phone = PhoneOf(r, QStringLiteral("c-bob"));
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(phone.left() - (phone.width() * 4), phone.center().y()));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, phone.center());
    QApplication::processEvents();
    QVERIFY(LastSent(r, em::person_actions::kHangUp) == nullptr);
    QVERIFY(r.window.findChild<em::StartCallPopup*>() == nullptr);
}

void WindowCallMarksTest::PhoneDrawsTheCallColour() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto drawn = [&r](em::theme::Role role) {
        constexpr int kStep = 2;
        const QColor want = em::theme::Color(em::theme::DefaultTheme(), role);
        const QImage image = ChatList(r)->viewport()->grab().toImage();
        const QRect phone = PhoneOf(r, QStringLiteral("c-bob"));
        for (int y = phone.top(); y <= phone.bottom(); ++y) {
            for (int x = phone.left(); x <= phone.right(); ++x) {
                const QColor got = image.pixelColor(x, y);
                if (std::abs(got.red() - want.red()) <= kStep && std::abs(got.green() - want.green()) <= kStep &&
                    std::abs(got.blue() - want.blue()) <= kStep) {
                    return true;
                }
            }
        }
        return false;
    };
    QVERIFY(!drawn(em::theme::Role::FgUnread));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(drawn(em::theme::Role::FgUnread));
    QVERIFY(!drawn(em::theme::Role::CCallRed));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "accepted"});
    QVERIFY(drawn(em::theme::Role::CCallRed));
    QVERIFY(!drawn(em::theme::Role::FgUnread));
}

void WindowCallMarksTest::PhoneShowsACameraForVideo() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto phone = [&r] { return ChatList(r)->viewport()->grab().toImage().copy(PhoneOf(r, QStringLiteral("c-bob"))); };
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "accepted"});
    const QImage audio = phone();
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ended"});
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "accepted", true});
    QVERIFY(phone() != audio);
    QVERIFY(ChatModel(r)->Call(ChatRow(ChatModel(r), QStringLiteral("c-bob")))->video);
}

void WindowCallMarksTest::PhoneClickOnARingOpensTheChatOnly() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    const qsizetype calls = r.Count(em::person_actions::kHangUp) + r.Count(em::person_actions::kAnswer) +
                            r.Count(em::person_actions::kDecline);
    ClickPhone(r, QStringLiteral("c-bob"));
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("c-bob"));
    QCOMPARE(r.Count(em::person_actions::kHangUp) + r.Count(em::person_actions::kAnswer) +
                 r.Count(em::person_actions::kDecline),
             calls);
    QVERIFY(r.window.findChild<em::StartCallPopup*>() == nullptr);
}

void WindowCallMarksTest::PhoneMenuAnswersOrDeclinesARing() {
    constexpr int kWaitMs = 2000;
    const QString phoneMenu = QStringLiteral("messengerPhoneMenu");
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    for (const char* pick : {"Answer", "Decline"}) {
        RightClickPhone(r, QStringLiteral("c-bob"));
        QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
        QVERIFY(Item(ShownMenu(phoneMenu), QStringLiteral("End call")) == nullptr);
        QAction* item = Item(ShownMenu(phoneMenu), QString::fromLatin1(pick));
        QVERIFY(item != nullptr);
        item->trigger();
        ShownMenu(phoneMenu)->close();
        QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) == nullptr; }, kWaitMs));
    }
    QCOMPARE(LastSent(r, em::person_actions::kAnswer)->args,
             QJsonObject({{QStringLiteral("call_id"), QStringLiteral("k-1")}}));
    QCOMPARE(LastSent(r, em::person_actions::kDecline)->args,
             QJsonObject({{QStringLiteral("call_id"), QStringLiteral("k-1")}}));
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ringing"});
    RightClickPhone(r, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
    QAction* late = Item(ShownMenu(phoneMenu), QStringLiteral("Decline"));
    QVERIFY(late != nullptr);
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "accepted"});
    const qsizetype before = r.sent.size();
    late->trigger();
    QCOMPARE(r.sent.size(), before);
    ShownMenu(phoneMenu)->close();
}

void WindowCallMarksTest::PhoneMenuSilencesARing() {
    constexpr int kWaitMs = 2000;
    const QString phoneMenu = QStringLiteral("messengerPhoneMenu");
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    RightClickPhone(r, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
    const QList<QAction*> items = ShownMenu(phoneMenu)->actions();
    QCOMPARE(items.size(), 3);
    QCOMPARE(items.last()->text(), QStringLiteral("Silence"));
    items.last()->trigger();
    ShownMenu(phoneMenu)->close();
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) == nullptr; }, kWaitMs));
    QCOMPARE(LastSent(r, em::person_actions::kSilence)->args,
             QJsonObject({{QStringLiteral("call_id"), QStringLiteral("k-1")}}));
    QVERIFY(r.core.store.calls.silenced.contains(QStringLiteral("k-1")));
    RightClickPhone(r, QStringLiteral("c-bob"));
    QVERIFY(QTest::qWaitFor([&phoneMenu] { return ShownMenu(phoneMenu) != nullptr; }, kWaitMs));
    QVERIFY(Item(ShownMenu(phoneMenu), QStringLiteral("Silence")) == nullptr);
    QVERIFY(Item(ShownMenu(phoneMenu), QStringLiteral("Answer")) != nullptr);
    QVERIFY(Item(ShownMenu(phoneMenu), QStringLiteral("Decline")) != nullptr);
    ShownMenu(phoneMenu)->close();
}

void WindowCallMarksTest::ChatMenuNewTorCircuit() {
    constexpr int kWaitMs = 2000;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Welcome(r);
    QVERIFY(RightClickRow(r, QStringLiteral("Book club")));
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QVERIFY(Item(ShownMenu(), QStringLiteral("New Tor circuit")) == nullptr);
    ShownMenu()->close();
    QVERIFY(RightClickRow(r, QStringLiteral("Bob")));
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QAction* circuit = Item(ShownMenu(), QStringLiteral("New Tor circuit"));
    QVERIFY(circuit != nullptr);
    circuit->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kNewTorCircuit)->args,
             QJsonObject({{QStringLiteral("chat_id"), QStringLiteral("c-bob")}}));
    const QList<QJsonObject> frames = HaomaFrames(r, haoma::wire::kNewCircuitForPeer);
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames.first().value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("peer_id"), QStringLiteral("p-bob")}}));
    ShownMenu()->close();
}

void WindowCallMarksTest::RingIsNewOnlyForANewCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::RingPopup* ring = r.window.findChild<em::RingPopup*>();
    QVERIFY(ring->Ring(QStringLiteral("k-1"), false, QStringLiteral("bob"), false));
    QVERIFY(!ring->Ring(QStringLiteral("k-1"), false, QStringLiteral("bob"), false));
    QVERIFY(!ring->Ring(QStringLiteral("k-1"), false, QStringLiteral("Bobby"), false));
    QVERIFY(!ring->Ring(QStringLiteral("k-1"), false, QStringLiteral("Bobby"), true));
    QVERIFY(ring->Ring(QStringLiteral("k-2"), true, QStringLiteral("Bobby"), true));
}

void WindowCallMarksTest::RingAlertOnlyForANewRingInTheBackground() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const MessengerLog log;
    QWidget other;
    other.show();
    other.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QVERIFY(!r.window.isActiveWindow());
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QCOMPARE(MessengerLog::Alerts(), 1);
    for (em::PeerEntry& peer : r.core.store.contacts.rows) {
        if (peer.id == QStringLiteral("p-bob")) {
            peer.nick = QStringLiteral("robert");
            peer.label = QStringLiteral("Robert");
        }
    }
    r.window.FollowChats();
    QApplication::processEvents();
    QVERIFY(r.window.findChild<QLabel*>(QStringLiteral("messengerRingFrom"))->text().contains(u"Robert"));
    QCOMPARE(MessengerLog::Alerts(), 1);
    PushCall(r, {"k-2", "c-alice", "p-alice", "out", "offered"});
    QCOMPARE(MessengerLog::Alerts(), 1);
    other.hide();
    QVERIFY(Activate(r));
    PushCall(r, {"k-3", "c-dave", "p-dave", "in", "ringing", false, QDateTime::currentSecsSinceEpoch() + 1});
    QCOMPARE(r.window.findChild<em::RingPopup*>()->CallId(), QStringLiteral("k-3"));
    QCOMPARE(MessengerLog::Alerts(), 1);
}

namespace {
const Area kArea{&MakeArea<WindowCallMarksTest>};
}  

}  

#include "window_call_marks_test.moc"
