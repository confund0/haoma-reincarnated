
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabBar>

#include "src/core/devicelink.h"
#include "src/core/settings_draft.h"
#include "src/ui/messenger/linked_devices_page.h"
#include "src/ui/messenger/qr_overlay.h"
#include "src/ui/messenger/settings_page.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"
#include "test/window_settings_page_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

class WindowLinkedDevicesTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void OpeningReadsAndShowsTheForm();
    void JoinTabOnlyOnAnEmptyDevice();
    void InviteRunsToTheLinkedCard();
    void RefusalKeepsTheRunCollecting();
    void JoinCountsDownThenTorSlow();
    void LockEmptiesTheFieldsAndTheQr();
    void CardActionsAndTheirGates();
    void VerifyAsksThePinAndShowsTheAnswer();
    void VerifyAnswerGoesWhenThePageHides();
    void UnlinkAsksThenTheFormShowsTheNote();
    void DestroyToTheWaitingViewThenStop();
    void GuardOnlyRunFromTheCard();
    void LockClosesTheDialogAndClearsTheTick();
    void AnotherDeviceTakesTheDialog();
    void WaitingShowsAnActionStillOut();
};

namespace {

namespace dl = em::devicelink;

QString Handle() { return QStringLiteral("h-0123456789abcdef"); }
QString Bob() { return QStringLiteral("peer-bob-0123456789"); }
QString SevenWords() { return QStringLiteral("acid bolt cleat dent fable gown junky"); }

em::LinkedDevicesPage* Linked(NotesWindow& r) { return Page(r)->Linked(); }

template <typename T>
T* InLinked(NotesWindow& r, const char* name) {
    return Linked(r)->findChild<T*>(QLatin1StringView(name));
}

QWidget* Shown(NotesWindow& r) { return InLinked<QStackedWidget>(r, "linkViews")->currentWidget(); }

bool OpenLinked(NotesWindow& r) {
    if (!OpenAliceSettings(r)) {
        return false;
    }
    ShowSection(r, sd::Section::LinkedDevices);
    AnswerHaoma(r, {haoma::wire::kDeviceLinksList, haoma::wire::kDeviceLinksListed,
                    {{QStringLiteral("devices"), QJsonArray()}}});
    QApplication::processEvents();
    return Linked(r) != nullptr;
}

constexpr qint64 kOfferLifeSeconds = 600;

struct TypedPins {
    const char* mine = "";
    const char* other = "";
    const char* prefix = "linkForm";
};

void TypePins(NotesWindow& r, const TypedPins& pins) {
    const QString name = QLatin1StringView(pins.prefix);
    auto* myPin = Linked(r)->findChild<QLineEdit*>(name + QStringLiteral("MyPin"));
    auto* otherPin = Linked(r)->findChild<QLineEdit*>(name + QStringLiteral("OtherPin"));
    myPin->selectAll();
    QTest::keyClicks(myPin, QLatin1StringView(pins.mine));
    otherPin->selectAll();
    QTest::keyClicks(otherPin, QLatin1StringView(pins.other));
    QApplication::processEvents();
}

void Refuse(NotesWindow& r, std::string_view request, const QString& code) {
    const QList<QJsonObject> sent = HaomaFrames(r, request);
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(haoma::wire::kError)},
                            {QStringLiteral("id"), sent.isEmpty() ? QString() : sent.last().value(QStringLiteral("id")).toString()},
                            {QStringLiteral("payload"), QJsonObject{{QStringLiteral("code"), code}}}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
}

void Answer(NotesWindow& r, std::string_view request, std::string_view reply, const QJsonObject& payload) {
    AnswerHaoma(r, {request, reply, payload});
    QApplication::processEvents();
}

QStringList LogTexts(NotesWindow& r) {
    QStringList texts;
    for (QLabel* label : Linked(r)->findChildren<QLabel*>(QStringLiteral("linkLogText"))) {
        if (label->isVisibleTo(Linked(r))) {
            texts.append(label->text());
        }
    }
    return texts;
}

void Empty(NotesWindow& r) {
    r.core.store.contacts.rows.clear();
    r.core.store.chats.rows.clear();
    Linked(r)->Follow();
}

QJsonObject GuardOf(bool set, bool saltHeld) {
    return {{QStringLiteral("set"), set},
            {QStringLiteral("siblings"), QJsonArray{QJsonObject{{QStringLiteral("peer_id"), Bob()},
                                                                {QStringLiteral("salt_held"), saltHeld}}}}};
}

