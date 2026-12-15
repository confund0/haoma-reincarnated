
#include <QElapsedTimer>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>

#include <string_view>

#include "src/core/settings_draft.h"
#include "src/ui/messenger/security_dialogs.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/passphrase_field.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

class WindowSecurityTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void CredentialsGroupOpensEachDialog();
    void ChangePinSendsBothAndClosesWhenDone();
    void ChangePinVaultCopyNotUpdated();
    void ChangePassphraseRefusalStaysInTheDialog();
    void UnlockKeysChecksSavesAndTheCoverFollows();
    void LockClosesTheDialogAndDropsTheAnswer();
    void HandRigAnswersEveryAction();
    void KeysAnswerAtOnceInASeries();
    void OneEscapeCancels();
    void MessageMovesNothing();
    void TorPasswordDialogSendsAndCloses();
};

namespace {

namespace sd = em::settings_draft;

em::SettingsPage* Page(NotesWindow& r) { return r.window.findChild<em::SettingsPage*>(); }

bool OpenSecurity(NotesWindow& r, sd::Section shown = sd::Section::Security) {
    if (!OpenAlice(r) || OpenSettings(r) == nullptr) {
        return false;
    }
    const QList<QPushButton*> items = Page(r)->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
    for (qsizetype i = 0; i < static_cast<qsizetype>(sd::kSections.size()); ++i) {
        if (sd::kSections.at(static_cast<std::size_t>(i)) == shown) {
            items.at(i)->click();
        }
    }
    QApplication::processEvents();
    return true;
}

QPushButton* ActionButton(NotesWindow& r, const char* label) {
    for (QPushButton* button : Page(r)->findChildren<QPushButton*>(QStringLiteral("settingsAction"))) {
        if (button->text() == QString::fromUtf8(label)) {
            return button;
        }
    }
    return nullptr;
}

em::SecurityDialog* Open(NotesWindow& r, const char* label) {
    QPushButton* button = ActionButton(r, label);
    if (button == nullptr) {
        return nullptr;
    }
    button->click();
    QApplication::processEvents();
    return Page(r)->OpenSecurityDialog();
}

template <typename T>
T* In(QWidget* dialog, const char* name) {
    return dialog->findChild<T*>(QLatin1StringView(name));
}

void Type(QWidget* dialog, const char* field, const QString& text) {
    auto* made = In<em::PassphraseField>(dialog, field);
    made->setFocus();
    QTest::keyClicks(made, text);
}

QString Reason(QWidget* dialog) {
    auto* label = In<QLabel>(dialog, "securityReason");
    return label->isVisibleTo(dialog) ? label->text() : QString();
}

QPushButton* Save(QWidget* dialog) { return In<QPushButton>(dialog, "securitySave"); }
QPushButton* Cancel(QWidget* dialog) { return In<QPushButton>(dialog, "securityCancel"); }
bool Saving(QWidget* dialog) { return In<QLabel>(dialog, "securitySaving")->isVisibleTo(dialog); }

void Lock(NotesWindow& r, const char* mode) {
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QString::fromUtf8(mode)},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void Settle() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

}  

void WindowSecurityTest::CredentialsGroupOpensEachDialog() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QStringList labels;
    for (QPushButton* button : Page(r)->findChildren<QPushButton*>(QStringLiteral("settingsAction"))) {
        if (button->isVisibleTo(Page(r))) {
            labels.append(button->text());
        }
    }
    QCOMPARE(labels, (QStringList{QStringLiteral("Unlock keys…"), QStringLiteral("Change PIN…"),
                                  QStringLiteral("Change passphrase…")}));
    for (const char* label : {"Unlock keys…", "Change PIN…", "Change passphrase…"}) {
        QPointer<em::SecurityDialog> dialog = Open(r, label);
        QVERIFY2(dialog != nullptr, label);
        QVERIFY(dialog->isVisible());
        QVERIFY(dialog->isModal());
        Cancel(dialog)->click();
        Settle();
        QVERIFY2(dialog == nullptr, label);
        QVERIFY(Page(r)->OpenSecurityDialog() == nullptr);
    }
    QVERIFY(KeeperLines(r, em::keeper::kChangePin).isEmpty());
    QVERIFY(KeeperLines(r, em::keeper::kChangePassphrase).isEmpty());
    QVERIFY(KeeperLines(r, em::keeper::kWriteUnlockKeys).isEmpty());
}

