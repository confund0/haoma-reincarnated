
#include <QAbstractButton>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QToolButton>

#include "src/core/inherited.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/linked_device_part.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/section_tabs.h"
#include "test/window_contacts_rig.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowLinkedTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void PartShowsOnceLinked();
    void OnlyThePartSaysNoPairedContacts();
    void RowsShowPairPairAnywayOrNone();
    void PairSendsAndTheRowFollowsTheRun();
    void PairOnAStandingInvitationAsksFirst();
    void RowClickShowsTheDetails();
    void LongLinesWrap();
    void PairAllAsksWithTheCount();
    void FailedReadShowsReadAgain();
    void SyncSendsAndItsWordsShowInTheStatusBar();
};

namespace {

template <typename T>
T* In(NotesWindow& r, const char* name) {
    return r.window.findChild<T*>(QLatin1StringView(name));
}

em::ContactsTab* Contacts(NotesWindow& r) { return r.window.findChild<em::ContactsTab*>(); }

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

QJsonObject FingerprintArgs(const QString& fingerprint) { return {{QStringLiteral("fingerprint"), fingerprint}}; }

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
    return Contacts(r) != nullptr;
}

bool OpenLinked(NotesWindow& r, ContactsStub& stub) {
    if (!OpenContacts(r)) {
        return false;
    }
    AnswerContacts(r, stub);
    QApplication::processEvents();
    return Contacts(r)->Part()->isVisible();
}

QListView* Rows(NotesWindow& r) { return Contacts(r)->Part()->List(); }

const em::InheritedListModel* Model(NotesWindow& r) {
    return qobject_cast<const em::InheritedListModel*>(Rows(r)->model());
}

QModelIndex RowOf(NotesWindow& r, const QString& fingerprint) {
    const em::InheritedListModel* model = Model(r);
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).contact.fingerprint == fingerprint) {
            return model->index(row);
        }
    }
    return {};
}

void ClickRow(NotesWindow& r, const QString& fingerprint, bool onPair) {
    QListView* list = Rows(r);
    const QModelIndex index = RowOf(r, fingerprint);
    const QRect rect = list->visualRect(index);
    const QString word = em::InheritedRowDelegate::PairWord(Model(r)->At(index.row()));
    const QPoint at = onPair ? em::InheritedRowDelegate::PairRect(rect, list->font(), word).center()
                             : QPoint(rect.left() + (rect.width() / 4), rect.top() + (rect.height() / 3));
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
    QApplication::processEvents();
}

QMessageBox* Question(NotesWindow& r) { return r.window.findChild<QMessageBox*>(QStringLiteral("linkedQuestion")); }

QAbstractButton* Button(QMessageBox* box, const QString& text) {
    for (QAbstractButton* button : box->buttons()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

}  

void WindowLinkedTest::PartShowsOnceLinked() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    QVERIFY(!Contacts(r)->Part()->isVisible());
    ContactsStub stub;
    AnswerContacts(r, stub);
    QApplication::processEvents();
    QVERIFY(Contacts(r)->Part()->isVisible());
    QCOMPARE(Model(r)->rowCount(), 4);
    QCOMPARE(In<QLabel>(r, "linkedTitle")->text(), QStringLiteral("LINKED DEVICE"));
    QVERIFY(!In<QLabel>(r, "linkedSynchronized")->isVisible());
    QVERIFY(In<QPushButton>(r, "linkedPairAll")->isVisible());
    QVERIFY(!In<QPushButton>(r, "linkedStop")->isVisible());
    PushHaoma(r, haoma::wire::kInheritedContactsChanged,
              {{QStringLiteral("contacts"), QJsonArray{}}, {QStringLiteral("linked"), false}});
    QVERIFY(!Contacts(r)->Part()->isVisible());
}