QJsonObject DevicesOf(bool bob) {
    QJsonArray devices;
    if (bob) {
        devices.append(QJsonObject{{QStringLiteral("peer_id"), Bob()},
                                   {QStringLiteral("linked_at"), QDateTime::currentSecsSinceEpoch()}});
    }
    return {{QStringLiteral("devices"), devices}};
}

bool OpenCard(NotesWindow& r, bool guardSet = true, bool saltHeld = true) {
    if (!OpenAliceSettings(r)) {
        return false;
    }
    ShowSection(r, sd::Section::LinkedDevices);
    Answer(r, haoma::wire::kDeviceLinksList, haoma::wire::kDeviceLinksListed, DevicesOf(true));
    Answer(r, haoma::wire::kGetDestroyPIN, haoma::wire::kDestroyPINListed, GuardOf(guardSet, saltHeld));
    return Linked(r) != nullptr && Shown(r)->objectName() == QStringLiteral("linkLinked");
}

void ConfirmPin(NotesWindow& r, const QString& pin) {
    auto* dialog = Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog"));
    QVERIFY(dialog != nullptr && dialog->isVisible());
    QTest::keyClicks(dialog->findChild<QLineEdit*>(QStringLiteral("linkDialogPin")), pin);
    dialog->findChild<QPushButton*>(QStringLiteral("linkDialogConfirm"))->click();
    QApplication::processEvents();
}

}  

void WindowLinkedDevicesTest::OpeningReadsAndShowsTheForm() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    const qsizetype reads = HaomaFrames(r, haoma::wire::kDeviceLinksList).size();
    ShowSection(r, sd::Section::LinkedDevices);
    QCOMPARE(Page(r)->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem")).at(Index(sd::Section::LinkedDevices))->text(),
             QStringLiteral("Linked devices"));
    QCOMPARE(HaomaFrames(r, haoma::wire::kDeviceLinksList).size(), reads + 1);
    QVERIFY(!HaomaFrames(r, haoma::wire::kGetDestroyPIN).isEmpty());
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkForm"));
    QVERIFY(!InLinked<QTabBar>(r, "linkForms")->isVisible());
    QVERIFY(InLinked<QWidget>(r, "linkJoining")->isVisible());
    QCOMPARE(InLinked<QPushButton>(r, "linkFormAction")->text(), QString::fromUtf8(dl::kActionInvite));
    QVERIFY(!InLinked<QWidget>(r, "linkWords")->isVisible());
    auto* mine = InLinked<QLineEdit>(r, "linkFormMyPin");
    QCOMPARE(mine->echoMode(), QLineEdit::Password);
    QTest::keyClicks(mine, QStringLiteral("12a345"));
    QCOMPARE(mine->text(), QStringLiteral("1234"));
    QCOMPARE(r.core.store.linkedDevices.draft.myPin, QStringLiteral("1234"));
}

void WindowLinkedDevicesTest::JoinTabOnlyOnAnEmptyDevice() {
    NotesWindow r;
    QVERIFY(OpenLinked(r));
    Empty(r);
    auto* tabs = InLinked<QTabBar>(r, "linkForms");
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->tabText(0), QString::fromUtf8(dl::kTabInvite));
    QCOMPARE(tabs->tabText(1), QString::fromUtf8(dl::kTabJoin));
    QVERIFY(!InLinked<QWidget>(r, "linkJoining")->isVisible());
    emit tabs->tabBarClicked(1);
    QApplication::processEvents();
    QVERIFY(r.core.store.linkedDevices.draft.joinTab);
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(InLinked<QPushButton>(r, "linkFormAction")->text(), QString::fromUtf8(dl::kActionJoin));
    QVERIFY(InLinked<QLineEdit>(r, "linkWords")->isVisible());
    QTest::keyClicks(InLinked<QLineEdit>(r, "linkWords"), SevenWords());
    QCOMPARE(r.core.store.linkedDevices.draft.words, SevenWords());
}