void WindowSecurityTest::ChangePinSendsBothAndClosesWhenDone() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Change PIN…");
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Change PIN"));
    QVERIFY(!Save(dialog)->isEnabled());
    Type(dialog, "securityCurrent", QStringLiteral("78963"));
    Type(dialog, "securityNew", QStringLiteral("12a3"));
    QVERIFY(!Save(dialog)->isEnabled());
    QCOMPARE(In<em::PassphraseField>(dialog, "securityNew")->Text().View(), QByteArrayView("123"));
    Type(dialog, "securityNew", QStringLiteral("4"));
    Type(dialog, "securityRepeat", QStringLiteral("1235"));
    QCOMPARE(Reason(dialog), QStringLiteral("PINs don't match"));
    QVERIFY(!Save(dialog)->isEnabled());
    QTest::keyClick(In<em::PassphraseField>(dialog, "securityRepeat"), Qt::Key_Backspace);
    Type(dialog, "securityRepeat", QStringLiteral("4"));
    QCOMPARE(Reason(dialog), QString());
    QVERIFY(Save(dialog)->isEnabled());

    QTest::keyClick(In<em::PassphraseField>(dialog, "securityRepeat"), Qt::Key_Return);
    const QList<QJsonObject> sent = KeeperLines(r, em::keeper::kChangePin);
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("old"), QStringLiteral("78963")}, {QStringLiteral("new"), QStringLiteral("1234")}}));
    QVERIFY(Saving(dialog));
    QVERIFY(!Save(dialog)->isEnabled() && !Cancel(dialog)->isEnabled());
    QVERIFY(!In<em::PassphraseField>(dialog, "securityCurrent")->isEnabled());
    QTest::keyClick(dialog, Qt::Key_Escape);
    QVERIFY(dialog->isVisible());

    AnswerKeeper(r, em::keeper::kChangePin, {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("wrong_pin")}});
    QCOMPARE(Reason(dialog), QStringLiteral("The current PIN is wrong."));
    QVERIFY(!Saving(dialog));
    QVERIFY(Save(dialog)->isEnabled() && Cancel(dialog)->isEnabled());
    QVERIFY(In<em::PassphraseField>(dialog, "securityCurrent")->isEnabled());

    Save(dialog)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kChangePin).size(), 2);
    AnswerKeeper(r, em::keeper::kChangePin, {{QStringLiteral("vault_copy"), true}});
    Settle();
    QVERIFY(dialog == nullptr);
}

void WindowSecurityTest::ChangePinVaultCopyNotUpdated() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Change PIN…");
    QVERIFY(dialog != nullptr);
    Type(dialog, "securityCurrent", QStringLiteral("78963"));
    Type(dialog, "securityNew", QStringLiteral("2468"));
    Type(dialog, "securityRepeat", QStringLiteral("2468"));
    Save(dialog)->click();
    AnswerKeeper(r, em::keeper::kChangePin, {{QStringLiteral("vault_copy"), false}});
    Settle();
    QVERIFY(dialog != nullptr);
    QCOMPARE(Reason(dialog), QStringLiteral("PIN changed; the vault's copy was not updated."));
    QVERIFY(!Save(dialog)->isVisibleTo(dialog));
    QCOMPARE(Cancel(dialog)->text(), QStringLiteral("Close"));
    QVERIFY(!In<em::PassphraseField>(dialog, "securityNew")->isEnabled());
    Cancel(dialog)->click();
    Settle();
    QVERIFY(dialog == nullptr);
}

void WindowSecurityTest::ChangePassphraseRefusalStaysInTheDialog() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Change passphrase…");
    QVERIFY(dialog != nullptr);
    QVERIFY(In<QLabel>(dialog, "securityWarning")->text().contains(QStringLiteral("<b>Master vault key</b>")));
    QCOMPARE(In<QLabel>(dialog, "securityWarning")->property("status").toString(), QStringLiteral("warn"));
    QVERIFY(In<QLabel>(dialog, "settingsInfo")->text().startsWith(QStringLiteral("Default passphrase is")));
    Type(dialog, "securityCurrent", QStringLiteral("old one"));
    Type(dialog, "securityNew", QStringLiteral("new one"));
    QVERIFY(!Save(dialog)->isEnabled());
    Type(dialog, "securityRepeat", QStringLiteral("new on"));
    QCOMPARE(Reason(dialog), QStringLiteral("Passphrases don't match"));
    Type(dialog, "securityRepeat", QStringLiteral("e"));
    Save(dialog)->click();
    const QList<QJsonObject> sent = KeeperLines(r, em::keeper::kChangePassphrase);
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("old"), QStringLiteral("old one")}, {QStringLiteral("new"), QStringLiteral("new one")}}));
    const em::screens::Screen screen = r.core.store.lock.screen;
    AnswerKeeper(r, em::keeper::kChangePassphrase,
                 {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("wrong_passphrase")}});
    QCOMPARE(Reason(dialog), QStringLiteral("The current passphrase is wrong."));
    QCOMPARE(r.core.store.lock.screen, screen);
    QVERIFY(r.core.store.lock.refusedVerb.isEmpty());
    Save(dialog)->click();
    AnswerKeeper(r, em::keeper::kChangePassphrase, {});
    Settle();
    QVERIFY(dialog == nullptr);
}

