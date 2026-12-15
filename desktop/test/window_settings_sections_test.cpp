
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>

#include <algorithm>
#include <initializer_list>
#include <limits>

#include "src/core/settings_draft.h"
#include "test/window_rig.h"
#include "test/window_settings_page_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

class WindowSettingsSectionsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void SecurityShowsAndSavesItsFields();
    void SavedValuesOffTheListShowAsTheyAre();
    void FilesShowChooseAndClearTheFolders();
    void FolderDialogGoesAtALock();
    void AdvancedSwitchesTheLinkChooser();
    void TorShowsItsStatusInThePhonesGroups();
    void PresetPickFillsSecurityAndSaves();
};

void WindowSettingsSectionsTest::SecurityShowsAndSavesItsFields() {
    constexpr int kTimeout = 600;
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Security);
    QStringList titles;
    for (QLabel* label : Page(r)->findChildren<QLabel*>()) {
        const QString name = label->objectName();
        if (label->isVisibleTo(Page(r)) && (name == QStringLiteral("settingsGroup") || name == QStringLiteral("settingsLabel"))) {
            titles.append(label->text());
        }
        if (label->text() == QStringLiteral("IDLE")) {
            QCOMPARE(label->accessibleName(), QStringLiteral("Idle"));
        }
    }
    QCOMPARE(titles, (QStringList{QStringLiteral("THREAT MODEL"), QStringLiteral("Who is after you?"),
                                  QStringLiteral("IDLE"), QStringLiteral("Idle action"),
                                  QStringLiteral("Idle timeout (seconds)"), QStringLiteral("PIN"),
                                  QStringLiteral("PIN validity (seconds, 0 = no escalation)"), QStringLiteral("PANIC"),
                                  QStringLiteral("Panic action"), QStringLiteral("CREDENTIALS")}));
    QComboBox* idle = Choice(r, sd::kIdleActionKey);
    QComboBox* panic = Choice(r, sd::kPanicActionKey);
    QSpinBox* timeout = Seconds(r, sd::kIdleTimeoutKey);
    QCOMPARE(idle->currentText(), QStringLiteral("soft-lock"));
    QCOMPARE(panic->currentText(), QStringLiteral("safe-lock"));
    QCOMPARE(panic->count(), static_cast<int>(sd::kPanicActions.size()));
    QCOMPARE(timeout->value(), kStubIdleSeconds);
    QCOMPARE(Seconds(r, sd::kPinValidityKey)->value(), 0);
    QVERIFY(idle->isEnabled() && timeout->isEnabled());

    for (QWidget* control : std::initializer_list<QWidget*>{idle, timeout, Levels(r)}) {
        QVERIFY(!control->hasFocus());
        WheelDown(control);
    }
    QCOMPARE(idle->currentText(), QStringLiteral("soft-lock"));
    QCOMPARE(timeout->value(), kStubIdleSeconds);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    timeout->setFocus();
    WheelDown(timeout);
    QCOMPARE(timeout->value(), kStubIdleSeconds - 1);
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    Reset(r, nr::Word(sd::kIdleTimeoutKey))->click();

    Pick(idle, QStringLiteral("hard-lock"));
    Pick(panic, QStringLiteral("soft-lock"));
    timeout->setFocus();
    timeout->selectAll();
    QTest::keyClicks(timeout, QString::number(kTimeout));
    QCOMPARE(timeout->value(), kTimeout);
    QCOMPARE(Count(r), QStringLiteral("3 changes"));
    QVERIFY(Marked(r));
    QCOMPARE(Reset(r, nr::Word(sd::kIdleActionKey))->toolTip(), QStringLiteral("Saved: soft-lock"));
    QCOMPARE(Reset(r, nr::Word(sd::kIdleTimeoutKey))->toolTip(), QStringLiteral("Saved: %1").arg(kStubIdleSeconds));
    QCOMPARE(Reset(r, nr::Word(sd::kPanicActionKey))->toolTip(), QStringLiteral("Saved: safe-lock"));

    SaveButton(r)->click();
    const QList<QJsonObject> writes = KeeperLines(r, em::keeper::kWriteSettings);
    QCOMPARE(writes.size(), 1);
    const QJsonObject written = writes.last().value(QStringLiteral("args")).toObject().value(QStringLiteral("fields")).toObject();
    QCOMPARE(written, (QJsonObject{{nr::Word(sd::kIdleActionKey), QStringLiteral("hard-lock")},
                                   {nr::Word(sd::kIdleTimeoutKey), kTimeout},
                                   {nr::Word(sd::kPanicActionKey), QString()}}));
    QVERIFY(!idle->isEnabled() && !timeout->isEnabled());
    QJsonObject saved = StubVaultFields();
    for (auto it = written.begin(); it != written.end(); ++it) {
        saved.insert(it.key(), it.value());
    }
    SaveWrite(r, saved);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QCOMPARE(idle->currentText(), QStringLiteral("hard-lock"));
    QCOMPARE(panic->currentText(), QStringLiteral("soft-lock"));
    QCOMPARE(timeout->value(), kTimeout);
    QVERIFY(idle->isEnabled() && timeout->isEnabled());
}