void WindowLinkedDevicesTest::InviteRunsToTheLinkedCard() {
    NotesWindow r;
    QVERIFY(OpenLinked(r));
    TypePins(r, {.mine = "1234", .other = "5678"});
    InLinked<QPushButton>(r, "linkFormAction")->click();
    QApplication::processEvents();
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkRun"));
    QCOMPARE(HaomaFrames(r, haoma::wire::kDeviceLinkOffer).size(), 1);
    QVERIFY(!InLinked<QLineEdit>(r, "linkRunMyPin")->isEnabled());
    QCOMPARE(InLinked<QLabel>(r, "linkReadout")->text(), QString::fromUtf8(dl::kWordsHeld));
    QVERIFY(!InLinked<QPushButton>(r, "linkShowQr")->isVisible());
    QVERIFY(InLinked<QPushButton>(r, "linkCancel")->isVisible());
    QVERIFY(!InLinked<QPushButton>(r, "linkClose")->isVisible());
    QCOMPARE(LogTexts(r), QStringList{QString::fromUtf8(dl::kOfferPublishing)});

    Answer(r, haoma::wire::kDeviceLinkOffer, haoma::wire::kDeviceLinkStarted,
           {{QStringLiteral("handle_id"), Handle()},
            {QStringLiteral("words"), QJsonArray::fromStringList(SevenWords().split(QLatin1Char(' ')))},
            {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + kOfferLifeSeconds}});
    PushHaoma(r, haoma::wire::kDeviceLinkProbe,
              {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("attempt"), 1}, {QStringLiteral("ready"), true}});
    QApplication::processEvents();
    QCOMPARE(InLinked<QLabel>(r, "linkReadout")->text(), SevenWords());
    QVERIFY(InLinked<QPushButton>(r, "linkShowQr")->isVisible());

    PushHaoma(r, haoma::wire::kDeviceLinkCompleted, {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("peer_id"), Bob()}});
    QApplication::processEvents();
    Answer(r, haoma::wire::kSetDestroyPIN, haoma::wire::kDestroyPINSet, {{QStringLiteral("accepted"), true}});
    const QJsonObject salt{{QStringLiteral("set"), true},
                           {QStringLiteral("siblings"),
                            QJsonArray{QJsonObject{{QStringLiteral("peer_id"), Bob()}, {QStringLiteral("salt_held"), true}}}}};
    Answer(r, haoma::wire::kGetDestroyPIN, haoma::wire::kDestroyPINListed, salt);
    Answer(r, haoma::wire::kVerifyDestroyPIN, haoma::wire::kDestroyPINVerified,
           {{QStringLiteral("answered"), true}, {QStringLiteral("verified"), true}});
    QCOMPARE(LogTexts(r).last(), QString::fromUtf8(dl::kCeremonyDone));
    const QList<QLabel*> marks = Linked(r)->findChildren<QLabel*>(QStringLiteral("linkLogMark"));
    QCOMPARE(marks.last()->text(), QString::fromUtf8(dl::kMarkDone));
    QCOMPARE(marks.last()->property("mark").toString(), QStringLiteral("done"));
    QVERIFY(InLinked<QPushButton>(r, "linkClose")->isVisible());
    QVERIFY(!InLinked<QPushButton>(r, "linkCancel")->isVisible());

    InLinked<QPushButton>(r, "linkClose")->click();
    QApplication::processEvents();
    Answer(r, haoma::wire::kDeviceLinksList, haoma::wire::kDeviceLinksListed,
           {{QStringLiteral("devices"),
             QJsonArray{QJsonObject{{QStringLiteral("peer_id"), Bob()},
                                    {QStringLiteral("linked_at"), QDateTime::currentSecsSinceEpoch()}}}}});
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkLinked"));
    QCOMPARE(InLinked<QLabel>(r, "linkDeviceId")->text(), Bob().left(8));
    QCOMPARE(InLinked<QLabel>(r, "linkLinkedAt")->text(), QStringLiteral("Linked today"));
    QCOMPARE(InLinked<QLabel>(r, "linkGuard")->text(), QString::fromUtf8(dl::kGuardHeld));
    QCOMPARE(InLinked<QLabel>(r, "linkSalt")->text(), QString::fromUtf8(dl::kSaltHeld));
}

