
#include "test/settings_draft_rig.h"

namespace settings_draft_rig {

void SettingsDraftTest::EditMarksAndBackUnmarks() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    QVERIFY(rig.Changed(Shell()));
    QCOMPARE(sd::ChangedCount(rig.store), 1);
    QVERIFY(sd::SectionChanged(rig.store, sd::Section::Notifications));
    QVERIFY(!sd::SectionChanged(rig.store, sd::Section::Profile));
    QCOMPARE(sd::ChangedFields(rig.store), QStringList{QStringLiteral("Notifications: Enable per-OS notifications")});
    QCOMPARE(sd::Value(rig.store, *sd::FindField(Shell())), QJsonValue(true));
    QVERIFY(!rig.heardParts.isEmpty() && rig.heardParts.last().Has(em::Part::Drafts));
    QVERIFY(rig.heardViews.last().Has(em::View::Settings));
    rig.Edit(Shell(), false);
    QVERIFY(!rig.Changed(Shell()));
    QVERIFY(rig.Draft().fields.isEmpty());
    QCOMPARE(sd::ChangedCount(rig.store), 0);
}

void SettingsDraftTest::EditNeedsAKnownFieldAndKind() {
    Rig rig;
    rig.Messenger();
    rig.Edit(Shell(), true);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Read();
    rig.Edit(QStringLiteral("no_such_key"), 1);
    rig.Edit(Shell(), QStringLiteral("yes"));
    rig.Edit(Nick(), true);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.System(system_events::kHaomaConnectionLost);
    rig.Edit(Nick(), QStringLiteral("bob"));
    QVERIFY(rig.Draft().fields.isEmpty());
}

void SettingsDraftTest::NickIsComparedTrimmed() {
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("ann "));
    QVERIFY(!rig.Changed(Nick()));
    QCOMPARE(sd::Value(rig.store, *sd::FindField(Nick())), QJsonValue(QStringLiteral("ann ")));
    rig.Edit(Nick(), QStringLiteral("ann b"));
    QVERIFY(rig.Changed(Nick()));
    rig.Edit(Nick(), QStringLiteral(" ann"));
    rig.Clear();
    rig.Save();
    QVERIFY(rig.outbox.keeper.isEmpty());
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void SettingsDraftTest::SaveSendsTheVaultFirstThenTheNick() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Nick(), QStringLiteral("  bob "));
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kWriteSettings).size(), 1);
    QCOMPARE(rig.Written(), (QJsonObject{{Shell(), true}}));
    QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
    QVERIFY(sd::Waiting(rig.Draft()));
    QCOMPARE(rig.Step(sd::Where::Vault), SaveStep::Out);
    QCOMPARE(rig.Step(sd::Where::Nick), SaveStep::Held);

    QJsonObject saved = VaultFields();
    saved.insert(Shell(), true);
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
    QVERIFY(!rig.Changed(Shell()));
    QVERIFY(!rig.Draft().fields.contains(Shell()));
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 1);
    const QList<QJsonObject> nicks = rig.Frames(wire::kSetNick);
    QCOMPARE(nicks.size(), 1);
    QCOMPARE(nicks.at(0).value(QStringLiteral("payload")).toObject(),
             (QJsonObject{{QStringLiteral("nick"), QStringLiteral("bob")}}));
    QVERIFY(rig.outbox.haoma.indexOf(rig.Frames(wire::kSyncSettings).at(0)) < rig.outbox.haoma.indexOf(nicks.at(0)));
    QCOMPARE(rig.Step(sd::Where::Nick), SaveStep::Out);

    rig.Frame(wire::kNick, rig.LastHaomaId(wire::kSetNick),
              {{QStringLiteral("nick"), QStringLiteral("bob")}, {QStringLiteral("is_default"), false}});
    QCOMPARE(rig.store.settings.selfNick, QStringLiteral("bob"));
    QVERIFY(rig.Draft().fields.isEmpty());
    QVERIFY(!sd::Waiting(rig.Draft()));
    QCOMPARE(rig.Draft(), em::SettingsDraft{});
}

void SettingsDraftTest::SaveWithOnlyTheNickSendsItAtOnce() {
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QCOMPARE(rig.Frames(wire::kSetNick).size(), 1);
    QCOMPARE(rig.Step(sd::Where::Vault), SaveStep::None);
    QCOMPARE(rig.Step(sd::Where::Nick), SaveStep::Out);
    QVERIFY(rig.Frames(wire::kSyncSettings).isEmpty());
}

