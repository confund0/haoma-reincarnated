
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

#include "src/core/chat_details.h"
#include "src/core/settings_draft.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"
#include "test/window_settings_page_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

class WindowSettingsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void OpenReadsAndShowsTheSavedValues();
    void EditMarksTheFieldTheSectionAndTheTab();
    void SaveWaitsThenShowsTheReasons();
    void EveryReasonCodeHasItsSentence();
    void KeyNotSentShowsOnTheBar();
    void LostConnectionEndsTheNickPart();
    void FieldsOffWhileSavingCloseWaitsForIt();
    void DraftOutlivesASoftLockSafeLockDropsIt();
    void CloseSettingsWithChangesAsksFirst();
    void SaveAllWithARefusalKeepsTheTab();
    void ChatDefaultsSave();
    void NoisySwitchSaves();
    void RetentionOffTheLevelsShowsItsOwnItem();
    void HandRigAnswersEverySave();
    void AppearancePointsToTheViewMenu();
    void EverySectionHasOneLook();
};

void WindowSettingsTest::OpenReadsAndShowsTheSavedValues() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Welcome(r);
    const qsizetype reads = KeeperLines(r, em::keeper::kReadSettings).size();
    r.window.findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"))->click();
    QCOMPARE(KeeperLines(r, em::keeper::kReadSettings).size(), reads + 1);
    QVERIFY(Page(r) != nullptr);
    QVERIFY(!Switch(r, ShowBody())->isEnabled());
    QVERIFY(NickField(r)->isEnabled());
    QCOMPARE(NickField(r)->text(), kStubOwnNick);
    AnswerKeeper(r, em::keeper::kReadSettings, {{QStringLiteral("fields"), StubVaultFields()}});
    QVERIFY(Switch(r, ShowBody())->isEnabled());
    QVERIFY(!Switch(r, ShowBody())->isChecked());
    QVERIFY(Switch(r, QStringLiteral("notify_shell_enabled"))->isChecked());
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QVERIFY(!SaveButton(r)->isEnabled());
    QVERIFY(!Reset(r, ShowBody())->isVisible());
}

void WindowSettingsTest::EditMarksTheFieldTheSectionAndTheTab() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    QVERIFY(Mark(r, ShowBody())->property("changed").toBool());
    QVERIFY(!Reset(r, ShowBody())->isHidden());
    QCOMPARE(Reset(r, ShowBody())->toolTip(), QStringLiteral("Saved: Off"));
    QVERIFY(Marked(r));
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    QVERIFY(SaveButton(r)->isEnabled());
    const QList<QPushButton*> items = Page(r)->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
    QCOMPARE(items.size(), static_cast<qsizetype>(sd::kSections.size()));
    QPushButton* notifications = items.at(Index(sd::Section::Notifications));
    QVERIFY(notifications->text().contains(QStringLiteral("●")));
    QVERIFY(notifications->property("changed").toBool());
    QVERIFY(!items.at(0)->property("changed").toBool());
    TypeNick(r, QStringLiteral("zed"));
    QCOMPARE(Count(r), QStringLiteral("2 changes"));
    QVERIFY(items.at(0)->property("changed").toBool());

    Reset(r, ShowBody())->click();
    QVERIFY(!Switch(r, ShowBody())->isChecked());
    QVERIFY(!Mark(r, ShowBody())->property("changed").toBool());
    QVERIFY(!notifications->property("changed").toBool());
    In<QPushButton>(r, "settingsRevert")->click();
    QCOMPARE(NickField(r)->text(), kStubOwnNick);
    QVERIFY(!Marked(r));
    QCOMPARE(Count(r), QStringLiteral("No changes"));
}