void WindowLinkedTest::OnlyThePartSaysNoPairedContacts() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    QVERIFY(!In<QLabel>(r, "contactsNoPaired")->isVisible());
    r.core.store.contacts.rows.removeIf([](const em::PeerEntry& peer) { return !peer.sibling; });
    r.window.FollowChats();
    QVERIFY(In<QLabel>(r, "contactsNoPaired")->isVisible());
    QCOMPARE(In<QLabel>(r, "contactsNoPaired")->text(), QStringLiteral("No paired contacts on this device yet."));
    QVERIFY(!In<QWidget>(r, "contactsEmpty")->isVisible());
    PushHaoma(r, haoma::wire::kInheritedContactsChanged,
              {{QStringLiteral("contacts"), QJsonArray{}}, {QStringLiteral("linked"), true}});
    QVERIFY(In<QLabel>(r, "linkedSynchronized")->isVisible());
    QVERIFY(!In<QPushButton>(r, "linkedPairAll")->isVisible());
}

void WindowLinkedTest::RowsShowPairPairAnywayOrNone() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    const auto word = [&r](const QString& fingerprint) {
        return em::InheritedRowDelegate::PairWord(Model(r)->At(RowOf(r, fingerprint).row()));
    };
    QCOMPARE(word(StubErin()), QStringLiteral("Pair"));
    QCOMPARE(word(StubHana()), QStringLiteral("Pair anyway"));
    QCOMPARE(word(StubIvy()), QString());
    QCOMPARE(Rows(r)->model()->data(RowOf(r, StubGus())).toString(), QStringLiteral("Gus from work"));
}

void WindowLinkedTest::PairSendsAndTheRowFollowsTheRun() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    ClickRow(r, StubErin(), true);
    QCOMPARE(LastSent(r, em::person_actions::kPair)->args, FingerprintArgs(StubErin()));
    QCOMPARE(Model(r)->At(RowOf(r, StubErin()).row()).state, em::PairState::Offering);
    QVERIFY(!em::InheritedRowDelegate::PairOn(Model(r)->At(RowOf(r, StubErin()).row())));
    AnswerContacts(r, stub);
    const em::InheritedListModel::Shown& erin = Model(r)->At(RowOf(r, StubErin()).row());
    QCOMPARE(erin.state, em::PairState::Failed);
    QCOMPARE(erin.details.first(), QString::fromUtf8(em::inherited::kTorSlow));
    ClickRow(r, StubHana(), true);
    QCOMPARE(LastSent(r, em::person_actions::kPairAnyway)->args, FingerprintArgs(StubHana()));
}

void WindowLinkedTest::PairOnAStandingInvitationAsksFirst() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    ClickRow(r, StubGus(), true);
    AnswerContacts(r, stub);
    AnswerContacts(r, stub);
    AnswerContacts(r, stub);
    QCOMPARE(Model(r)->At(RowOf(r, StubGus()).row()).state, em::PairState::Offered);
    const qsizetype pairs = r.sent.size();
    ClickRow(r, StubGus(), true);
    QCOMPARE(r.sent.size(), pairs);
    QMessageBox* box = Question(r);
    QVERIFY(box != nullptr);
    QCOMPARE(box->text(), QStringLiteral("This retires the invitation that stands. Offer a new one?"));
    QAbstractButton* yes = Button(box, QStringLiteral("Offer a new one"));
    QVERIFY(yes != nullptr);
    yes->click();
    QApplication::processEvents();
    QCOMPARE(LastSent(r, em::person_actions::kPair)->args, FingerprintArgs(StubGus()));
}

void WindowLinkedTest::RowClickShowsTheDetails() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    const int shut = Rows(r)->visualRect(RowOf(r, StubGus())).height();
    const qsizetype sent = r.sent.size();
    ClickRow(r, StubGus(), false);
    QVERIFY(Model(r)->At(RowOf(r, StubGus()).row()).open);
    Rows(r)->doItemsLayout();
    QVERIFY(Rows(r)->visualRect(RowOf(r, StubGus())).height() > shut);
    QCOMPARE(r.sent.size(), sent);
    ClickRow(r, StubGus(), false);
    QVERIFY(!Model(r)->At(RowOf(r, StubGus()).row()).open);
}