void SettingsDraftTest::SecondSaveWhileOneWaitsSendsNothing() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Save();
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kWriteSettings).size(), 1);
    QCOMPARE(rig.Written(), (QJsonObject{{Shell(), true}}));
    QJsonObject saved = VaultFields();
    saved.insert(Shell(), true);
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
    rig.Edit(Body(), true);
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kWriteSettings).size(), 2);
    QCOMPARE(rig.Written(), (QJsonObject{{Body(), true}}));
}

void SettingsDraftTest::NoEditWhileTheSaveWaits() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Save();
    rig.Edit(Shell(), false);
    QCOMPARE(rig.Draft().fields.value(Shell()), QJsonValue(true));
    rig.Person(person::kResetSetting, {{QStringLiteral("key"), Shell()}});
    rig.Person(person::kRevertSettings);
    rig.Person(person::kCloseSettingsTab);
    QCOMPARE(rig.Draft().fields.value(Shell()), QJsonValue(true));
    QJsonObject saved = VaultFields();
    saved.insert(Shell(), true);
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(Shell(), false);
    QVERIFY(rig.Changed(Shell()));
}

void SettingsDraftTest::KeeperGoneLeavesNoReasonOnAFieldNoLongerChanged() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    QCOMPARE(rig.Step(sd::Where::Nick), SaveStep::Held);
    rig.Frame(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("bob")}});
    rig.System(system_events::kKeeperGone);
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(!rig.Draft().refused.contains(Nick()));
    QCOMPARE(rig.Reason(Shell()), Word(sd::kNotSent));
}

void SettingsDraftTest::RefusalOfAFieldNoLongerChangedLeavesNoReason() {
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    rig.Frame(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("bob")}});
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Frame(wire::kError, rig.LastHaomaId(wire::kSetNick), {{QStringLiteral("code"), QStringLiteral("bad_nick")}});
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(rig.Draft().refused.isEmpty());
}

void SettingsDraftTest::RefusedFieldsGetTheirReasons() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Body(), true);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    const QJsonObject bad{{Shell(), Word(keeper::kBadFieldInvalidValue)},
                          {QStringLiteral("threat_profile"), Word(keeper::kBadFieldInvalidValue)}};
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeInvalidValue, bad);
    QCOMPARE(rig.Reason(Shell()), Word(keeper::kBadFieldInvalidValue));
    QCOMPARE(rig.Reason(Body()), Word(sd::kWithRefused));
    QVERIFY(rig.Changed(Shell()));
    QVERIFY(rig.Changed(Body()));
    QCOMPARE(sd::BarReasons(rig.store),
             QStringList{sd::Reason(Word(keeper::kBadFieldInvalidValue)) + QStringLiteral(" (Who is after you?)")});
    QCOMPARE(rig.Frames(wire::kSetNick).size(), 1);
    QCOMPARE(rig.Lines(keeper::kReadSettings).size(), 1);
    QVERIFY(rig.Frames(wire::kSyncSettings).isEmpty());
    rig.Frame(wire::kNick, rig.LastHaomaId(wire::kSetNick), {{QStringLiteral("nick"), QStringLiteral("bob")}});
    QVERIFY(!rig.Changed(Nick()));
    QVERIFY(rig.Reason(Nick()).isEmpty());
    QVERIFY(!sd::Waiting(rig.Draft()));
    QCOMPARE(rig.Reason(Shell()), Word(keeper::kBadFieldInvalidValue));
}

void SettingsDraftTest::RefusalCodeMarksEveryVaultField() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Body(), true);
    rig.Save();
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeResealFailed);
    QCOMPARE(rig.Reason(Shell()), Word(keeper::kCodeResealFailed));
    QCOMPARE(rig.Reason(Body()), Word(keeper::kCodeResealFailed));
    QVERIFY(sd::BarReasons(rig.store).isEmpty());
    QVERIFY(!sd::Waiting(rig.Draft()));
    rig.Person(person::kOpenSettings);
    rig.KeeperRefused(rig.LastKeeperId(keeper::kReadSettings), keeper::kCodeLocked);
    QCOMPARE(rig.store.settings.readRefusedCode, Word(keeper::kCodeLocked));
    QCOMPARE(rig.Reason(Shell()), Word(keeper::kCodeResealFailed));
}