void WindowSettingsTest::SaveWaitsThenShowsTheReasons() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    TypeNick(r, QStringLiteral("zed"));
    SaveButton(r)->click();
    QCOMPARE(Count(r), QStringLiteral("Saving…"));
    QVERIFY(!SaveButton(r)->isEnabled());
    QCOMPARE(KeeperLines(r, em::keeper::kWriteSettings).size(), 1);
    RefuseWrite(r, QStringLiteral("reseal_failed"));
    QCOMPARE(Count(r), QStringLiteral("Saving…"));
    QCOMPARE(ReasonOf(r, ShowBody())->text(), sd::Reason(QStringLiteral("reseal_failed")));
    QVERIFY(!ReasonOf(r, ShowBody())->isHidden());
    AnswerNick(r, {{QStringLiteral("nick"), QStringLiteral("zed")}}, false);
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    QVERIFY(SaveButton(r)->isEnabled());
    QVERIFY(!Mark(r, nr::Word(sd::kNickKey))->property("changed").toBool());
    QVERIFY(Mark(r, ShowBody())->property("changed").toBool());
    QVERIFY(ReasonOf(r, nr::Word(sd::kNickKey))->isHidden());
    SaveButton(r)->click();
    QVERIFY(ReasonOf(r, ShowBody())->isHidden());
    QJsonObject saved = StubVaultFields();
    saved.insert(ShowBody(), true);
    SaveWrite(r, saved);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QVERIFY(!Marked(r));
}

void WindowSettingsTest::EveryReasonCodeHasItsSentence() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    for (const char* code : {"invalid_value", "locked", "reseal_failed", "restore_pending", "bad_request",
                             "vault_failed", "deadline_passed"}) {
        SaveButton(r)->click();
        RefuseWrite(r, QString::fromUtf8(code));
        AnswerKeeper(r, em::keeper::kReadSettings, {{QStringLiteral("fields"), StubVaultFields()}});
        QCOMPARE(ReasonOf(r, ShowBody())->text(), sd::Reason(QString::fromUtf8(code)));
    }
    QCOMPARE(ReasonOf(r, ShowBody())->text(), QStringLiteral("Not saved. Try again."));
    TypeNick(r, QStringLiteral("zed"));
    for (const char* code : {"bad_nick", "bad_request", "encode_frame"}) {
        SaveButton(r)->click();
        RefuseWrite(r, QStringLiteral("locked"));
        AnswerNick(r, {{QStringLiteral("code"), QString::fromUtf8(code)}, {QStringLiteral("message"), QStringLiteral("daemon words")}},
                   true);
        const QString shown = ReasonOf(r, nr::Word(sd::kNickKey))->text();
        QCOMPARE(shown, sd::Reason(QString::fromUtf8(code)));
        QVERIFY(!shown.contains(QStringLiteral("daemon words")));
    }
}

void WindowSettingsTest::KeyNotSentShowsOnTheBar() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    SaveButton(r)->click();
    RefuseWrite(r, QStringLiteral("invalid_value"), {{QStringLiteral("threat_profile"), QStringLiteral("invalid_value")}});
    auto* bar = In<QLabel>(r, "settingsBarReasons");
    QVERIFY(bar->isVisibleTo(Page(r)));
    QVERIFY(bar->text().contains(QStringLiteral("(Who is after you?)")));
    QCOMPARE(ReasonOf(r, ShowBody())->text(), sd::Reason(nr::Word(sd::kWithRefused)));
    Reset(r, ShowBody())->click();
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QVERIFY(bar->isVisibleTo(Page(r)));
    auto* revert = In<QPushButton>(r, "settingsRevert");
    QVERIFY(revert->isEnabled());
    revert->click();
    QVERIFY(!bar->isVisibleTo(Page(r)));
}

void WindowSettingsTest::LostConnectionEndsTheNickPart() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    TypeNick(r, QStringLiteral("zed"));
    SaveButton(r)->click();
    QCOMPARE(HaomaFrames(r, haoma::wire::kSetNick).size(), 1);
    QVERIFY(!SaveButton(r)->isEnabled());
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionLost);
    QCOMPARE(ReasonOf(r, nr::Word(sd::kNickKey))->text(), sd::Reason(nr::Word(sd::kNotSent)));
    QVERIFY(!NickField(r)->isEnabled());
    QVERIFY(!SaveButton(r)->isEnabled());
    CloseSettingsTab(r);
    QMessageBox* box = Question(r);
    QVERIFY(box != nullptr);
    QVERIFY(!box->button(QMessageBox::SaveAll)->isEnabled());
    box->button(QMessageBox::Cancel)->click();
    Welcome(r);
    QVERIFY(NickField(r)->isEnabled());
    QVERIFY(SaveButton(r)->isEnabled());
}