void WindowLinkedDevicesTest::RefusalKeepsTheRunCollecting() {
    NotesWindow r;
    QVERIFY(OpenLinked(r));
    TypePins(r, {.mine = "1234", .other = "1234"});
    InLinked<QPushButton>(r, "linkFormAction")->click();
    QApplication::processEvents();
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkRun"));
    QCOMPARE(LogTexts(r).last(), QString::fromUtf8(dl::kPinMustDiffer));
    QCOMPARE(Linked(r)->findChildren<QLabel*>(QStringLiteral("linkLogMark")).last()->property("mark").toString(),
             QStringLiteral("failed"));
    QVERIFY(HaomaFrames(r, haoma::wire::kDeviceLinkOffer).isEmpty());
    QVERIFY(InLinked<QLineEdit>(r, "linkRunMyPin")->isEnabled());
    QCOMPARE(InLinked<QLabel>(r, "linkNote")->text(), QString::fromUtf8(dl::kPinMustDiffer));
    TypePins(r, {.mine = "1234", .other = "5678", .prefix = "linkRun"});
    QVERIFY(!InLinked<QLabel>(r, "linkNote")->isVisible());
    auto* proceed = InLinked<QPushButton>(r, "linkRunAction");
    QCOMPARE(proceed->text(), QString::fromUtf8(dl::kActionInvite));
    proceed->click();
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kDeviceLinkOffer).size(), 1);
    QVERIFY(!proceed->isVisible());
}

void WindowLinkedDevicesTest::JoinCountsDownThenTorSlow() {
    NotesWindow r;
    QVERIFY(OpenLinked(r));
    Empty(r);
    emit InLinked<QTabBar>(r, "linkForms")->tabBarClicked(1);
    QApplication::processEvents();
    QTest::keyClicks(InLinked<QLineEdit>(r, "linkWords"), SevenWords());
    TypePins(r, {.mine = "1234", .other = "5678"});
    InLinked<QPushButton>(r, "linkFormAction")->click();
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kDeviceLinkAccept).size(), 1);
    auto* countdown = InLinked<QLabel>(r, "linkCountdown");
    QVERIFY(countdown->isVisible());
    QVERIFY(countdown->text().startsWith(QStringLiteral("Waiting for Tor: ")));
    QVERIFY(!InLinked<QLineEdit>(r, "linkRunWords")->isEnabled());
    Refuse(r, haoma::wire::kDeviceLinkAccept, QStringLiteral("onion_accept_failed"));
    QVERIFY(!countdown->isVisible());
    QVERIFY(InLinked<QLineEdit>(r, "linkRunWords")->isEnabled());
    QCOMPARE(InLinked<QLineEdit>(r, "linkRunWords")->text(), SevenWords());
    QVERIFY(InLinked<QPushButton>(r, "linkRunAction")->isVisible());
    const QList<QLabel*> texts = Linked(r)->findChildren<QLabel*>(QStringLiteral("linkLogText"));
    QVERIFY(texts.last()->property("torSlow").toBool());
    QVERIFY(texts.last()->property("aside").toBool());
    auto* runWords = InLinked<QLineEdit>(r, "linkRunWords");
    runWords->setFocus();
    runWords->selectAll();
    QTest::keySequence(runWords, QKeySequence::Copy);
    QApplication::processEvents();
    QVERIFY(!r.sent.isEmpty());
    QCOMPARE(r.sent.last().name, nr::Word(em::person_actions::kCopy));
    QCOMPARE(r.sent.last().args.value(QStringLiteral("text")).toString(), SevenWords());
    InLinked<QPushButton>(r, "linkCancel")->click();
    QApplication::processEvents();
    QVERIFY(runWords->text().isEmpty());
    QVERIFY(InLinked<QLineEdit>(r, "linkRunMyPin")->text().isEmpty());
}

void WindowLinkedDevicesTest::LockEmptiesTheFieldsAndTheQr() {
    NotesWindow r;
    QVERIFY(OpenLinked(r));
    TypePins(r, {.mine = "1234", .other = "5678"});
    InLinked<QPushButton>(r, "linkFormAction")->click();
    Answer(r, haoma::wire::kDeviceLinkOffer, haoma::wire::kDeviceLinkStarted,
           {{QStringLiteral("handle_id"), Handle()},
            {QStringLiteral("words"), QJsonArray::fromStringList(SevenWords().split(QLatin1Char(' ')))},
            {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + kOfferLifeSeconds}});
    PushHaoma(r, haoma::wire::kDeviceLinkProbe,
              {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("attempt"), 1}, {QStringLiteral("ready"), true}});
    QApplication::processEvents();
    InLinked<QPushButton>(r, "linkShowQr")->click();
    QApplication::processEvents();
    const QPointer<em::QrOverlay> overlay = Linked(r)->findChild<em::QrOverlay*>();
    QVERIFY(overlay != nullptr && overlay->isVisible());
    Lock(r, "soft-lock");
    QVERIFY(overlay.isNull() || !overlay->isVisible());
    QVERIFY(r.core.store.linkedDevices.run.has_value());
    em::LinkRun none;
    none.myPin = QStringLiteral("no run");
    const em::LinkRun run = r.core.store.linkedDevices.run.value_or(none);
    QVERIFY(run.myPin.isEmpty());
    QVERIFY(run.words.isEmpty());
}