void WindowSecurityTest::UnlockKeysChecksSavesAndTheCoverFollows() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    auto* arm = r.window.findChild<QShortcut*>(QStringLiteral("coverArmKeys"));
    QVERIFY(arm != nullptr);
    QCOMPARE(arm->key(), QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    for (const QAction* action : r.window.findChildren<QAction*>()) {
        QVERIFY2(!action->shortcuts().contains(arm->key()), qPrintable(action->text()));
    }
    QVERIFY(!arm->isEnabled());
    QPointer<em::SecurityDialog> dialog = Open(r, "Unlock keys…");
    QVERIFY(dialog != nullptr);
    auto* edit = In<em::KeysField>(dialog, "securityKeys");
    QCOMPARE(edit->Keys(), QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    QVERIFY(!Save(dialog)->isEnabled());
    edit->SetKeys(QKeySequence(QStringLiteral("Shift+K")));
    QCOMPARE(Reason(dialog), QStringLiteral("Use Ctrl, Alt or Meta with a key."));
    QVERIFY(!Save(dialog)->isEnabled());
    edit->SetKeys(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by Search all notes."));
    edit->SetKeys(QKeySequence(QStringLiteral("Ctrl+Shift+P")));
    QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by Panic."));
    edit->SetKeys(QKeySequence(QStringLiteral("Ctrl+Shift+U")));
    QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by the input method."));
    QVERIFY(!edit->testAttribute(Qt::WA_InputMethodEnabled));
    edit->SetKeys(QKeySequence(QStringLiteral("Alt+V")));
    QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by the View menu."));
    QVERIFY(!Save(dialog)->isEnabled());
    edit->SetKeys(QKeySequence(QStringLiteral("Ctrl+Alt+K")));
    QCOMPARE(Reason(dialog), QString());
    QVERIFY(Save(dialog)->isEnabled());
    Save(dialog)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteUnlockKeys).last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("arm_keys"), QStringLiteral("Ctrl+Alt+K")}}));
    QVERIFY(Saving(dialog));
    AnswerKeeper(r, em::keeper::kWriteUnlockKeys, {{QStringLiteral("arm_keys"), QStringLiteral("Ctrl+Alt+K")}});
    Settle();
    QVERIFY(dialog == nullptr);
    QCOMPARE(arm->key(), QKeySequence(QStringLiteral("Ctrl+Alt+K")));

    dialog = Open(r, "Unlock keys…");
    QVERIFY(dialog != nullptr);
    edit = In<em::KeysField>(dialog, "securityKeys");
    QCOMPARE(edit->Keys(), QKeySequence(QStringLiteral("Ctrl+Alt+K")));
    edit->SetKeys(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    Save(dialog)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteUnlockKeys).last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("arm_keys"), QString()}}));
    AnswerKeeper(r, em::keeper::kWriteUnlockKeys, {{QStringLiteral("arm_keys"), QString()}});
    Settle();
    QCOMPARE(arm->key(), QKeySequence(QStringLiteral("Ctrl+Shift+L")));
}

void WindowSecurityTest::LockClosesTheDialogAndDropsTheAnswer() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Change passphrase…");
    QVERIFY(dialog != nullptr);
    Type(dialog, "securityCurrent", QStringLiteral("a"));
    Type(dialog, "securityNew", QStringLiteral("b"));
    Type(dialog, "securityRepeat", QStringLiteral("b"));
    Save(dialog)->click();
    Lock(r, "soft-lock");
    QVERIFY(dialog == nullptr);
    QVERIFY(Page(r) == nullptr);
    AnswerKeeper(r, em::keeper::kChangePassphrase, {});
    Settle();
    QCOMPARE(r.core.store.settings.actionAnswerId, KeeperLines(r, em::keeper::kChangePassphrase).last().value(QStringLiteral("id")).toString());
}