void SettingsDraftTest::RefusedNickKeepsItsDraft() {
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    rig.Frame(wire::kError, rig.LastHaomaId(wire::kSetNick),
              {{QStringLiteral("code"), QStringLiteral("bad_nick")}, {QStringLiteral("message"), QStringLiteral("x")}});
    QCOMPARE(rig.Reason(Nick()), QStringLiteral("bad_nick"));
    QVERIFY(rig.Changed(Nick()));
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(!rig.heardViews.isEmpty() && rig.heardViews.last().Has(em::View::Settings));
}

void SettingsDraftTest::ReadAgainKeepsTheReasons() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Body(), true);
    rig.Save();
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeVaultFailed);
    QJsonObject held = VaultFields();
    held.insert(Shell(), true);
    rig.KeeperOk(rig.LastKeeperId(keeper::kReadSettings), {{QStringLiteral("fields"), held}});
    QVERIFY(!rig.Changed(Shell()));
    QVERIFY(rig.Reason(Shell()).isEmpty());
    QVERIFY(!rig.Draft().refused.contains(Shell()));
    QCOMPARE(rig.Reason(Body()), Word(keeper::kCodeVaultFailed));
}

void SettingsDraftTest::SavedValuePushFollowsTheDraft() {
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Frame(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("carl")}});
    QVERIFY(rig.Changed(Nick()));
    QCOMPARE(sd::Value(rig.store, *sd::FindField(Nick())), QJsonValue(QStringLiteral("bob")));
    rig.Frame(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("bob")}});
    QVERIFY(!rig.Changed(Nick()));
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Frame(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("dan")}});
    QCOMPARE(sd::Value(rig.store, *sd::FindField(Nick())), QJsonValue(QStringLiteral("dan")));
}

void SettingsDraftTest::ResetRevertAndDiscard() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Body(), true);
    rig.Save();
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeResealFailed);
    rig.Person(person::kResetSetting, {{QStringLiteral("key"), Shell()}});
    QVERIFY(!rig.Changed(Shell()));
    QVERIFY(!rig.Draft().refused.contains(Shell()));
    QVERIFY(rig.Changed(Body()));
    rig.Person(person::kRevertSettings);
    QVERIFY(rig.Draft().fields.isEmpty());
    QVERIFY(rig.Draft().refused.isEmpty());
    rig.Edit(Body(), true);
    rig.Person(person::kCloseSettingsTab);
    QVERIFY(rig.Draft().fields.isEmpty());
}

void SettingsDraftTest::SoftLockKeepsTheSaveSafeLockDropsIt() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Save();
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(rig.Changed(Shell()));
    QVERIFY(sd::Waiting(rig.Draft()));
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeLocked);
    QCOMPARE(rig.Reason(Shell()), Word(keeper::kCodeLocked));
    QVERIFY(!sd::Waiting(rig.Draft()));

    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig locked;
        locked.Ready();
        locked.Edit(Shell(), true);
        locked.Save();
        const QString id = locked.LastKeeperId(keeper::kWriteSettings);
        locked.Mode(mode);
        QCOMPARE(locked.Draft(), em::SettingsDraft{});
        locked.KeeperRefused(id, keeper::kCodeLocked);
        QVERIFY(locked.Draft().refused.isEmpty());
    }
}

void SettingsDraftTest::LostConnectionEndsTheNick() {
    for (const std::string_view event : {system_events::kHaomaConnectionLost, system_events::kHaomaConnectionMade}) {
        Rig rig;
        rig.Ready();
        rig.Edit(Nick(), QStringLiteral("bob"));
        rig.Save();
        const QString id = rig.LastHaomaId(wire::kSetNick);
        rig.System(event);
        QCOMPARE(rig.Reason(Nick()), Word(sd::kNotSent));
        QVERIFY(!sd::Waiting(rig.Draft()));
        QVERIFY(rig.heardViews.last().Has(em::View::Settings));
        QVERIFY(!rig.dispatcher.IsPending(id));
    }
}

void SettingsDraftTest::KeeperGoneEndsTheVaultPart() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Edit(Receipts(), true);
    rig.Save();
    rig.System(system_events::kKeeperGone);
    for (const QString& key : {Shell(), Nick(), Receipts()}) {
        QCOMPARE(rig.Reason(key), Word(sd::kNotSent));
    }
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
    QVERIFY(rig.Frames(wire::kSetChatDefaults).isEmpty());
}

