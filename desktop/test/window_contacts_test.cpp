
#include <QAction>
#include <QCheckBox>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>

#include <algorithm>

#include "src/core/contacts.h"
#include "src/ui/messenger/contact_page.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/section_tabs.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowContactsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ListLeavesOutMyOwnDevices();
    void NoContactSaysNoContactsYet();
    void RowClickOpensTheChatAndItsTab();
    void ContactWithNoChatOpensOnEnsuresAnswer();
    void RetiredRowOpensNoChat();
    void EnterOpensTheChat();
    void EditOpensThePageAndBackReturns();
    void MenuOffersOpenChatAndEdit();
    void PageShowsTheContact();
    void AliasSavesAndFollowsTheRow();
    void VerifiedSendsAndARefusalTakesItBack();
    void RisksBoxGatesUnpairAndDelete();
    void RetiredPageTakesNoEdit();
    void ContactGoneTakesThePageBack();
    void SecondPairingShowsThePersonsChat();
};

namespace {

constexpr int kWaitMs = 2000;
QString Alice() { return QStringLiteral("p-alice"); }
QString Bob() { return QStringLiteral("p-bob"); }
QString Dave() { return QStringLiteral("p-dave"); }
QString Frank() { return QStringLiteral("p-frank"); }
QString Hex() { return QStringLiteral("05a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90"); }

template <typename T>
T* In(NotesWindow& r, const char* name) {
    return r.window.findChild<T*>(QLatin1StringView(name));
}

em::ContactsTab* Contacts(NotesWindow& r) { return r.window.findChild<em::ContactsTab*>(); }
em::SectionTabs& Tabs(NotesWindow& r) { return *r.window.findChild<em::SectionTabs*>(); }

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

QJsonObject PeerArgs(const QString& peerId) { return {{QStringLiteral("peer_id"), peerId}}; }

bool OpenContacts(NotesWindow& r) {
    r.window.resize(kMessengerWidth, kMessengerHeight);
    FillStubs(r);
    if (!Activate(r)) {
        return false;
    }
    OpenMessenger(r);
    Welcome(r);
    In<QToolButton>(r, "messengerContactsButton")->click();
    QApplication::processEvents();
    return Contacts(r) != nullptr && Tabs(r).currentWidget() == Contacts(r);
}

QModelIndex RowOf(NotesWindow& r, const QString& peerId) {
    QListView* list = Contacts(r)->List();
    const auto* model = qobject_cast<const em::ContactListModel*>(list->model());
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).id == peerId) {
            return model->index(row);
        }
    }
    return {};
}

void ClickRow(NotesWindow& r, const QString& peerId, bool onEdit) {
    QListView* list = Contacts(r)->List();
    const QRect rect = list->visualRect(RowOf(r, peerId));
    const QPoint at = onEdit ? em::ContactRowDelegate::EditRect(rect, list->font()).center()
                             : QPoint(rect.left() + (rect.width() / 3), rect.center().y());
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
    QApplication::processEvents();
}

struct Asked {
    std::string_view request;
    std::string_view reply;
};

void Answer(NotesWindow& r, const Asked& asked, const QJsonObject& payload) {
    const QList<QJsonObject> frames = HaomaFrames(r, asked.request);
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(asked.reply)},
                            {QStringLiteral("id"), frames.isEmpty() ? QString() : frames.last().value(QStringLiteral("id")).toString()},
                            {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

void Refuse(NotesWindow& r, std::string_view request) {
    Answer(r, {.request = request, .reply = haoma::wire::kError}, {{QStringLiteral("code"), QStringLiteral("internal")}});
}

QJsonObject RowWith(NotesWindow& r, const QString& peerId, const QJsonObject& fields) {
    QJsonObject row;
    for (const em::PeerEntry& peer : r.core.store.contacts.rows) {
        if (peer.id == peerId) {
            row = {{QStringLiteral("id"), peer.id},           {QStringLiteral("nick"), peer.nick},
                   {QStringLiteral("alias"), peer.alias},     {QStringLiteral("label"), peer.label},
                   {QStringLiteral("unreachable"), peer.unreachable},
                   {QStringLiteral("retired_at"), peer.retiredAt}};
        }
    }
    for (auto field = fields.constBegin(); field != fields.constEnd(); ++field) {
        row.insert(field.key(), field.value());
    }
    return row;
}

em::ContactPage* Page(NotesWindow& r) { return Contacts(r)->ShownPage(); }

}  