void WindowSettingsSectionsTest::SavedValuesOffTheListShowAsTheyAre() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Security);
    QComboBox* panic = Choice(r, sd::kPanicActionKey);
    QSpinBox* timeout = Seconds(r, sd::kIdleTimeoutKey);
    const auto count = static_cast<int>(sd::kPanicActions.size());
    QJsonObject fields = StubVaultFields();
    fields.insert(nr::Word(sd::kPanicActionKey), QStringLiteral("a-later-action"));
    fields.remove(nr::Word(sd::kIdleTimeoutKey));
    constexpr qint64 kPastInt = 3'000'000'000;
    fields.insert(nr::Word(sd::kPinValidityKey), kPastInt);
    Switch(r, ShowBody())->click();
    SaveButton(r)->click();
    fields.insert(ShowBody(), true);
    SaveWrite(r, fields);
    QCOMPARE(timeout->value(), sd::kDefaultIdleSeconds);
    QCOMPARE(Seconds(r, sd::kPinValidityKey)->value(), std::numeric_limits<int>::max());
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QCOMPARE(panic->count(), count + 1);
    QCOMPARE(panic->currentText(), QStringLiteral("a-later-action"));
    Pick(panic, QStringLiteral("hard-lock"));
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    QCOMPARE(Reset(r, nr::Word(sd::kPanicActionKey))->toolTip(), QStringLiteral("Saved: a-later-action"));
    QCOMPARE(panic->count(), count + 1);
    emit panic->activated(count);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    Switch(r, ShowBody())->click();
    SaveButton(r)->click();
    SaveWrite(r, StubVaultFields());
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QCOMPARE(panic->count(), count);
    QCOMPARE(panic->currentText(), QStringLiteral("safe-lock"));
    QCOMPARE(timeout->value(), kStubIdleSeconds);
}

void WindowSettingsSectionsTest::FilesShowChooseAndClearTheFolders() {
    const QString save = QStringLiteral("default_save_dir");
    const QString attach = QStringLiteral("default_attach_start_dir");
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Files);
    const auto folder = [&r](const QString& key) {
        return Keyed<QPushButton>(r, "settingsClearFolder", key)
            ->parentWidget()
            ->findChild<QLabel*>(QStringLiteral("settingsFolder"));
    };
    QCOMPARE(folder(save)->text(), QDir::toNativeSeparators(StubSaveDir()));
    QVERIFY(!folder(save)->property("empty").toBool());
    QCOMPARE(folder(attach)->text(), QStringLiteral("Not set"));
    QVERIFY(folder(attach)->property("empty").toBool());
    QVERIFY(Keyed<QPushButton>(r, "settingsClearFolder", save)->isEnabled());
    QVERIFY(!Keyed<QPushButton>(r, "settingsClearFolder", attach)->isEnabled());

    Keyed<QPushButton>(r, "settingsClearFolder", save)->click();
    QCOMPARE(folder(save)->text(), QStringLiteral("Not set"));
    QCOMPARE(Count(r), QStringLiteral("1 change"));

    Keyed<QPushButton>(r, "settingsChooseFolder", attach)->click();
    QApplication::processEvents();
    auto* dialog = r.window.findChild<QFileDialog*>(QStringLiteral("settingsFolderDialog"));
    QVERIFY(dialog != nullptr && dialog->isVisible());
    QVERIFY(dialog->testOption(QFileDialog::DontUseNativeDialog));
    QVERIFY(dialog->testOption(QFileDialog::ShowDirsOnly));
    QCOMPARE(dialog->fileMode(), QFileDialog::Directory);
    QCOMPARE(dialog->directory().absolutePath(), QDir::homePath());
    Keyed<QPushButton>(r, "settingsChooseFolder", save)->click();
    QCOMPARE(r.window.findChildren<QFileDialog*>().size(), 1);
    const QTemporaryDir picked;
    QVERIFY(picked.isValid());
    const QString path = QDir::cleanPath(picked.path());
    dialog->setDirectory(path);
    QDialog* asDialog = dialog;
    asDialog->accept();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(r.window.findChildren<QFileDialog*>().isEmpty());
    QCOMPARE(folder(attach)->text(), QDir::toNativeSeparators(path));
    QCOMPARE(Count(r), QStringLiteral("2 changes"));
    QVERIFY(Keyed<QPushButton>(r, "settingsClearFolder", attach)->isEnabled());
    QSettings qt(QSettings::UserScope, QStringLiteral("QtProject"));
    qt.beginGroup(QStringLiteral("FileDialog"));
    QVERIFY(qt.contains(QStringLiteral("lastVisited")));
    const QString kept = qt.value(QStringLiteral("history")).toStringList().join(QLatin1Char(' ')) +
                         QLatin1Char(' ') + qt.value(QStringLiteral("lastVisited")).toString();
    QVERIFY2(!kept.contains(path), qPrintable(kept));

    SaveButton(r)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteSettings).last().value(QStringLiteral("args")).toObject().value(
                 QStringLiteral("fields")),
             QJsonValue(QJsonObject{{save, QString()}, {attach, path}}));
}