void WindowSecurityTest::HandRigAnswersEveryAction() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    SettingsStub stub;
    AnswerSettings(r, stub);
    QPointer<em::SecurityDialog> dialog = Open(r, "Change PIN…");
    QVERIFY(dialog != nullptr);
    Type(dialog, "securityCurrent", QStringLiteral("1111"));
    Type(dialog, "securityNew", QStringLiteral("2468"));
    Type(dialog, "securityRepeat", QStringLiteral("2468"));
    Save(dialog)->click();
    AnswerSettings(r, stub);
    QCOMPARE(Reason(dialog), QStringLiteral("The current PIN is wrong."));
    In<em::PassphraseField>(dialog, "securityCurrent")->Clear();
    Type(dialog, "securityCurrent", QStringLiteral("78963"));
    Save(dialog)->click();
    AnswerSettings(r, stub);
    Settle();
    QVERIFY(dialog == nullptr);
    QCOMPARE(stub.pin, QStringLiteral("2468"));

    dialog = Open(r, "Change passphrase…");
    Type(dialog, "securityCurrent", QStringLiteral("good-girls-go-to-heaven"));
    Type(dialog, "securityNew", QStringLiteral("x"));
    Type(dialog, "securityRepeat", QStringLiteral("x"));
    Save(dialog)->click();
    AnswerSettings(r, stub);
    Settle();
    QVERIFY(dialog == nullptr);

    dialog = Open(r, "Unlock keys…");
    In<em::KeysField>(dialog, "securityKeys")->SetKeys(QKeySequence(QStringLiteral("Alt+U")));
    Save(dialog)->click();
    AnswerSettings(r, stub);
    Settle();
    QVERIFY(dialog == nullptr);
    QCOMPARE(r.core.store.lock.armKeys, QStringLiteral("Alt+U"));
}

void WindowSecurityTest::KeysAnswerAtOnceInASeries() {
    constexpr int kPauseMs = 333;
    constexpr qint64 kAtOnceMs = 100;
    constexpr int kRounds = 3;
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Unlock keys…");
    QVERIFY(dialog != nullptr);
    auto* edit = In<em::KeysField>(dialog, "securityKeys");
    edit->setFocus();
    const Qt::KeyboardModifiers held = Qt::ControlModifier | Qt::ShiftModifier;
    for (int round = 0; round < kRounds; ++round) {
        for (const Qt::Key key : {Qt::Key_P, Qt::Key_O, Qt::Key_U, Qt::Key_Z}) {
            QElapsedTimer took;
            took.start();
            QTest::keyClick(edit, key, held);
            const qint64 ms = took.elapsed();
            QVERIFY2(ms < kAtOnceMs, qPrintable(QStringLiteral("round %1: %2 ms").arg(round).arg(ms)));
            QCOMPARE(edit->Keys(), QKeySequence(QKeyCombination(held, key)));
            if (key == Qt::Key_P) {
                QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by Panic."));
            } else if (key == Qt::Key_U) {
                QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by the input method."));
            }
            QTest::qWait(kPauseMs);
        }
    }
    constexpr int kFlood = 5;
    for (int i = 0; i < kFlood; ++i) {
        for (const Qt::Key key : {Qt::Key_P, Qt::Key_O, Qt::Key_U, Qt::Key_Z}) {
            QTest::keyPress(edit, Qt::Key_Control, Qt::ControlModifier);
            QTest::keyPress(edit, Qt::Key_Shift, held);
            QCOMPARE(edit->Keys().isEmpty(), false);
            QTest::keyClick(edit, key, held);
            QCOMPARE(edit->Keys(), QKeySequence(QKeyCombination(held, key)));
            QCOMPARE(edit->text(), QKeySequence(QKeyCombination(held, key)).toString(QKeySequence::NativeText));
            if (key == Qt::Key_P) {
                QCOMPARE(Reason(dialog), QStringLiteral("These keys are taken by Panic."));
            }
        }
    }
    QVERIFY(dialog->isVisible());
}

void WindowSecurityTest::OneEscapeCancels() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Unlock keys…");
    QVERIFY(dialog != nullptr);
    auto* edit = In<em::KeysField>(dialog, "securityKeys");
    edit->setFocus();
    QTest::keyClick(edit, Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
    QTest::keyClick(edit, Qt::Key_Escape);
    Settle();
    QVERIFY(dialog == nullptr);

    dialog = Open(r, "Change PIN…");
    QVERIFY(dialog != nullptr);
    Type(dialog, "securityCurrent", QStringLiteral("12"));
    QTest::keyClick(In<em::PassphraseField>(dialog, "securityCurrent"), Qt::Key_Escape);
    Settle();
    QVERIFY(dialog == nullptr);
    QVERIFY(KeeperLines(r, em::keeper::kWriteUnlockKeys).isEmpty());
    QVERIFY(KeeperLines(r, em::keeper::kChangePin).isEmpty());
}