void WindowContactsTest::ListLeavesOutMyOwnDevices() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    QListView* list = Contacts(r)->List();
    QVERIFY(list->isVisible());
    QCOMPARE(list->model()->rowCount(), 7);
    QVERIFY(!RowOf(r, QStringLiteral("p-laptop")).isValid());
    QCOMPARE(list->model()->index(0, 0).data().toString(), QStringLiteral("Alice"));
    QCOMPARE(RowOf(r, Frank()).data().toString(), QStringLiteral("Frank (retired)"));
    QVERIFY(!In<QWidget>(r, "contactsEmpty")->isVisible());
}

void WindowContactsTest::NoContactSaysNoContactsYet() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    PushHaoma(r, haoma::wire::kPeerDeleted, PeerArgs(Alice()));
    QCOMPARE(Contacts(r)->List()->model()->rowCount(), 6);
    r.core.store.contacts.rows.removeIf([](const em::PeerEntry& peer) { return !peer.sibling; });
    r.window.FollowChats();
    QVERIFY(!Contacts(r)->List()->isVisible());
    QVERIFY(In<QWidget>(r, "contactsEmpty")->isVisible());
    QCOMPARE(In<QLabel>(r, "contactsEmptyTitle")->text(), QStringLiteral("No contacts yet"));
}

void WindowContactsTest::RowClickOpensTheChatAndItsTab() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    ClickRow(r, QStringLiteral("p-carol"), false);
    QCOMPARE(LastSent(r, em::person_actions::kOpenContactChat)->args, PeerArgs(QStringLiteral("p-carol")));
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("c-carol"));
    QCOMPARE(HaomaFrames(r, haoma::wire::kEnsureChat).size(), 0);
    QVERIFY(Tabs(r).currentWidget() != Contacts(r));
    QCOMPARE(Tabs(r).currentIndex(), 0);
    Tabs(r).setCurrentWidget(Contacts(r));
    ClickRow(r, QStringLiteral("p-carol"), false);
    QCOMPARE(Tabs(r).currentIndex(), 0);
}

void WindowContactsTest::ContactWithNoChatOpensOnEnsuresAnswer() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    r.core.store.chats.rows.removeIf([](const em::ChatEntry& chat) { return chat.peerId == QStringLiteral("p-bob"); });
    r.window.FollowChats();
    ClickRow(r, Bob(), false);
    QCOMPARE(HaomaFrames(r, haoma::wire::kEnsureChat).size(), 1);
    QCOMPARE(HaomaFrames(r, haoma::wire::kEnsureChat).last().value(QStringLiteral("payload")).toObject(), PeerArgs(Bob()));
    QVERIFY(Tabs(r).currentWidget() == Contacts(r));
    const QJsonObject chat{{QStringLiteral("chat_id"), QStringLiteral("c-bob")},
                           {QStringLiteral("kind"), QStringLiteral("direct")},
                           {QStringLiteral("peer_id"), Bob()}};
    Answer(r, {.request = haoma::wire::kEnsureChat, .reply = haoma::wire::kChatEnsured},
           {{QStringLiteral("peer"), RowWith(r, Bob(), {{QStringLiteral("nick"), QStringLiteral("bob")}})},
            {QStringLiteral("chat"), chat}});
    QApplication::processEvents();
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("c-bob"));
    QCOMPARE(Tabs(r).currentIndex(), 0);

    r.core.store.chats.rows.removeIf([](const em::ChatEntry& row) { return row.peerId == QStringLiteral("p-dave"); });
    r.window.FollowChats();
    Tabs(r).setCurrentWidget(Contacts(r));
    ClickRow(r, Dave(), false);
    QVERIFY(ClickChat(r, kStubChatName));
    Tabs(r).setCurrentWidget(Contacts(r));
    Answer(r, {.request = haoma::wire::kEnsureChat, .reply = haoma::wire::kChatEnsured},
           {{QStringLiteral("peer"), RowWith(r, Dave(), {{QStringLiteral("nick"), QStringLiteral("dave")}})},
            {QStringLiteral("chat"), QJsonObject{{QStringLiteral("chat_id"), QStringLiteral("c-dave")},
                                                 {QStringLiteral("kind"), QStringLiteral("direct")},
                                                 {QStringLiteral("peer_id"), Dave()}}}});
    QApplication::processEvents();
    QCOMPARE(r.core.store.timeline.openChat, kStubChatId);
    QVERIFY(Tabs(r).currentWidget() == Contacts(r));
}