void WindowSettingsTest::FieldsOffWhileSavingCloseWaitsForIt() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    SaveButton(r)->click();
    QVERIFY(!Switch(r, ShowBody())->isEnabled());
    QVERIFY(!NickField(r)->isEnabled());
    QVERIFY(!Reset(r, ShowBody())->isEnabled());
    QVERIFY(!In<QPushButton>(r, "settingsRevert")->isEnabled());
    CloseSettingsTab(r);
    QVERIFY(Question(r) == nullptr);
    QVERIFY(Page(r) != nullptr);
    QJsonObject saved = StubVaultFields();
    saved.insert(ShowBody(), true);
    SaveWrite(r, saved);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Page(r) == nullptr);
}

void WindowSettingsTest::DraftOutlivesASoftLockSafeLockDropsIt() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    SaveButton(r)->click();
    Lock(r, "soft-lock");
    QVERIFY(Page(r) == nullptr);
    RefuseWrite(r, QStringLiteral("locked"));
    OpenMessenger(r);
    QVERIFY(OpenSettings(r) != nullptr);
    QVERIFY(Switch(r, ShowBody())->isChecked());
    QCOMPARE(ReasonOf(r, ShowBody())->text(), sd::Reason(QStringLiteral("locked")));
    QVERIFY(Marked(r));

    Lock(r, "safe-lock");
    QCOMPARE(r.core.store.drafts.settings, em::SettingsDraft{});
}

void WindowSettingsTest::CloseSettingsWithChangesAsksFirst() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    CloseSettingsTab(r);
    QMessageBox* box = Question(r);
    QVERIFY(box != nullptr);
    QCOMPARE(box->informativeText(), QStringLiteral("Notifications: Show message body in notifications"));
    box->button(QMessageBox::Cancel)->click();
    QVERIFY(Page(r) != nullptr);

    CloseSettingsTab(r);
    Question(r)->button(QMessageBox::Discard)->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Page(r) == nullptr);
    QVERIFY(r.core.store.drafts.settings.fields.isEmpty());
    QVERIFY(KeeperLines(r, em::keeper::kWriteSettings).isEmpty());

    QVERIFY(OpenSettings(r) != nullptr);
    Switch(r, ShowBody())->click();
    CloseSettingsTab(r);
    Question(r)->button(QMessageBox::SaveAll)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteSettings).size(), 1);
    QVERIFY(Page(r) != nullptr);
    QJsonObject saved = StubVaultFields();
    saved.insert(ShowBody(), true);
    SaveWrite(r, saved);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Page(r) == nullptr);

    QVERIFY(OpenSettings(r) != nullptr);
    CloseSettingsTab(r);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Question(r) == nullptr);
    QVERIFY(Page(r) == nullptr);
}

void WindowSettingsTest::SaveAllWithARefusalKeepsTheTab() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    Switch(r, ShowBody())->click();
    CloseSettingsTab(r);
    Question(r)->button(QMessageBox::SaveAll)->click();
    RefuseWrite(r, QStringLiteral("reseal_failed"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Page(r) != nullptr);
    QVERIFY(!ReasonOf(r, ShowBody())->isHidden());
    SaveButton(r)->click();
    QJsonObject saved = StubVaultFields();
    saved.insert(ShowBody(), true);
    SaveWrite(r, saved);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Page(r) != nullptr);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
}