void WindowLinkedDevicesTest::CardActionsAndTheirGates() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    auto* verify = InLinked<QPushButton>(r, "linkVerify");
    auto* unlink = InLinked<QPushButton>(r, "linkUnlink");
    auto* destroy = InLinked<QPushButton>(r, "linkDestroy");
    auto* risks = InLinked<QCheckBox>(r, "linkRisks");
    QVERIFY(verify->isVisible() && verify->isEnabled());
    QCOMPARE(verify->text(), QString::fromUtf8(dl::kActionVerify));
    QCOMPARE(risks->text(), QString::fromUtf8(dl::kRisks));
    QVERIFY(!unlink->isEnabled() && !destroy->isEnabled());
    QCOMPARE(unlink->property("role").toString(), QStringLiteral("danger"));
    QCOMPARE(destroy->property("role").toString(), QStringLiteral("danger"));
    QVERIFY(!InLinked<QWidget>(r, "linkSetPinGroup")->isVisible());
    risks->click();
    QApplication::processEvents();
    QVERIFY(unlink->isEnabled() && destroy->isEnabled());
    QCOMPARE(unlink->width(), destroy->width());

    NotesWindow s;
    QVERIFY(OpenCard(s,  false,  false));
    QVERIFY(!InLinked<QPushButton>(s, "linkVerify")->isEnabled());
    QVERIFY(InLinked<QWidget>(s, "linkSetPinGroup")->isVisible());
}

void WindowLinkedDevicesTest::VerifyAsksThePinAndShowsTheAnswer() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    InLinked<QPushButton>(r, "linkVerify")->click();
    QApplication::processEvents();
    auto* dialog = Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog"));
    QVERIFY(dialog != nullptr && dialog->isVisible());
    auto* pin = dialog->findChild<QLineEdit*>(QStringLiteral("linkDialogPin"));
    auto* check = dialog->findChild<QPushButton*>(QStringLiteral("linkDialogConfirm"));
    QCOMPARE(pin->echoMode(), QLineEdit::Password);
    QCOMPARE(check->text(), QString::fromUtf8(dl::kActionCheck));
    QVERIFY(!check->isEnabled());
    QTest::keyClicks(pin, QStringLiteral("43a"));
    QCOMPARE(pin->text(), QStringLiteral("43"));
    QVERIFY(!check->isEnabled());
    QTest::keyClicks(pin, QStringLiteral("21"));
    QVERIFY(check->isEnabled());
    check->click();
    QApplication::processEvents();
    QVERIFY(Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog")) == nullptr ||
            !Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog"))->isVisible());
    const QList<QJsonObject> sent = HaomaFrames(r, haoma::wire::kVerifyDestroyPIN);
    QCOMPARE(sent.size(), 1);
    const QJsonObject payload = sent.last().value(QStringLiteral("payload")).toObject();
    QCOMPARE(payload.value(QStringLiteral("peer_id")).toString(), Bob());
    QCOMPARE(payload.value(QStringLiteral("pin")).toString(), QStringLiteral("4321"));
    QVERIFY(!InLinked<QLabel>(r, "linkBusy")->isVisible());
    auto* outcome = InLinked<QLabel>(r, "linkVerifyOutcome");
    QVERIFY(outcome->isVisible());
    QCOMPARE(outcome->property("outcome").toString(), QStringLiteral("spin"));
    QCOMPARE(outcome->accessibleName(), dl::BusyLine(em::LinkedActionKind::Verify));
    QVERIFY(!InLinked<QPushButton>(r, "linkVerify")->isEnabled());
    QVERIFY(!InLinked<QCheckBox>(r, "linkRisks")->isEnabled());
    Answer(r, haoma::wire::kVerifyDestroyPIN, haoma::wire::kDestroyPINVerified,
           {{QStringLiteral("answered"), true}, {QStringLiteral("verified"), true}});
    QVERIFY(outcome->isVisible());
    QCOMPARE(outcome->text(), QString::fromUtf8(dl::kVerifyValid));
    QCOMPARE(outcome->property("outcome").toString(), QStringLiteral("valid"));
    QCOMPARE(outcome->accessibleName(), QString::fromUtf8(dl::kVerifyAccepted));
    QVERIFY(!InLinked<QLabel>(r, "linkActionNote")->isVisible());
    QVERIFY(InLinked<QPushButton>(r, "linkVerify")->isEnabled());
}