void WindowContactsTest::RetiredRowOpensNoChat() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    ClickRow(r, Frank(), false);
    QCOMPARE(SentCount(r, em::person_actions::kOpenContactChat), 0);
    QVERIFY(Tabs(r).currentWidget() == Contacts(r));
}

void WindowContactsTest::EnterOpensTheChat() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    QListView* list = Contacts(r)->List();
    list->setFocus();
    list->setCurrentIndex(RowOf(r, QStringLiteral("p-carol")));
    QTest::keyClick(list, Qt::Key_Return);
    QCOMPARE(LastSent(r, em::person_actions::kOpenContactChat)->args, PeerArgs(QStringLiteral("p-carol")));
    QCOMPARE(Tabs(r).currentIndex(), 0);
}

void WindowContactsTest::EditOpensThePageAndBackReturns() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    ClickRow(r, Alice(), true);
    QCOMPARE(SentCount(r, em::person_actions::kOpenContactChat), 0);
    QVERIFY(Page(r) != nullptr);
    QCOMPARE(Page(r)->PeerId(), Alice());
    QCOMPARE(In<QLabel>(r, "contactTitle")->text(), QStringLiteral("Alice"));
    QCOMPARE(LastSent(r, em::person_actions::kOpenContactPage)->args, PeerArgs(Alice()));
    QCOMPARE(HaomaFrames(r, haoma::wire::kGetPeerFingerprint).size(), 1);
    const auto shownPeerIs = [&r](const QString& peerId) {
        return QTest::qWaitFor(
            [&] {
                const Sent* sent = LastSent(r, em::person_actions::kShownPeer);
                return sent != nullptr && sent->args == PeerArgs(peerId);
            },
            kWaitMs);
    };
    QVERIFY(shownPeerIs(Alice()));
    const QList<QJsonObject> probes = HaomaFrames(r, haoma::wire::kPeerSelfProbe);
    QVERIFY(!probes.isEmpty());
    QCOMPARE(probes.last().value(QStringLiteral("payload")).toObject().value(QStringLiteral("peer_id")).toString(),
             Alice());
    QCOMPARE(std::ranges::count_if(r.sent,
                                   [](const Sent& sent) {
                                       return sent.name == nr::Word(em::person_actions::kShownPeer) &&
                                              sent.args == PeerArgs(Alice());
                                   }),
             1);
    Contacts(r)->OpenPage(QStringLiteral("p-carol"));
    QVERIFY(shownPeerIs(QStringLiteral("p-carol")));
    In<QToolButton>(r, "contactBack")->click();
    QVERIFY(Page(r) == nullptr);
    QVERIFY(Contacts(r)->List()->isVisible());
    QVERIFY(shownPeerIs(QString()));
}

void WindowContactsTest::MenuOffersOpenChatAndEdit() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    QListView* list = Contacts(r)->List();
    const auto menuShown = [] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            auto* menu = qobject_cast<QMenu*>(widget);
            if (menu != nullptr && menu->objectName() == QStringLiteral("contactsMenu") && menu->isVisible()) {
                return menu;
            }
        }
        return static_cast<QMenu*>(nullptr);
    };
    const auto rightClick = [&](const QString& peerId) {
        const QPoint at = list->visualRect(RowOf(r, peerId)).center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
        QApplication::sendEvent(list, &event);
        return QTest::qWaitFor([&] { return menuShown() != nullptr; }, kWaitMs);
    };
    QVERIFY(rightClick(Frank()));
    QVERIFY(!Item(menuShown(), QStringLiteral("Open chat"))->isEnabled());
    menuShown()->close();
    QVERIFY(QTest::qWaitFor([&] { return menuShown() == nullptr; }, kWaitMs));
    QVERIFY(rightClick(QStringLiteral("p-carol")));
    Item(menuShown(), QStringLiteral("Edit…"))->trigger();
    QVERIFY(Page(r) != nullptr);
    QCOMPARE(Page(r)->PeerId(), QStringLiteral("p-carol"));
}