void WindowSettingsTest::ChatDefaultsSave() {
    constexpr qint64 kHour = 3600;
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    const QString retention = nr::Word(sd::kRetentionKey);
    QComboBox* levels = Levels(r);
    QVERIFY(levels != nullptr);
    QVERIFY(levels->isEnabled());
    QCOMPARE(levels->count(), static_cast<int>(em::chatdetails::kLevels.size()));
    QCOMPARE(levels->currentText(), QStringLiteral("4w"));
    QCheckBox* receipts = Switch(r, nr::Word(sd::kReceiptsKey));
    QVERIFY(receipts != nullptr && receipts->isEnabled() && receipts->isChecked());
    emit levels->activated(levels->findText(QStringLiteral("1h")));
    QVERIFY(Mark(r, retention)->property("changed").toBool());
    QCOMPARE(Reset(r, retention)->toolTip(), QStringLiteral("Saved: 4w"));
    QCOMPARE(levels->currentText(), QStringLiteral("1h"));
    QCOMPARE(Count(r), QStringLiteral("1 change"));

    SaveButton(r)->click();
    QCOMPARE(HaomaFrames(r, haoma::wire::kSetChatDefaults).size(), 1);
    QCOMPARE(HaomaFrames(r, haoma::wire::kSetChatDefaults).last().value(QStringLiteral("payload")).toObject(),
             (QJsonObject{{QStringLiteral("retention_sec"), kHour}, {QStringLiteral("send_receipts"), true}}));
    QVERIFY(!levels->isEnabled());
    AnswerHaoma(r, {.request = haoma::wire::kSetChatDefaults,
                    .reply = haoma::wire::kChatDefaultsChanged,
                    .payload = {{QStringLiteral("retention_sec"), kHour}, {QStringLiteral("send_receipts"), true}}});
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QVERIFY(!Marked(r));
    QCOMPARE(levels->currentText(), QStringLiteral("1h"));
    QVERIFY(levels->isEnabled());
}

void WindowSettingsTest::NoisySwitchSaves() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    QCheckBox* noisy = Switch(r, QStringLiteral("notify_noisy"));
    QVERIFY(noisy != nullptr && noisy->isEnabled() && !noisy->isChecked());
    noisy->click();
    SaveButton(r)->click();
    QCOMPARE(KeeperLines(r, em::keeper::kWriteSettings).size(), 1);
    QCOMPARE(KeeperLines(r, em::keeper::kWriteSettings)
                 .last()
                 .value(QStringLiteral("args"))
                 .toObject()
                 .value(QStringLiteral("fields"))
                 .toObject(),
             (QJsonObject{{QStringLiteral("notify_noisy"), true}}));
}

void WindowSettingsTest::RetentionOffTheLevelsShowsItsOwnItem() {
    constexpr qint64 kHourAndAHalf = 5400;
    constexpr qint64 kHour = 3600;
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    QComboBox* levels = Levels(r);
    const auto count = static_cast<int>(em::chatdetails::kLevels.size());
    PushChatDefaults(r, kHourAndAHalf, false);
    QCOMPARE(levels->count(), count + 1);
    QCOMPARE(levels->currentText(), QStringLiteral("1h 30m"));
    emit levels->activated(levels->findText(QStringLiteral("1d")));
    QCOMPARE(levels->currentText(), QStringLiteral("1d"));
    QCOMPARE(levels->count(), count + 1);
    QCOMPARE(Count(r), QStringLiteral("1 change"));
    emit levels->activated(count);
    QCOMPARE(levels->currentText(), QStringLiteral("1h 30m"));
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    PushChatDefaults(r, kHour, false);
    QCOMPARE(levels->count(), count);
    QCOMPARE(levels->currentText(), QStringLiteral("1h"));
}

void WindowSettingsTest::HandRigAnswersEverySave() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    SettingsStub stub;
    stub.keeperSeen = r.core.outbox.keeper.size();
    stub.haomaSeen = r.core.outbox.haoma.size();
    Switch(r, ShowBody())->click();
    TypeNick(r, QStringLiteral("zed"));
    emit Levels(r)->activated(Levels(r)->findText(QStringLiteral("1d")));
    SaveButton(r)->click();
    AnswerSettings(r, stub);
    AnswerSettings(r, stub);
    QCOMPARE(Count(r), QStringLiteral("No changes"));
    QCOMPARE(r.core.store.settings.selfNick, QStringLiteral("zed"));
    QCOMPARE(Levels(r)->currentText(), QStringLiteral("1d"));
}