void WindowSecurityTest::MessageMovesNothing() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r));
    QPointer<em::SecurityDialog> dialog = Open(r, "Change PIN…");
    QVERIFY(dialog != nullptr);
    QApplication::processEvents();
    const auto layout = [&dialog] {
        QList<QRect> places{dialog->rect()};
        for (const char* name : {"securityCurrent", "securityNew", "securityRepeat"}) {
            places << In<em::PassphraseField>(dialog, name)->geometry();
        }
        return places;
    };
    const QList<QRect> before = layout();
    const auto fits = [&dialog] {
        const auto* line = In<QLabel>(dialog, "securityReason");
        return line->fontMetrics().horizontalAdvance(line->text()) <= line->width();
    };
    Type(dialog, "securityCurrent", QStringLiteral("78963"));
    Type(dialog, "securityNew", QStringLiteral("1234"));
    Type(dialog, "securityRepeat", QStringLiteral("1235"));
    QApplication::processEvents();
    QCOMPARE(Reason(dialog), QStringLiteral("PINs don't match"));
    QCOMPARE(layout(), before);
    QTest::keyClick(In<em::PassphraseField>(dialog, "securityRepeat"), Qt::Key_Backspace);
    Type(dialog, "securityRepeat", QStringLiteral("4"));
    Save(dialog)->click();
    QApplication::processEvents();
    QVERIFY(Saving(dialog));
    QCOMPARE(layout(), before);
    AnswerKeeper(r, em::keeper::kChangePin,
                 {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("restore_pending")}});
    QApplication::processEvents();
    QCOMPARE(Reason(dialog), QStringLiteral("A restore did not finish. Nothing changed."));
    QVERIFY(fits());
    QCOMPARE(layout(), before);
    Save(dialog)->click();
    AnswerKeeper(r, em::keeper::kChangePin, {{QStringLiteral("vault_copy"), false}});
    QApplication::processEvents();
    QCOMPARE(Reason(dialog), QStringLiteral("PIN changed; the vault's copy was not updated."));
    QVERIFY(fits());
    QCOMPARE(layout(), before);
}

void WindowSecurityTest::TorPasswordDialogSendsAndCloses() {
    NotesWindow r;
    QVERIFY(OpenSecurity(r, sd::Section::Tor));
    const auto status = [&r] {
        QStringList lines;
        for (QLabel* label : Page(r)->findChildren<QLabel*>()) {
            if (label->isVisibleTo(Page(r)) && label->text().startsWith(QStringLiteral("Password override"))) {
                lines.append(label->text());
            }
        }
        return lines;
    };
    QCOMPARE(status(), QStringList{QStringLiteral("Password override: not set.")});
    QPointer<em::SecurityDialog> dialog = Open(r, "Change password override…");
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Change Tor password"));
    auto* field = In<em::PassphraseField>(dialog, "securityNew");
    QVERIFY(field->IsEmpty());
    QVERIFY(Save(dialog)->isEnabled());
    Type(dialog, "securityNew", QStringLiteral("p\"w"));
    Save(dialog)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteTorPassword).size(), 1);
    QCOMPARE(KeeperLines(r, em::keeper::kWriteTorPassword).last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("password"), QStringLiteral("p\"w")}}));
    QVERIFY(Saving(dialog));
    QVERIFY(!field->isEnabled());

    AnswerKeeper(r, em::keeper::kWriteTorPassword,
                 {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("invalid_value")}});
    QCOMPARE(Reason(dialog), QStringLiteral("At most 512 bytes, with no control character."));
    QVERIFY(field->isEnabled());
    Save(dialog)->click();
    AnswerKeeper(r, em::keeper::kWriteTorPassword, {{QStringLiteral("tor_password_set"), true}});
    Settle();
    QVERIFY(dialog == nullptr);
    QCOMPARE(status().size(), 1);
    QVERIFY(status().first().startsWith(QStringLiteral("Password override: set, and not used")));
}

namespace {
const Area kArea{&MakeArea<WindowSecurityTest>};
}  

}  

#include "window_security_test.moc"