void WindowContactsTest::PageShowsTheContact() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    Contacts(r)->OpenPage(Dave());
    QApplication::processEvents();
    QVERIFY(In<QLabel>(r, "contactWarning")->isVisible());
    QCOMPARE(In<QLabel>(r, "contactWarning")->text(), QString::fromUtf8(em::contacts::kUnreachableWarning));
    QVERIFY(In<QWidget>(r, "contactNickSection")->isVisible());
    QCOMPARE(In<QLabel>(r, "contactNick")->text(), QStringLiteral("dave"));
    QCOMPARE(In<QLineEdit>(r, "contactAlias")->text(), QStringLiteral("Dave"));
    QCOMPARE(In<QLabel>(r, "contactPeerId")->text(), Dave());
    QCOMPARE(In<QLabel>(r, "contactFingerprint")->text(), QStringLiteral("(loading…)"));
    QVERIFY(!In<QPushButton>(r, "contactCopyFingerprint")->isVisible());
    Answer(r, {.request = haoma::wire::kGetPeerFingerprint, .reply = haoma::wire::kPeerFingerprint},
           {{QStringLiteral("peer_id"), Dave()}, {QStringLiteral("fingerprint"), Hex()}});
    QCOMPARE(In<QLabel>(r, "contactFingerprint")->text(), em::contacts::Grouped(Hex()));
    QVERIFY(In<QPushButton>(r, "contactCopyFingerprint")->isVisible());
    In<QPushButton>(r, "contactCopyFingerprint")->click();
    QCOMPARE(LastSent(r, em::person_actions::kCopy)->args.value(QStringLiteral("text")).toString(),
             em::contacts::Grouped(Hex()));
    In<QPushButton>(r, "contactCopyPeerId")->click();
    QCOMPARE(LastSent(r, em::person_actions::kCopy)->args.value(QStringLiteral("text")).toString(), Dave());
    Contacts(r)->OpenPage(Bob());
    QVERIFY(!In<QLabel>(r, "contactWarning")->isVisible());
    Contacts(r)->OpenPage(QStringLiteral("k3f9a2c7e15b"));
    QVERIFY(!In<QWidget>(r, "contactNickSection")->isVisible());
    QCOMPARE(In<QLabel>(r, "contactTitle")->text(), QStringLiteral("k3f9a2c7"));
}

void WindowContactsTest::AliasSavesAndFollowsTheRow() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    Contacts(r)->OpenPage(Alice());
    auto* save = In<QPushButton>(r, "contactAliasSave");
    QVERIFY(!save->isEnabled());
    auto* alias = In<QLineEdit>(r, "contactAlias");
    alias->setFocus();
    QTest::keyClicks(alias, QStringLiteral(" B"));
    QVERIFY(save->isEnabled());
    save->click();
    QCOMPARE(LastSent(r, em::person_actions::kSaveAlias)->args,
             QJsonObject({{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("alias"), QStringLiteral("Alice B")}}));
    QCOMPARE(HaomaFrames(r, haoma::wire::kSetAlias).size(), 1);
    Answer(r, {.request = haoma::wire::kSetAlias, .reply = haoma::wire::kAliasUpdated},
           {{QStringLiteral("peer"), RowWith(r, Alice(), {{QStringLiteral("alias"), QStringLiteral("Alice B")}})}});
    QCOMPARE(alias->text(), QStringLiteral("Alice B"));
    QVERIFY(!save->isEnabled());
    QTest::keyClicks(alias, QStringLiteral("!"));
    PushHaoma(r, haoma::wire::kPeerUpdated,
              {{QStringLiteral("peer"), RowWith(r, Alice(), {{QStringLiteral("alias"), QStringLiteral("Ally")}})}});
    QCOMPARE(alias->text(), QStringLiteral("Alice B!"));
    QVERIFY(save->isEnabled());
    In<QPushButton>(r, "contactAliasReset")->click();
    QCOMPARE(alias->text(), QStringLiteral("Ally"));
    PushHaoma(r, haoma::wire::kPeerUpdated,
              {{QStringLiteral("peer"), RowWith(r, Alice(), {{QStringLiteral("alias"), QStringLiteral("Al")}})}});
    QCOMPARE(alias->text(), QStringLiteral("Al"));
    QTest::keyClicks(alias, QStringLiteral("x"));
    QTest::keyClick(alias, Qt::Key_Return);
    Refuse(r, haoma::wire::kSetAlias);
    QVERIFY(In<QLabel>(r, "contactAliasReason")->isVisible());
    QCOMPARE(In<QLabel>(r, "contactAliasReason")->text(), QStringLiteral("Not saved. Try again."));
}