void WindowSettingsTest::EverySectionHasOneLook() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    em::SettingsPage* page = Page(r);
    const QList<QPushButton*> items = page->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
    const auto left = [page](const QWidget* widget) { return widget->mapTo(page, QPoint(0, 0)).x(); };
    QCOMPARE(items.size(), static_cast<qsizetype>(sd::kSections.size()));
    std::optional<std::pair<int, int>> edges;
    for (std::size_t index = 0; index < sd::kSections.size(); ++index) {
        const sd::Section shown = sd::kSections.at(index);
        qsizetype groups = std::ranges::count_if(sd::kInfos, [shown](const sd::Info& info) { return info.section == shown; });
        for (const sd::Field& field : sd::kFields) {
            if (field.section != shown) {
                continue;
            }
            const bool titled = field.group != nullptr || (groups == 0 && field.control != sd::Control::Switch);
            groups += titled ? 1 : 0;
        }
        groups += std::ranges::count_if(
            sd::kActions, [shown](const sd::Action& action) { return action.section == shown && action.group != nullptr; });
        groups += shown == sd::Section::Advanced ? 1 : 0;
        QPushButton* item = items.at(static_cast<qsizetype>(index));
        item->click();
        QApplication::processEvents();
        QList<int> titles;
        QList<int> content;
        qsizetype dividers = 0;
        for (QWidget* widget : page->findChildren<QWidget*>()) {
            if (!widget->isVisibleTo(page)) {
                continue;
            }
            const QString name = widget->objectName();
            if (name == QStringLiteral("settingsGroup") || name == QStringLiteral("settingsLabel")) {
                titles.append(left(widget));
            } else if (name == QStringLiteral("settingsSwitch") || name == QStringLiteral("settingsNick") ||
                       name == QStringLiteral("settingsLevels") || name == QStringLiteral("settingsHint") ||
                       name == QStringLiteral("settingsInfo") || name == QStringLiteral("settingsChoice") ||
                       name == QStringLiteral("settingsSeconds") || name == QStringLiteral("settingsAction")) {
                content.append(left(widget));
            } else if (name == QStringLiteral("settingsDivider")) {
                ++dividers;
            }
        }
        const QByteArray section = item->text().toUtf8();
        QVERIFY2(!titles.isEmpty() && !content.isEmpty(), section.constData());
        QVERIFY2(std::ranges::all_of(titles, [&titles](int x) { return x == titles.first(); }), section.constData());
        QVERIFY2(std::ranges::all_of(content, [&content](int x) { return x == content.first(); }),
                 section.constData());
        QVERIFY2(content.first() > titles.first(), section.constData());
        if (shown != sd::Section::LinkedDevices) {
            QCOMPARE(dividers, groups - 1);
        }
        if (!edges) {
            edges = {titles.first(), content.first()};
        }
        QVERIFY2(titles.first() == edges->first && content.first() == edges->second, section.constData());
    }
}

void WindowSettingsTest::AppearancePointsToTheViewMenu() {
    NotesWindow r;
    QVERIFY(OpenAliceSettings(r));
    em::SettingsPage* page = Page(r);
    const QList<QPushButton*> items = page->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
    QPushButton* appearance = items.at(Index(sd::Section::Appearance));
    QCOMPARE(appearance->text(), QStringLiteral("Appearance"));
    appearance->click();
    QApplication::processEvents();
    QStringList shown;
    for (QLabel* label : page->findChildren<QLabel*>()) {
        const QString name = label->objectName();
        if (label->isVisibleTo(page) && (name == QStringLiteral("settingsGroup") || name == QStringLiteral("settingsInfo"))) {
            shown.append(label->text());
        }
    }
    QCOMPARE(shown, (QStringList{QStringLiteral("TEXT SIZE"),
                                 QStringLiteral("View → Zoom in: Ctrl++\nView → Zoom out: Ctrl+-\n"
                                                "View → Reset zoom: Ctrl+0"),
                                 QStringLiteral("COLOURS"), QStringLiteral("View → Theme")}));
    QVERIFY(std::ranges::none_of(sd::kFields,
                                 [](const sd::Field& field) { return field.section == sd::Section::Appearance; }));
    QVERIFY(!Marked(r));
}

namespace {
const Area kArea{&MakeArea<WindowSettingsTest>};
}  

}  

#include "window_settings_test.moc"