void SettingsDraftTest::PartNotSentEndsRefused() {
    Rig rig;
    rig.Ready();
    rig.store.session.keeperGone = true;
    rig.Edit(Shell(), true);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QCOMPARE(rig.Reason(Shell()), Word(sd::kNotSent));
    QCOMPARE(rig.Frames(wire::kSetNick).size(), 1);
    QCOMPARE(rig.Step(sd::Where::Nick), SaveStep::Out);

    Rig gone;
    gone.Ready();
    gone.Edit(Nick(), QStringLiteral("bob"));
    gone.store.session.haomaConnected = false;
    gone.Clear();
    gone.Save();
    QVERIFY(gone.outbox.haoma.isEmpty());
    QCOMPARE(gone.Reason(Nick()), Word(sd::kNotSent));
    QVERIFY(!sd::Waiting(gone.Draft()));
    QVERIFY(gone.heardParts.last().Has(em::Part::Drafts));
    QVERIFY(gone.heardViews.last().Has(em::View::Settings));
}

void SettingsDraftTest::SyncAfterTheWelcomeAndTheRead() {
    Rig rig;
    rig.Messenger();
    QVERIFY(rig.Frames(wire::kSyncSettings).isEmpty());
    rig.Read();
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 1);
    const QJsonObject snapshot =
        rig.Frames(wire::kSyncSettings).at(0).value(QStringLiteral("payload")).toObject().value(QStringLiteral("settings")).toObject();
    QCOMPARE(snapshot, (QJsonObject{{Shell(), false},
                                    {Body(), false},
                                    {QStringLiteral("idle_action"), QStringLiteral("soft-lock")},
                                    {QStringLiteral("idle_timeout_seconds"), kIdleSeconds},
                                    {QStringLiteral("has_tor_password"), false}}));
    rig.Read();
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 1);
    rig.System(system_events::kHaomaConnectionLost);
    rig.Read();
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 1);
    rig.Connect();
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 2);
}

void SettingsDraftTest::SyncAfterEverySavedWrite() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Save();
    QJsonObject saved = VaultFields();
    saved.insert(Shell(), true);
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
    const QList<QJsonObject> syncs = rig.Frames(wire::kSyncSettings);
    QCOMPARE(syncs.size(), 1);
    QVERIFY(syncs.at(0).value(QStringLiteral("payload")).toObject().value(QStringLiteral("settings")).toObject().value(Shell()).toBool());
}

void SettingsDraftTest::ReasonsAreTheClientsSentences() {
    QCOMPARE(sd::Reason(QStringLiteral("no_such_code")), QStringLiteral("Not saved. Try again."));
    QCOMPARE(sd::Reason(QStringLiteral("encode_frame")), QStringLiteral("Not saved. Try again."));
    for (const std::string_view code :
         {keeper::kBadFieldInvalidValue, keeper::kBadFieldUnknownField, sd::kWithRefused, sd::kNotSent, keeper::kCodeLocked,
          keeper::kCodeResealFailed, keeper::kCodeRestorePending, keeper::kCodeBadRequest, keeper::kCodeVaultFailed,
          std::string_view("bad_nick"), std::string_view("persist_failed")}) {
        QVERIFY2(sd::Reason(Word(code)) != QStringLiteral("Not saved. Try again."), code.data());
    }
}

void SettingsDraftTest::SettingsChangedChangesNothing() {
    Rig rig;
    rig.Ready();
    const em::Store before = rig.store;
    rig.Frame(wire::kSettingsChanged, {}, {{QStringLiteral("settings"), QJsonObject{{Shell(), true}}}});
    QVERIFY(rig.store == before);
    QVERIFY(rig.heardParts.isEmpty());
}

void SettingsDraftTest::NoValueInTheLog() {
    const LogCapture capture;
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("zelda"));
    rig.Edit(Shell(), true);
    rig.Save();
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeInvalidValue,
                      {{Shell(), Word(keeper::kBadFieldInvalidValue)}});
    rig.Frame(wire::kError, rig.LastHaomaId(wire::kSetNick),
              {{QStringLiteral("code"), QStringLiteral("bad_nick")}, {QStringLiteral("message"), QStringLiteral("zelda bad")}});
    QVERIFY(!CapturedLog().isEmpty());
    QVERIFY(CapturedLog().join(QLatin1Char('\n')).contains(QStringLiteral("save started")));
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(QStringLiteral("zelda")), qPrintable(line));
        QVERIFY2(!line.contains(Word(person::kEditSetting)), qPrintable(line));
    }
}

}  

QTEST_GUILESS_MAIN(settings_draft_rig::SettingsDraftTest)