void WindowContactsTest::VerifiedSendsAndARefusalTakesItBack() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    Contacts(r)->OpenPage(Alice());
    auto* verified = In<QCheckBox>(r, "contactVerified");
    QVERIFY(!verified->isChecked());
    verified->click();
    QCOMPARE(LastSent(r, em::person_actions::kVerifyContact)->args,
             QJsonObject({{QStringLiteral("peer_id"), Alice()}, {QStringLiteral("verified"), true}}));
    PushHaoma(r, haoma::wire::kPeerUpdated,
              {{QStringLiteral("peer"), RowWith(r, Alice(), {{QStringLiteral("nick"), QStringLiteral("al")}})}});
    QVERIFY(verified->isChecked());
    Refuse(r, haoma::wire::kSetPeerVerified);
    QVERIFY(!verified->isChecked());
    QVERIFY(In<QLabel>(r, "contactVerifiedReason")->isVisible());
    verified->click();
    Answer(r, {.request = haoma::wire::kSetPeerVerified, .reply = haoma::wire::kPeerVerified},
           {{QStringLiteral("peer"), RowWith(r, Alice(), {{QStringLiteral("verified"), true}})}});
    QVERIFY(verified->isChecked());
    QVERIFY(!In<QLabel>(r, "contactVerifiedReason")->isVisible());
}

void WindowContactsTest::RisksBoxGatesUnpairAndDelete() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    Contacts(r)->OpenPage(Bob());
    auto* unpair = In<QPushButton>(r, "contactUnpair");
    auto* remove = In<QPushButton>(r, "contactDelete");
    QVERIFY(!unpair->isEnabled());
    QVERIFY(!remove->isEnabled());
    In<QCheckBox>(r, "contactRisks")->click();
    QVERIFY(unpair->isEnabled());
    QVERIFY(remove->isEnabled());
    unpair->click();
    QCOMPARE(LastSent(r, em::person_actions::kUnpair)->args, PeerArgs(Bob()));
    QCOMPARE(HaomaFrames(r, haoma::wire::kPeerAction).last().value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("action"), QStringLiteral("retire")}}));
    QVERIFY(Page(r) == nullptr);
    Contacts(r)->OpenPage(Bob());
    QVERIFY(!In<QCheckBox>(r, "contactRisks")->isChecked());
    In<QCheckBox>(r, "contactRisks")->click();
    remove->click();
    QCOMPARE(LastSent(r, em::person_actions::kDeletePeer)->args, PeerArgs(Bob()));
    QVERIFY(Page(r) == nullptr);
}

void WindowContactsTest::RetiredPageTakesNoEdit() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    Contacts(r)->OpenPage(Frank());
    QCOMPARE(In<QLabel>(r, "contactTitle")->text(), QStringLiteral("Frank (retired)"));
    QVERIFY(In<QLineEdit>(r, "contactAlias")->isReadOnly());
    QVERIFY(!In<QPushButton>(r, "contactUnpair")->isVisible());
    In<QCheckBox>(r, "contactRisks")->click();
    QVERIFY(In<QPushButton>(r, "contactDelete")->isEnabled());
    In<QCheckBox>(r, "contactVerified")->click();
    QCOMPARE(LastSent(r, em::person_actions::kVerifyContact)->args,
             QJsonObject({{QStringLiteral("peer_id"), Frank()}, {QStringLiteral("verified"), true}}));
    QCOMPARE(HaomaFrames(r, haoma::wire::kSetPeerVerified).size(), 1);
}

void WindowContactsTest::SecondPairingShowsThePersonsChat() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    em::PeerEntry second = r.core.store.contacts.rows.constFirst();
    second.id = QStringLiteral("p-alice2");
    second.chatId = kStubChatId;
    r.core.store.contacts.rows.append(second);
    r.window.FollowChats();
    ClickRow(r, QStringLiteral("p-alice2"), false);
    QCOMPARE(HaomaFrames(r, haoma::wire::kEnsureChat).size(), 0);
    QCOMPARE(r.core.store.timeline.openChat, kStubChatId);
    QCOMPARE(Tabs(r).currentIndex(), 0);
    Tabs(r).setCurrentWidget(Contacts(r));
    ClickRow(r, QStringLiteral("p-alice2"), false);
    QCOMPARE(Tabs(r).currentIndex(), 0);
}

void WindowContactsTest::ContactGoneTakesThePageBack() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    Contacts(r)->OpenPage(Dave());
    QVERIFY(Page(r) != nullptr);
    PushHaoma(r, haoma::wire::kPeerDeleted, PeerArgs(Dave()));
    QVERIFY(Page(r) == nullptr);
    QVERIFY(!RowOf(r, Dave()).isValid());
}

const Area kArea{&MakeArea<WindowContactsTest>};

}  

#include "window_contacts_test.moc"