void WindowSettingsSectionsTest::FolderDialogGoesAtALock() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Files);
    Keyed<QPushButton>(r, "settingsChooseFolder", QStringLiteral("default_attach_start_dir"))->click();
    QApplication::processEvents();
    QPointer<QFileDialog> dialog = r.window.findChild<QFileDialog*>(QStringLiteral("settingsFolderDialog"));
    QVERIFY(dialog != nullptr && dialog->isVisible());
    const QTemporaryDir shown;
    QVERIFY(shown.isValid());
    const QString path = QDir::cleanPath(shown.path());
    dialog->setDirectory(path);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(dialog != nullptr && !dialog->isVisible());
    emit dialog->fileSelected(path);
    QVERIFY(r.core.store.drafts.settings.fields.isEmpty());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog == nullptr);
    QSettings qt(QSettings::UserScope, QStringLiteral("QtProject"));
    qt.beginGroup(QStringLiteral("FileDialog"));
    QVERIFY(qt.contains(QStringLiteral("lastVisited")));
    const QString kept = qt.value(QStringLiteral("history")).toStringList().join(QLatin1Char(' ')) +
                         QLatin1Char(' ') + qt.value(QStringLiteral("lastVisited")).toString();
    QVERIFY2(!kept.contains(path), qPrintable(kept));
}

void WindowSettingsSectionsTest::AdvancedSwitchesTheLinkChooser() {
    const QString chooser = QStringLiteral("url_force_chooser");
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Advanced);
    QStringList titles;
    for (QLabel* label : Page(r)->findChildren<QLabel*>(QStringLiteral("settingsGroup"))) {
        if (label->isVisibleTo(Page(r))) {
            titles.append(label->text());
        }
    }
    QCOMPARE(titles,
             (QStringList{QStringLiteral("CALLS"), QStringLiteral("LINKS"), QStringLiteral("ERASE THIS DEVICE")}));
    QStringList infos;
    for (QLabel* label : Page(r)->findChildren<QLabel*>(QStringLiteral("settingsInfo"))) {
        if (label->isVisibleTo(Page(r))) {
            infos.append(label->text());
        }
    }
    QVERIFY(infos.contains(QStringLiteral("Pick the microphone, the speaker and the camera with the Devices button "
                                          "during a call. The system keeps the pick for the next call.")));
    QCheckBox* box = Switch(r, chooser);
    QCOMPARE(box->text(), QStringLiteral("Always choose how to open links"));
    QVERIFY(box->isChecked());
    box->click();
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    SaveButton(r)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteSettings).last().value(QStringLiteral("args")).toObject().value(
                 QStringLiteral("fields")),
             QJsonValue(QJsonObject{{chooser, false}}));
}

