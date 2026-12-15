
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>

#include "src/core/inherited.h"
#include "src/core/invitations.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/invitations_part.h"
#include "src/ui/messenger/linked_device_part.h"
#include "test/window_contacts_rig.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowInvitationsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void SectionShowsAboveTheLinkedDevicePart();
    void AcceptShowsTheWaitThenTheOutcome();
    void ClickOnTheOutcomeClosesIt();
    void FailedInvitationsReadShowsReadAgain();
    void NoAcceptWithNoConnection();
};

namespace {

template <typename T>
T* In(NotesWindow& r, const char* name) {
    return r.window.findChild<T*>(QLatin1StringView(name));
}

template <typename T>
QList<T*> All(NotesWindow& r, const char* name) {
    return r.window.findChildren<T*>(QLatin1StringView(name));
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

bool OpenInvitations(NotesWindow& r, ContactsStub& stub) {
    if (!OpenContacts(r)) {
        return false;
    }
    AnswerContacts(r, stub);
    QApplication::processEvents();
    return Contacts(r)->Invitations()->isVisible();
}

QList<QPushButton*> Accepts(NotesWindow& r) {
    QApplication::processEvents();
    QList<QPushButton*> shown = All<QPushButton>(r, "invitationAccept");
    shown.removeIf([](const QPushButton* button) { return !button->isVisible(); });
    return shown;
}

QLabel* OutcomeHead(NotesWindow& r) {
    QApplication::processEvents();
    for (QLabel* label : All<QLabel>(r, "invitationsOutcomeHead")) {
        if (label->isVisible()) {
            return label;
        }
    }
    return nullptr;
}

}  

void WindowInvitationsTest::SectionShowsAboveTheLinkedDevicePart() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    QVERIFY(!Contacts(r)->Invitations()->isVisible());
    ContactsStub stub;
    AnswerContacts(r, stub);
    QApplication::processEvents();
    em::InvitationsPart* section = Contacts(r)->Invitations();
    QVERIFY(section->isVisible());
    QCOMPARE(In<QLabel>(r, "invitationsTitle")->text(), QStringLiteral("INVITATIONS"));
    QCOMPARE(In<QLabel>(r, "invitationName")->text(), QStringLiteral("kim"));
    QCOMPARE(In<QLabel>(r, "invitationLine")->text(), em::invitations::OfferedLine(stub.kimUntil));
    QCOMPARE(Accepts(r).size(), 1);
    QVERIFY(Accepts(r).first()->isEnabled());
    QVERIFY(!In<QLabel>(r, "invitationsAccepting")->isVisible());
    QVERIFY(!In<QFrame>(r, "invitationsOutcome")->isVisible());
    em::LinkedDevicePart* part = Contacts(r)->Part();
    QVERIFY(part->isVisible());
    QVERIFY(section->mapTo(&r.window, QPoint(0, 0)).y() < part->mapTo(&r.window, QPoint(0, 0)).y());
    QVERIFY(Contacts(r)->List()->mapTo(&r.window, QPoint(0, 0)).y() < section->mapTo(&r.window, QPoint(0, 0)).y());
}

void WindowInvitationsTest::AcceptShowsTheWaitThenTheOutcome() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenInvitations(r, stub));
    Accepts(r).first()->click();
    QCOMPARE(LastSent(r, em::person_actions::kAcceptInvitation)->args,
             (QJsonObject{{QStringLiteral("msg_id"), StubKimInvitation()}}));
    QCOMPARE(HaomaFrames(r, haoma::wire::kInvitationAccept).size(), 1);
    auto* accepting = In<QLabel>(r, "invitationsAccepting");
    QVERIFY(accepting->isVisible());
    QCOMPARE(accepting->text(), em::invitations::AcceptingLine(QStringLiteral("kim")));
    QVERIFY(!Accepts(r).first()->isEnabled());
    AnswerContacts(r, stub);
    QVERIFY(!accepting->isVisible());
    QVERIFY(OutcomeHead(r) != nullptr);
    QCOMPARE(OutcomeHead(r)->text(), QString::fromUtf8(em::inherited::kTorSlow));
    QCOMPARE(OutcomeHead(r)->property("outcome").toString(), QStringLiteral("slow"));
    AnswerContacts(r, stub);
    QCOMPARE(Accepts(r).size(), 1);
    QVERIFY(Accepts(r).first()->isEnabled());
    Accepts(r).first()->click();
    QVERIFY(OutcomeHead(r) == nullptr);
    AnswerContacts(r, stub);
    QCOMPARE(OutcomeHead(r)->property("outcome").toString(), QStringLiteral("ok"));
    QCOMPARE(OutcomeHead(r)->text(),
             QStringLiteral("invitation accepted — you can reach kim from this device now"));
    AnswerContacts(r, stub);
    QCOMPARE(stub.kimUntil, 0);
    QVERIFY(Accepts(r).isEmpty());
    QVERIFY(Contacts(r)->Invitations()->isVisible());
}

void WindowInvitationsTest::ClickOnTheOutcomeClosesIt() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenInvitations(r, stub));
    stub.kimRefused = true;
    Accepts(r).first()->click();
    AnswerContacts(r, stub);
    AnswerContacts(r, stub);
    QVERIFY(Accepts(r).isEmpty());
    QVERIFY(OutcomeHead(r) != nullptr);
    QTest::mouseClick(OutcomeHead(r), Qt::LeftButton);
    QApplication::processEvents();
    QVERIFY(LastSent(r, em::person_actions::kDismissAcceptOutcome) != nullptr);
    QVERIFY(!Contacts(r)->Invitations()->isVisible());
    QVERIFY(Contacts(r)->Part()->isVisible());
}

void WindowInvitationsTest::FailedInvitationsReadShowsReadAgain() {
    NotesWindow r;
    QVERIFY(OpenContacts(r));
    const QList<QJsonObject> reads = HaomaFrames(r, haoma::wire::kInvitationsList);
    QVERIFY(!reads.isEmpty());
    ReplyHaoma(r, haoma::wire::kError, reads.last().value(QStringLiteral("id")),
               {{QStringLiteral("code"), QStringLiteral("store_read_failed")}});
    QVERIFY(Contacts(r)->Invitations()->isVisible());
    QCOMPARE(In<QLabel>(r, "invitationsFailure")->text(), QStringLiteral("The invitations could not be read."));
    QVERIFY(In<QLabel>(r, "invitationsFailureHint")->isVisible());
    auto* readAgain = In<QPushButton>(r, "invitationsReadAgain");
    QVERIFY(readAgain->isVisible());
    readAgain->click();
    QVERIFY(LastSent(r, em::person_actions::kReadInvitationsAgain) != nullptr);
    QCOMPARE(HaomaFrames(r, haoma::wire::kInvitationsList).size(), reads.size() + 1);
}

void WindowInvitationsTest::NoAcceptWithNoConnection() {
    NotesWindow r;
    ContactsStub stub;
    QVERIFY(OpenInvitations(r, stub));
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionLost);
    QApplication::processEvents();
    QCOMPARE(Accepts(r).size(), 1);
    QVERIFY(!Accepts(r).first()->isEnabled());
}

const Area kArea{&MakeArea<WindowInvitationsTest>};

}  

#include "window_invitations_test.moc"
