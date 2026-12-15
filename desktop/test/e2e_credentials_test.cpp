
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <cstdint>

#include "src/core/settings_draft.h"
#include "src/ui/messenger/security_dialogs.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/passphrase_field.h"
#include "test/e2e_rig.h"

namespace e2e_rig {

namespace {

constexpr QLatin1StringView kNewPin{"2580"};
constexpr QLatin1StringView kNewPassphrase{"e2e new passphrase"};
constexpr QLatin1StringView kTorPassword{"e2e \"tor\" password"};

desktop::SettingsPage* OpenSettingsPage(App& app) {
    auto* button = app.window().findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"));
    if (button == nullptr) {
        return nullptr;
    }
    button->click();
    const bool read = QTest::qWaitFor(
        [&app] { return app.state().settings.vaultFieldsRead || app.state().session.keeperGone; }, kKeeperWaitMs);
    return read ? app.window().findChild<desktop::SettingsPage*>() : nullptr;
}

desktop::SecurityDialog* OpenAction(desktop::SettingsPage* page, const QString& label) {
    for (QPushButton* button : page->findChildren<QPushButton*>(QStringLiteral("settingsAction"))) {
        if (button->text() == label) {
            button->click();
            return page->OpenSecurityDialog();
        }
    }
    return nullptr;
}

void TypeInto(QWidget* dialog, const char* field, const QString& text) {
    auto* made = dialog->findChild<desktop::PassphraseField*>(QLatin1StringView(field));
    QVERIFY(made != nullptr);
    made->setFocus();
    QTest::keyClicks(made, text);
}

QString SaveAndWait(App& app, desktop::SettingsPage* page, desktop::SecurityDialog* dialog) {
    dialog->findChild<QPushButton*>(QStringLiteral("securitySave"))->click();
    auto* reason = dialog->findChild<QLabel*>(QStringLiteral("securityReason"));
    const bool ended = QTest::qWaitFor(
        [&app, page, reason] {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return page->OpenSecurityDialog() == nullptr || !reason->text().isEmpty() ||
                   app.state().session.keeperGone;
        },
        kUnlockWaitMs);
    if (!ended) {
        return QStringLiteral("no answer");
    }
    return page->OpenSecurityDialog() == nullptr ? QString() : reason->text();
}

template <typename Control>
Control* Keyed(desktop::SettingsPage* page, const char* name, QLatin1StringView key) {
    for (Control* control : page->findChildren<Control*>(QLatin1StringView(name))) {
        if (control->property("key").toString() == key) {
            return control;
        }
    }
    return nullptr;
}

desktop::screens::Screen ArmAndPin(App& app, QKeyCombination keys, const QString& pin) {
    auto* search = app.window().findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QTest::keyClick(search, keys.key(), keys.keyboardModifiers());
    if (app.state().lock.screen != desktop::screens::Screen::Armed) {
        return app.state().lock.screen;
    }
    QTest::keyClicks(search, pin);
    QTest::keyClick(search, Qt::Key_Return);
    static_cast<void>(QTest::qWaitFor(
        [&app] { return app.state().lock.pinChecks == 0 || app.state().session.keeperGone; }, kKeeperWaitMs));
    return app.state().lock.screen;
}

}  

void E2eTest::Credentials() {
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    {
        App app(Qapp(), paths_, *keeper);
        EndOnReturn end(app);
        PinOpensPassphraseWindow(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        ToMessenger(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        desktop::SettingsPage* page = OpenSettingsPage(app);
        QVERIFY2(page != nullptr, qPrintable(QStringLiteral("Settings with the vault fields: ") + Seen(app)));

        desktop::SecurityDialog* dialog = OpenAction(page, QStringLiteral("Unlock keys…"));
        QVERIFY(dialog != nullptr);
        dialog->findChild<desktop::KeysField*>(QStringLiteral("securityKeys"))
            ->SetKeys(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_K));
        QCOMPARE(SaveAndWait(app, page, dialog), QString());
        QCOMPARE(app.state().lock.armKeys, QStringLiteral("Ctrl+Alt+K"));

        QVERIFY(!app.state().settings.torPasswordSet);
        dialog = OpenAction(page, QStringLiteral("Change password override…"));
        QVERIFY(dialog != nullptr);
        TypeInto(dialog, "securityNew", kTorPassword);
        QCOMPARE(SaveAndWait(app, page, dialog), QString());
        QVERIFY2(app.state().settings.torPasswordSet, "write_tor_password says the vault holds it");

        auto* preset = Keyed<QComboBox>(page, "settingsChoice", QLatin1StringView("threat_profile"));
        auto* body = Keyed<QCheckBox>(page, "settingsSwitch", QLatin1StringView("notify_show_body"));
        QVERIFY(preset != nullptr && preset->isEnabled() && body != nullptr);
        emit preset->activated(preset->findText(QStringLiteral("People at home")));
        QVERIFY(!body->isChecked());
        body->click();
        page->findChild<QPushButton*>(QStringLiteral("settingsSave"))->click();
        const bool saved = QTest::qWaitFor(
            [&app] {
                return !desktop::settings_draft::Waiting(app.state().drafts.settings) || app.state().session.keeperGone;
            },
            kHaomaWaitMs);
        const desktop::SettingsDraft& draft = app.state().drafts.settings;
        QVERIFY2(saved && draft.fields.isEmpty() && draft.refused.isEmpty(),
                 qPrintable(QStringLiteral("every part saved; reasons: ") + QStringList(draft.refused.keys()).join(u',') +
                            QStringLiteral(" ") + Seen(app)));
        const QJsonObject& fields = app.state().settings.vaultFields;
        constexpr int kDomesticValidity = 86400;
        constexpr std::uint64_t kWeek = 7ULL * 24 * 3600;
        QCOMPARE(fields.value(QStringLiteral("threat_profile")).toString(), QStringLiteral("domestic"));
        QCOMPARE(fields.value(QStringLiteral("pin_validity_sec")).toInt(), kDomesticValidity);
        QVERIFY(fields.value(QStringLiteral("notify_show_body")).toBool());
        QCOMPARE(app.state().settings.defaultRetentionSec, kWeek);

        dialog = OpenAction(page, QStringLiteral("Change PIN…"));
        QVERIFY(dialog != nullptr);
        TypeInto(dialog, "securityCurrent", QStringLiteral("11111"));
        TypeInto(dialog, "securityNew", kNewPin);
        TypeInto(dialog, "securityRepeat", kNewPin);
        QCOMPARE(SaveAndWait(app, page, dialog), QStringLiteral("The current PIN is wrong."));
        auto* current = dialog->findChild<desktop::PassphraseField*>(QStringLiteral("securityCurrent"));
        current->Clear();
        TypeInto(dialog, "securityCurrent", kFactoryPin);
        QCOMPARE(SaveAndWait(app, page, dialog), QString());
        QVERIFY2(app.state().settings.actionAnswerVaultCopy, "the vault's copy of the PIN was updated");

        dialog = OpenAction(page, QStringLiteral("Change passphrase…"));
        QVERIFY(dialog != nullptr);
        TypeInto(dialog, "securityCurrent", kDefaultPassphrase);
        TypeInto(dialog, "securityNew", kNewPassphrase);
        TypeInto(dialog, "securityRepeat", kNewPassphrase);
        QCOMPARE(SaveAndWait(app, page, dialog), QString());
        QCOMPARE(app.state().lock.screen, desktop::screens::Screen::Messenger);

        app.window().activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&app.window()));
        QuitAndWait(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        EndsCleanly(app, end);
        if (QTest::currentTestFailed()) {
            return;
        }
    }

    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    app.Start();
    const bool started = QTest::qWaitFor(
        [&app] { return !app.state().lock.mode.isEmpty() || app.state().session.keeperGone; }, kKeeperWaitMs);
    QVERIFY2(started && app.state().lock.armKeys == QStringLiteral("Ctrl+Alt+K"),
             qPrintable(QStringLiteral("started brings the saved arm keys: ") + Seen(app)));
    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));
    auto* search = app.window().findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QTest::keyClick(search, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY2(app.state().lock.screen == desktop::screens::Screen::Cover,
             qPrintable(QStringLiteral("Ctrl+Shift+L no longer arms: ") + Seen(app)));
    QCOMPARE(ArmAndPin(app, Qt::CTRL | Qt::ALT | Qt::Key_K, kFactoryPin), desktop::screens::Screen::Cover);
    QCOMPARE(app.state().lock.pinChecks, 0);
    QCOMPARE(ArmAndPin(app, Qt::CTRL | Qt::ALT | Qt::Key_K, kNewPin), desktop::screens::Screen::PassphraseWindow);
    const auto answered = [&app] {
        return QTest::qWaitFor(
            [&app] {
                return app.state().lock.screen != desktop::screens::Screen::Unlocking || app.state().session.keeperGone;
            },
            kUnlockWaitMs);
    };
    TypePassphrase(app, kDefaultPassphrase);
    QVERIFY2(answered() && app.state().lock.screen == desktop::screens::Screen::PassphraseWindow,
             qPrintable(QStringLiteral("the old passphrase is wrong: ") + Seen(app)));
    TypePassphrase(app, kNewPassphrase);
    QVERIFY2(answered() && app.state().lock.screen == desktop::screens::Screen::Messenger,
             qPrintable(QStringLiteral("the new passphrase opens the messenger: ") + Seen(app)));
    QVERIFY2(OpenSettingsPage(app) != nullptr && app.state().settings.torPasswordSet,
             qPrintable(QStringLiteral("read_settings says the vault holds the Tor password: ") + Seen(app)));
    QCOMPARE(desktop::settings_draft::PresetStatus(app.state()), QStringLiteral("People at home — changed since"));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

}  