void WindowLinkedDevicesTest::VerifyAnswerGoesWhenThePageHides() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    auto* outcome = InLinked<QLabel>(r, "linkVerifyOutcome");
    QVERIFY(!outcome->isVisible());
    auto* verify = InLinked<QPushButton>(r, "linkVerify");
    QCOMPARE(verify->width(), verify->sizeHint().width());
    InLinked<QPushButton>(r, "linkVerify")->click();
    QApplication::processEvents();
    ConfirmPin(r, QStringLiteral("4321"));
    Answer(r, haoma::wire::kVerifyDestroyPIN, haoma::wire::kDestroyPINVerified,
           {{QStringLiteral("answered"), true}, {QStringLiteral("verified"), false}});
    QCOMPARE(outcome->text(), QString::fromUtf8(dl::kVerifyWrong));
    QCOMPARE(outcome->property("outcome").toString(), QStringLiteral("wrong"));
    InLinked<QPushButton>(r, "linkVerify")->click();
    QApplication::processEvents();
    ConfirmPin(r, QStringLiteral("4321"));
    Answer(r, haoma::wire::kVerifyDestroyPIN, haoma::wire::kDestroyPINVerified,
           {{QStringLiteral("answered"), false}});
    QCOMPARE(outcome->text(), QString::fromUtf8(dl::kVerifySilent));
    QCOMPARE(outcome->property("outcome").toString(), QStringLiteral("silent"));
    QCOMPARE(outcome->toolTip(), QString::fromUtf8(dl::kVerifyNoAnswer));
    InLinked<QPushButton>(r, "linkVerify")->click();
    QApplication::processEvents();
    ConfirmPin(r, QStringLiteral("4321"));
    Refuse(r, haoma::wire::kVerifyDestroyPIN, QStringLiteral("no_answer"));
    QCOMPARE(outcome->text(), QString::fromUtf8(dl::kVerifyDaemonNoAnswer));
    QCOMPARE(outcome->property("outcome").toString(), QStringLiteral("other"));
    QVERIFY(outcome->toolTip().isEmpty());
    QCOMPARE(verify->width(), verify->sizeHint().width());
    ShowSection(r, sd::Section::Profile);
    ShowSection(r, sd::Section::LinkedDevices);
    QApplication::processEvents();
    QVERIFY(Shown(r)->objectName() == QStringLiteral("linkLinked"));
    QVERIFY(!outcome->isVisible());
    QVERIFY(outcome->accessibleName().isEmpty() && outcome->toolTip().isEmpty());
    QVERIFY(!InLinked<QLabel>(r, "linkActionNote")->isVisible());
    verify->click();
    QApplication::processEvents();
    ConfirmPin(r, QStringLiteral("4321"));
    ShowSection(r, sd::Section::Profile);
    ShowSection(r, sd::Section::LinkedDevices);
    QApplication::processEvents();
    Answer(r, haoma::wire::kVerifyDestroyPIN, haoma::wire::kDestroyPINVerified,
           {{QStringLiteral("answered"), true}, {QStringLiteral("verified"), true}});
    QVERIFY(outcome->isVisible());
    QCOMPARE(outcome->text(), QString::fromUtf8(dl::kVerifyValid));
}

void WindowLinkedDevicesTest::UnlinkAsksThenTheFormShowsTheNote() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    InLinked<QCheckBox>(r, "linkRisks")->click();
    InLinked<QPushButton>(r, "linkUnlink")->click();
    QApplication::processEvents();
    auto* box = Linked(r)->findChild<QMessageBox*>(QStringLiteral("linkUnlinkConfirm"));
    QVERIFY(box != nullptr && box->isVisible());
    QVERIFY(box->text().startsWith(QStringLiteral("Unlink ") + Bob().left(8) + QLatin1Char('?')));
    QVERIFY(HaomaFrames(r, haoma::wire::kUnlinkDevice).isEmpty());
    box->findChild<QPushButton*>(QStringLiteral("linkUnlinkYes"))->click();
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kUnlinkDevice).size(), 1);
    QVERIFY(!InLinked<QCheckBox>(r, "linkRisks")->isChecked());
    const qsizetype reads = HaomaFrames(r, haoma::wire::kDeviceLinksList).size();
    Answer(r, haoma::wire::kUnlinkDevice, haoma::wire::kDeviceUnlinked, {{QStringLiteral("unlinked"), true}});
    QCOMPARE(HaomaFrames(r, haoma::wire::kDeviceLinksList).size(), reads + 1);
    Answer(r, haoma::wire::kDeviceLinksList, haoma::wire::kDeviceLinksListed, DevicesOf(false));
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkForm"));
    QVERIFY(InLinked<QLabel>(r, "linkFormNote")->isVisible());
    QCOMPARE(InLinked<QLabel>(r, "linkFormNote")->text(), QString::fromUtf8(dl::kUnlinkDone));
    TypePins(r, {.mine = "1234", .other = "5678"});
    InLinked<QPushButton>(r, "linkFormAction")->click();
    QApplication::processEvents();
    QVERIFY(r.core.store.linkedDevices.action.note.isEmpty());
}