void WindowLinkedTest::LongLinesWrap() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    em::InheritedPairing& pairing = r.core.store.contacts.inherited;
    const QStringList advice = em::inherited::ExplainOffer(QStringLiteral("no_answer")).Lines();
    pairing.states.insert(StubErin(), em::PairState::Unknown);
    pairing.details.insert(StubErin(), QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
    r.window.FollowChats();
    Rows(r)->doItemsLayout();
    const int shortLines = Rows(r)->visualRect(RowOf(r, StubErin())).height();
    pairing.details.insert(StubErin(), advice);
    r.window.FollowChats();
    Rows(r)->doItemsLayout();
    const int wrapped = Rows(r)->visualRect(RowOf(r, StubErin())).height();
    QVERIFY2(wrapped > shortLines, qPrintable(QStringLiteral("%1 <= %2").arg(wrapped).arg(shortLines)));
}

void WindowLinkedTest::PairAllAsksWithTheCount() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenLinked(r, stub));
    In<QPushButton>(r, "linkedPairAll")->click();
    QApplication::processEvents();
    QMessageBox* box = Question(r);
    QVERIFY(box != nullptr);
    QVERIFY(box->text().startsWith(QStringLiteral("Contacts: 2\n\n")));
    Button(box, QStringLiteral("Pair all"))->click();
    QApplication::processEvents();
    QVERIFY(LastSent(r, em::person_actions::kPairAll) != nullptr);
    QVERIFY(In<QPushButton>(r, "linkedStop")->isVisible());
    In<QPushButton>(r, "linkedStop")->click();
    QVERIFY(LastSent(r, em::person_actions::kStop) != nullptr);
}

void WindowLinkedTest::FailedReadShowsReadAgain() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    const QList<QJsonObject> reads = HaomaFrames(r, haoma::wire::kListInheritedContacts);
    QVERIFY(!reads.isEmpty());
    ReplyHaoma(r, haoma::wire::kError, reads.last().value(QStringLiteral("id")),
               {{QStringLiteral("code"), QStringLiteral("store_read_failed")}});
    QVERIFY(Contacts(r)->Part()->isVisible());
    QCOMPARE(In<QLabel>(r, "linkedFailure")->text(), QStringLiteral("The contacts with no pairing could not be read."));
    QVERIFY(In<QPushButton>(r, "linkedReadAgain")->isVisible());
    In<QPushButton>(r, "linkedReadAgain")->click();
    QVERIFY(LastSent(r, em::person_actions::kReadAgain) != nullptr);
}

void WindowLinkedTest::SyncSendsAndItsWordsShowInTheStatusBar() {
    NotesWindow r;
    ContactsStub stub;
    stub.finishAfterMs = 0;
    QVERIFY(OpenLinked(r, stub));
    auto* sync = In<QToolButton>(r, "linkedSync");
    QCOMPARE(sync->text(), QStringLiteral("SYNC"));
    sync->click();
    QCOMPARE(LastSent(r, em::person_actions::kSync)->args, (QJsonObject{{QStringLiteral("full"), false}}));
    QVERIFY(!sync->isEnabled());
    auto* page = r.window.findChild<em::MessengerPage*>();
    AnswerContacts(r, stub);
    QVERIFY(sync->isEnabled());
    QCOMPARE(page->StatusWords(), QStringLiteral("Sync finished: 3 changes"));
    sync->menu()->actions().first()->trigger();
    QCOMPARE(LastSent(r, em::person_actions::kSync)->args, (QJsonObject{{QStringLiteral("full"), true}}));
    constexpr qint64 kFinishLater = 60000;
    stub.finishAfterMs = kFinishLater;
    AnswerContacts(r, stub);
    QCOMPARE(page->StatusWords(), QStringLiteral("Requested FULL sync"));
}

const Area kArea{&MakeArea<WindowLinkedTest>};

}  

#include "window_linked_test.moc"