void WindowSettingsSectionsTest::TorShowsItsStatusInThePhonesGroups() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    ShowSection(r, sd::Section::Tor);
    em::SettingsPage* page = Page(r);
    QStringList shown;
    QList<int> tops;
    for (QLabel* label : page->findChildren<QLabel*>()) {
        const QString name = label->objectName();
        if (label->isVisibleTo(page) && (name == QStringLiteral("settingsGroup") || name == QStringLiteral("settingsInfo") ||
                                         name == QStringLiteral("settingsTorHead"))) {
            shown.append(label->text());
            tops.append(label->mapTo(page, QPoint()).y());
        }
    }
    QCOMPARE(shown, (QStringList{QStringLiteral("TOR AUTHENTICATION"), QStringLiteral("Embedded tor — cookie auth"),
                                 QStringLiteral("Password override: not set."), QStringLiteral("PRIVACY POSTURE"),
                                 QString::fromUtf8(sd::kInfos.back().text)}));
    QVERIFY(std::ranges::is_sorted(tops));
    QPushButton* action = nullptr;
    for (QPushButton* button : page->findChildren<QPushButton*>(QStringLiteral("settingsAction"))) {
        if (button->isVisibleTo(page)) {
            action = button;
        }
    }
    QVERIFY(action != nullptr);
    QCOMPARE(action->text(), QStringLiteral("Change password override…"));
    const int button = action->mapTo(page, QPoint()).y();
    QVERIFY(tops.at(2) < button && button < tops.at(3));
    auto* head = page->findChild<QLabel*>(QStringLiteral("settingsTorHead"));
    QCOMPARE(head->property("status").toString(), QStringLiteral("ok"));

    const auto line = [page] {
        for (QLabel* label : page->findChildren<QLabel*>(QStringLiteral("settingsInfo"))) {
            if (label->isVisibleTo(page) && label->text().startsWith(QStringLiteral("Password"))) {
                return label;
            }
        }
        return static_cast<QLabel*>(nullptr);
    };
    r.core.store.session.systemTor = true;
    page->Follow();
    QCOMPARE(head->text(), QStringLiteral("System tor — control-port password"));
    QVERIFY(line()->text().startsWith(QStringLiteral("Password: not set")));
    QCOMPARE(line()->property("status").toString(), QStringLiteral("warn"));
    r.core.store.settings.torPasswordSet = true;
    page->Follow();
    QCOMPARE(line()->text(), QStringLiteral("Password: configured."));
    QVERIFY(line()->property("status").toString().isEmpty());
    QVERIFY(!Marked(r));
}

void WindowSettingsSectionsTest::PresetPickFillsSecurityAndSaves() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    SettingsStub stub;
    stub.keeperSeen = r.core.outbox.keeper.size();
    stub.haomaSeen = r.core.outbox.haoma.size();
    ShowSection(r, sd::Section::Security);
    const auto shown = [&r](const QString& text) {
        const QList<QLabel*> labels = Page(r)->findChildren<QLabel*>(QStringLiteral("settingsHint"));
        return std::ranges::any_of(
            labels, [&r, &text](QLabel* label) { return label->isVisibleTo(Page(r)) && label->text() == text; });
    };
    QComboBox* preset = Choice(r, sd::kThreatProfileKey);
    QCOMPARE(preset->currentText(), QStringLiteral("No one"));
    QCOMPARE(preset->count(), static_cast<int>(sd::kPresets.size()));
    QVERIFY(shown(QStringLiteral("No one — changed since")));
    QVERIFY(shown(QStringLiteral("nobody else uses this device")));

    Pick(preset, QStringLiteral("People with power"));
    QVERIFY(shown(QStringLiteral("they can dig, but cannot make you open it")));
    QVERIFY(shown(QStringLiteral("No one — changed since")));
    QCOMPARE(Choice(r, sd::kIdleActionKey)->currentText(), QStringLiteral("safe-lock"));
    QCOMPARE(Choice(r, sd::kPanicActionKey)->currentText(), QStringLiteral("hard-lock"));
    QVERIFY(Reset(r, nr::Word(sd::kIdleActionKey))->isVisible());
    QVERIFY(Marked(r));

    SaveButton(r)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kApplyPreset).size(), 1);
    QVERIFY(KeeperLines(r, em::keeper::kWriteSettings).isEmpty());
    AnswerSettings(r, stub);
    AnswerSettings(r, stub);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QVERIFY(shown(QStringLiteral("People with power")));
    QCOMPARE(Levels(r)->currentText(), QStringLiteral("1d"));
}

namespace {
const Area kArea{&MakeArea<WindowSettingsSectionsTest>};
}  

}  

#include "window_settings_sections_test.moc"