void WindowLinkedDevicesTest::DestroyToTheWaitingViewThenStop() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    InLinked<QCheckBox>(r, "linkRisks")->click();
    InLinked<QPushButton>(r, "linkDestroy")->click();
    QApplication::processEvents();
    auto* dialog = Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog"));
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->findChild<QLabel*>(QStringLiteral("linkDialogBody"))->text(), dl::DestroyConfirmText(Bob()));
    QCOMPARE(dialog->findChild<QPushButton*>(QStringLiteral("linkDialogConfirm"))->property("role").toString(),
             QStringLiteral("danger"));
    ConfirmPin(r, QStringLiteral("8765"));
    QVERIFY(!InLinked<QCheckBox>(r, "linkRisks")->isChecked());
    const QList<QJsonObject> sent = HaomaFrames(r, haoma::wire::kUnlinkDevice);
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.last().value(QStringLiteral("payload")).toObject().value(QStringLiteral("pin")).toString(),
             QStringLiteral("8765"));
    Answer(r, haoma::wire::kUnlinkDevice, haoma::wire::kDeviceUnlinked,
           {{QStringLiteral("unlinked"), true}, {QStringLiteral("sent"), true}});
    constexpr qint64 kHoldSeconds = qint64{3} * 3600;
    QJsonObject waiting = GuardOf(true, false);
    waiting.insert(QStringLiteral("waiting"),
                   QJsonObject{{QStringLiteral("peer_id"), Bob()},
                               {QStringLiteral("deadline"), QDateTime::currentSecsSinceEpoch() + kHoldSeconds}});
    Answer(r, haoma::wire::kDeviceLinksList, haoma::wire::kDeviceLinksListed, DevicesOf(false));
    Answer(r, haoma::wire::kGetDestroyPIN, haoma::wire::kDestroyPINListed, waiting);
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkWaiting"));
    QCOMPARE(InLinked<QLabel>(r, "linkWaitingNote")->text(), QString::fromUtf8(dl::kDestroySentNoAnswer));
    QVERIFY(InLinked<QLabel>(r, "linkWaitingText")->text().contains(QStringLiteral("another 03:00 ")));
    auto* stop = InLinked<QPushButton>(r, "linkStopWaiting");
    auto* ack = InLinked<QCheckBox>(r, "linkWaitingAck");
    QCOMPARE(ack->text(), QString::fromUtf8(dl::kWaitingAck));
    QVERIFY(!stop->isEnabled());
    ack->click();
    QApplication::processEvents();
    QVERIFY(stop->isEnabled());
    stop->click();
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kStopDestroyWaiting).size(), 1);
    QVERIFY(!ack->isChecked());
    QVERIFY(InLinked<QLabel>(r, "linkWaitingBusy")->isVisible());
    Answer(r, haoma::wire::kStopDestroyWaiting, haoma::wire::kDestroyWaitingStopped, {});
    Answer(r, haoma::wire::kGetDestroyPIN, haoma::wire::kDestroyPINListed, GuardOf(true, false));
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkForm"));
    QCOMPARE(InLinked<QLabel>(r, "linkFormNote")->text(), QString::fromUtf8(dl::kStopWaitingDone));
}

