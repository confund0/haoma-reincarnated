
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>

#include "src/core/panic_consent.h"
#include "src/core/settings_draft.h"
#include "src/core/wipe.h"
#include "src/ui/messenger/panic_consent_dialog.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/messenger/wipe_block.h"
#include "src/ui/passphrase_field.h"
#include "test/window_rig.h"
#include "test/window_settings_page_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

namespace wipe = haoma::desktop::wipe;

class WindowWipeTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void BlockIsLastInAdvanced();
    void WordFirstThenThePinThroughTheKeeper();
    void HiddenBlockForgetsBothAnswers();
    void DestroyNoticeOverTheMessengerOnly();
    void PanicOffersSelfDestruct();
    void SelfDestructNeedsTheConsent();
    void ConsentCancelChangesNothing();
};

namespace {

constexpr const char* kPin = "86135";

em::WipeBlock* Block(NotesWindow& r) { return Page(r)->Wipe(); }

QString Utf8(const char* text) { return QString::fromUtf8(text); }

bool OpenAdvanced(NotesWindow& r) {
    if (!OpenAliceSettings(r)) {
        return false;
    }
    ShowSection(r, sd::Section::Advanced);
    return Block(r) != nullptr && Block(r)->isVisible();
}

void Type(NotesWindow& r, const QString& pin, const QString& word) {
    em::WipeBlock* block = Block(r);
    block->PinField()->setFocus();
    QTest::keyClicks(block->PinField(), pin);
    block->WordField()->setFocus();
    QTest::keyClicks(block->WordField(), word);
    QApplication::processEvents();
}

}  

void WindowWipeTest::BlockIsLastInAdvanced() {
    NotesWindow r;
    QVERIFY(OpenAdvanced(r));
    QStringList titles;
    for (QLabel* label : Page(r)->findChildren<QLabel*>(QStringLiteral("settingsGroup"))) {
        if (label->isVisible()) {
            titles.append(label->text());
        }
    }
    QVERIFY(!titles.isEmpty());
    QCOMPARE(titles.last(), Utf8(wipe::kBlockLabel).toUpper());
    em::WipeBlock* block = Block(r);
    QCOMPARE(block->Button()->text(), Utf8(wipe::kAction));
    QCOMPARE(block->Button()->property("role").toString(), QStringLiteral("danger"));
    QVERIFY(block->Note().isEmpty());
    QStringList words;
    for (QLabel* label : block->findChildren<QLabel*>()) {
        words.append(label->text());
    }
    QVERIFY(words.contains(Utf8(wipe::kBodyNoUndo)));
    QVERIFY(words.contains(QStringLiteral("- identity & contacts")));
    QVERIFY(words.contains(Utf8(wipe::kFieldWord)));
}

void WindowWipeTest::WordFirstThenThePinThroughTheKeeper() {
    NotesWindow r;
    QVERIFY(OpenAdvanced(r));
    em::WipeBlock* block = Block(r);
    const qsizetype coverChecks = KeeperLines(r, em::keeper::kCheckPin).size();
    Type(r, Utf8(kPin), QStringLiteral("erase"));
    block->Button()->click();
    QCOMPARE(block->Note(), Utf8(wipe::kWrongWord));
    QVERIFY(block->PinField()->IsEmpty());
    QVERIFY(block->WordField()->text().isEmpty());
    QCOMPARE(KeeperLines(r, em::keeper::kCheckPin).size(), coverChecks);

    Type(r, Utf8(kPin), QStringLiteral("ERASE"));
    QTest::keyClick(block->WordField(), Qt::Key_Return);
    const QList<QJsonObject> checks = KeeperLines(r, em::keeper::kCheckPin);
    QCOMPARE(checks.size(), coverChecks + 1);
    QCOMPARE(checks.last().value(QStringLiteral("args")).toObject().value(QStringLiteral("pin")).toString(),
             Utf8(kPin));
    QVERIFY(r.order.contains(QStringLiteral("wipe_pin")));
    QVERIFY(block->PinField()->IsEmpty());
    QVERIFY(block->WordField()->text().isEmpty());
    QVERIFY(!block->Button()->isEnabled());
    QVERIFY(!block->WordField()->isEnabled());
    AnswerKeeper(r, em::keeper::kCheckPin, {{QStringLiteral("match"), true}});
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kWipeDevice).size(), 1);
    QCOMPARE(block->Note(), Utf8(wipe::kAsking));
    QVERIFY(Block(r) == block && block->isVisible());
    AnswerHaoma(r, {.request = haoma::wire::kWipeDevice,
                    .reply = haoma::wire::kDeviceWiping,
                    .payload = {{QStringLiteral("started"), true}}});
    QApplication::processEvents();
    QCOMPARE(block->Note(), Utf8(wipe::kStarted));
    QVERIFY(!block->Button()->isEnabled());
}

void WindowWipeTest::HiddenBlockForgetsBothAnswers() {
    NotesWindow r;
    QVERIFY(OpenAdvanced(r));
    Type(r, Utf8(kPin), QStringLiteral("ERASE"));
    QVERIFY(!Block(r)->PinField()->IsEmpty());
    ShowSection(r, sd::Section::Security);
    QVERIFY(!Block(r)->isVisible());
    QVERIFY(Block(r)->PinField()->IsEmpty());
    QVERIFY(Block(r)->WordField()->text().isEmpty());
}