void WindowLinkedDevicesTest::GuardOnlyRunFromTheCard() {
    NotesWindow r;
    QVERIFY(OpenCard(r,  false));
    InLinked<QPushButton>(r, "linkSetPin")->click();
    QApplication::processEvents();
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkRun"));
    QVERIFY(!InLinked<QWidget>(r, "linkReadoutRow")->isVisible());
    QVERIFY(!InLinked<QWidget>(r, "linkRunWords")->isVisible());
    QVERIFY(InLinked<QLineEdit>(r, "linkRunMyPin")->isEnabled());
    auto* proceed = InLinked<QPushButton>(r, "linkRunAction");
    QCOMPARE(proceed->text(), QString::fromUtf8(dl::kActionSetDestroyPin));
    TypePins(r, {.mine = "1234", .other = "5678", .prefix = "linkRun"});
    proceed->click();
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kSetDestroyPIN).size(), 1);
    QCOMPARE(LogTexts(r), QStringList{QString::fromUtf8(dl::kGuardSetting)});
}

void WindowLinkedDevicesTest::LockClosesTheDialogAndClearsTheTick() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    InLinked<QCheckBox>(r, "linkRisks")->click();
    InLinked<QPushButton>(r, "linkDestroy")->click();
    QApplication::processEvents();
    const QPointer<QDialog> dialog = Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog"));
    QVERIFY(dialog != nullptr);
    QTest::keyClicks(dialog->findChild<QLineEdit*>(QStringLiteral("linkDialogPin")), QStringLiteral("87"));
    const QPointer<QLineEdit> pin = dialog->findChild<QLineEdit*>(QStringLiteral("linkDialogPin"));
    const QPointer<QCheckBox> risks = InLinked<QCheckBox>(r, "linkRisks");
    Linked(r)->CloseForLock();
    QVERIFY(pin.isNull() || pin->text().isEmpty());
    Lock(r, "soft-lock");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog.isNull());
    QVERIFY(risks.isNull() || !risks->isChecked());
    QVERIFY(HaomaFrames(r, haoma::wire::kUnlinkDevice).isEmpty());
}

void WindowLinkedDevicesTest::AnotherDeviceTakesTheDialog() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    InLinked<QCheckBox>(r, "linkRisks")->click();
    InLinked<QPushButton>(r, "linkDestroy")->click();
    QApplication::processEvents();
    const QPointer<QDialog> dialog = Linked(r)->findChild<QDialog*>(QStringLiteral("linkPinDialog"));
    QVERIFY(dialog != nullptr && dialog->isVisible());
    r.core.store.linkedDevices.devices =
        QList<em::LinkedDevice>{{.peerId = QStringLiteral("peer-carol-0123456789"), .linkedAt = 1}};
    Linked(r)->Follow();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog.isNull());
    QVERIFY(!InLinked<QCheckBox>(r, "linkRisks")->isChecked());
}

void WindowLinkedDevicesTest::WaitingShowsAnActionStillOut() {
    NotesWindow r;
    QVERIFY(OpenCard(r));
    InLinked<QCheckBox>(r, "linkRisks")->click();
    InLinked<QPushButton>(r, "linkDestroy")->click();
    QApplication::processEvents();
    ConfirmPin(r, QStringLiteral("8765"));
    constexpr qint64 kHoldSeconds = 60;
    QJsonObject waiting = GuardOf(true, false);
    waiting.insert(QStringLiteral("waiting"),
                   QJsonObject{{QStringLiteral("peer_id"), Bob()},
                               {QStringLiteral("deadline"), QDateTime::currentSecsSinceEpoch() + kHoldSeconds}});
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kOpenLinkedDevices);
    Answer(r, haoma::wire::kGetDestroyPIN, haoma::wire::kDestroyPINListed, waiting);
    QCOMPARE(Shown(r)->objectName(), QStringLiteral("linkWaiting"));
    auto* busy = InLinked<QLabel>(r, "linkWaitingBusy");
    QVERIFY(busy->isVisible());
    QVERIFY(busy->text().endsWith(dl::BusyLine(em::LinkedActionKind::Destroy)));
    InLinked<QCheckBox>(r, "linkWaitingAck")->click();
    QApplication::processEvents();
    QVERIFY(!InLinked<QPushButton>(r, "linkStopWaiting")->isEnabled());
    Answer(r, haoma::wire::kUnlinkDevice, haoma::wire::kDeviceUnlinked,
           {{QStringLiteral("unlinked"), false}, {QStringLiteral("reason"), QStringLiteral("wrong_destroy_pin")}});
    QVERIFY(InLinked<QLabel>(r, "linkWaitingNote")->isVisible());
    QCOMPARE(InLinked<QLabel>(r, "linkWaitingNote")->text(), QString::fromUtf8(dl::kDestroyWrongPin));
}

const Area kArea{&MakeArea<WindowLinkedDevicesTest>};

}  

#include "window_linked_devices_test.moc"