void WindowWipeTest::DestroyNoticeOverTheMessengerOnly() {
    {
        NotesWindow r;
        QVERIFY(OpenAliceSettings(r));
        const QJsonObject push{{QStringLiteral("type"), nr::Word(haoma::wire::kDestroyDevice)},
                               {QStringLiteral("payload"),
                                QJsonObject{{QStringLiteral("reason"), QStringLiteral("the operator asked")}}}};
        r.core.dispatcher.OnHaomaFrame(QJsonDocument(push).toJson(QJsonDocument::Compact));
        QApplication::processEvents();
        QCOMPARE(r.window.DestroyNoticeText(), QStringLiteral("This device is being erased: the operator asked"));
        QCOMPARE(KeeperLines(r, em::keeper::kErase).size(), 1);
        auto* timer = r.window.findChild<QTimer*>(QStringLiteral("destroyNoticeTimer"));
        QVERIFY(timer != nullptr && timer->isActive());
        QCOMPARE(timer->interval(), wipe::kDestroyNoticeMs);
        Lock(r, "hard-lock");
        QApplication::processEvents();
        QVERIFY(!r.window.DestroyNoticeText().isEmpty());
        r.core.dispatcher.OnAction(em::Source::System, em::system_events::kCloseWindow);
        QApplication::processEvents();
        QVERIFY(r.window.DestroyNoticeText().isEmpty());
        QVERIFY(!timer->isActive());
    }
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    r.window.hide();
    const QJsonObject push{{QStringLiteral("type"), nr::Word(haoma::wire::kDestroyDevice)},
                           {QStringLiteral("payload"), QJsonObject{}}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(push).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
    QVERIFY(r.window.DestroyNoticeText().isEmpty());
    QCOMPARE(KeeperLines(r, em::keeper::kErase).size(), 1);
}

void WindowWipeTest::PanicOffersSelfDestruct() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Security);
    QComboBox* panic = Choice(r, sd::kPanicActionKey);
    QVERIFY(panic->findText(QStringLiteral("self-destruct")) >= 0);
}

void WindowWipeTest::SelfDestructNeedsTheConsent() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Security);
    QComboBox* panic = Choice(r, sd::kPanicActionKey);
    const QString saved = panic->currentText();
    QVERIFY(saved != QStringLiteral("self-destruct"));
    Pick(panic, QStringLiteral("self-destruct"));
    QApplication::processEvents();
    em::PanicConsentDialog* dialog = Page(r)->Consent();
    QVERIFY(dialog != nullptr && dialog->isVisible());
    QCOMPARE(panic->currentText(), saved);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QVERIFY(dialog->CancelButton()->isDefault());

    const qsizetype coverChecks = KeeperLines(r, em::keeper::kCheckPin).size();
    dialog->PinField()->setFocus();
    QTest::keyClicks(dialog->PinField(), QStringLiteral("11111"));
    dialog->TurnOnButton()->click();
    QCOMPARE(KeeperLines(r, em::keeper::kCheckPin).size(), coverChecks + 1);
    QVERIFY(r.order.contains(QStringLiteral("consent_pin")));
    QVERIFY(dialog->PinField()->IsEmpty());
    QVERIFY(!dialog->TurnOnButton()->isEnabled());
    AnswerKeeper(r, em::keeper::kCheckPin, {{QStringLiteral("match"), false}});
    QApplication::processEvents();
    QCOMPARE(dialog->Note(), Utf8(em::panic_consent::kWrongPin));
    QVERIFY(dialog->isVisible() && dialog->TurnOnButton()->isEnabled());
    QCOMPARE(Count(r), QStringLiteral("No changes"));

    QTest::keyClicks(dialog->PinField(), Utf8(kPin));
    dialog->TurnOnButton()->click();
    AnswerKeeper(r, em::keeper::kCheckPin, {{QStringLiteral("match"), true}});
    QApplication::processEvents();
    QVERIFY(Page(r)->Consent() == nullptr || !Page(r)->Consent()->isVisible());
    QCOMPARE(panic->currentText(), QStringLiteral("self-destruct"));
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    QVERIFY(panic->isVisible());
}

void WindowWipeTest::ConsentCancelChangesNothing() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Security);
    QComboBox* panic = Choice(r, sd::kPanicActionKey);
    const QString saved = panic->currentText();
    Pick(panic, QStringLiteral("self-destruct"));
    QApplication::processEvents();
    em::PanicConsentDialog* dialog = Page(r)->Consent();
    QVERIFY(dialog != nullptr);
    dialog->CancelButton()->click();
    QApplication::processEvents();
    QCOMPARE(r.core.store.panicConsent.step, em::ConsentStep::Closed);
    QCOMPARE(panic->currentText(), saved);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    Pick(panic, QStringLiteral("self-destruct"));
    QApplication::processEvents();
    QVERIFY(Page(r)->Consent() != nullptr && Page(r)->Consent()->isVisible());
    QVERIFY(Page(r)->Consent()->Note().isEmpty());
}

const Area kArea{&MakeArea<WindowWipeTest>};

}  

#include "window_wipe_test.moc"
