
#include "test/settings_draft_rig.h"

namespace settings_draft_rig {
namespace {

QString Preset() { return Word(sd::kThreatProfileKey); }
QString IdleAction() { return Word(sd::kIdleActionKey); }
QString IdleTimeout() { return Word(sd::kIdleTimeoutKey); }
QString PinValidity() { return Word(sd::kPinValidityKey); }
QString PanicAction() { return Word(sd::kPanicActionKey); }
QString Power() { return QStringLiteral("power"); }
QString Nobody() { return QStringLiteral("nobody"); }

constexpr int kPowerIdle = 60;
constexpr int kPowerValidity = 300;
constexpr int kNobodyIdle = 900;
constexpr qint64 kFourWeeks = 28 * kDay;

QJsonObject Presets() {
    return {{Power(),
             QJsonObject{{IdleAction(), QStringLiteral("safe-lock")},
                         {IdleTimeout(), kPowerIdle},
                         {PinValidity(), kPowerValidity},
                         {PanicAction(), QStringLiteral("hard-lock")},
                         {Shell(), true},
                         {Body(), false},
                         {QStringLiteral("notify_noisy"), false},
                         {Retention(), kDay}}},
            {Nobody(),
             QJsonObject{{IdleAction(), QStringLiteral("soft-lock")},
                         {IdleTimeout(), kNobodyIdle},
                         {PinValidity(), 0},
                         {PanicAction(), QString()},
                         {Shell(), true},
                         {Body(), false},
                         {QStringLiteral("notify_noisy"), true},
                         {Retention(), kFourWeeks}}}};
}

QJsonObject SavedAfter(const QString& tier) {
    QJsonObject saved = VaultFields();
    const QJsonObject values = Presets().value(tier).toObject();
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (it.key() != Retention()) {
            saved.insert(it.key(), it.value());
        }
    }
    saved.insert(Preset(), tier);
    return saved;
}

void ReadyWithPresets(Rig& rig, const QJsonObject& fields = VaultFields()) {
    rig.Messenger();
    rig.Person(person::kOpenSettings);
    rig.KeeperOk(rig.LastKeeperId(keeper::kReadSettings),
                 {{QStringLiteral("fields"), fields}, {QStringLiteral("presets"), Presets()}});
    rig.Clear();
}

}  

void SettingsDraftTest::PresetPickFillsTheDraft() {
    Rig rig;
    rig.Ready();
    rig.Edit(Preset(), Power());
    QVERIFY(rig.Draft().fields.isEmpty());

    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    QCOMPARE(rig.Draft().fields, (QJsonObject{{Preset(), Power()},
                                              {IdleAction(), QStringLiteral("safe-lock")},
                                              {IdleTimeout(), kPowerIdle},
                                              {PinValidity(), kPowerValidity},
                                              {PanicAction(), QStringLiteral("hard-lock")},
                                              {Shell(), true},
                                              {Retention(), kDay}}));
    QVERIFY(!rig.Changed(Body()));
    QCOMPARE(sd::ChangedCount(rig.store), 7);
    rig.Edit(Preset(), Nobody());
    QVERIFY(!rig.Changed(IdleAction()));
    QCOMPARE(rig.Draft().fields.value(IdleTimeout()), QJsonValue(kNobodyIdle));
    QCOMPARE(rig.Draft().fields.value(Retention()), QJsonValue(kFourWeeks));
}

void SettingsDraftTest::PresetPickKeepsAnUnknownRetention() {
    const LogCapture capture;
    Rig rig;
    rig.store.lock.started = true;
    rig.store.lock.mode = Word(keeper::kModeUnlocked);
    rig.store.lock.screen = em::screens::Screen::Messenger;
    rig.Person(person::kOpenSettings);
    rig.KeeperOk(rig.LastKeeperId(keeper::kReadSettings),
                 {{QStringLiteral("fields"), VaultFields()}, {QStringLiteral("presets"), Presets()}});
    rig.Edit(Preset(), Power());
    QVERIFY(rig.Changed(IdleAction()));
    QVERIFY(!rig.Draft().fields.contains(Retention()));
    const QStringList lines = CapturedLog().filter(QStringLiteral("not known, kept"));
    QCOMPARE(lines.size(), 1);
    QVERIFY(lines.first().endsWith(QStringLiteral("not known, kept QList(\"default_retention_sec\")")));
}

void SettingsDraftTest::SaveSendsThePresetFirst() {
    constexpr int kTimeout = 99;
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), kTimeout);
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kApplyPreset).size(), 1);
    QCOMPARE(rig.Lines(keeper::kApplyPreset).last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("preset"), Power()}}));
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QVERIFY(rig.Frames(wire::kSetChatDefaults).isEmpty());
    QCOMPARE(rig.Step(sd::Where::Preset), SaveStep::Out);
    QCOMPARE(rig.Step(sd::Where::Vault), SaveStep::Held);
    QCOMPARE(rig.Step(sd::Where::ChatDefaults), SaveStep::Held);

    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QCOMPARE(rig.Written(), (QJsonObject{{IdleTimeout(), kTimeout}}));
    QVERIFY(rig.Frames(wire::kSetChatDefaults).isEmpty());
    QCOMPARE(rig.Draft().fields, (QJsonObject{{IdleTimeout(), kTimeout}, {Retention(), kDay}}));
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 1);
    QCOMPARE(rig.LastPayload(wire::kSyncSettings).value(QStringLiteral("settings")).toObject().value(Preset()),
             QJsonValue(Power()));

    QJsonObject saved = SavedAfter(Power());
    saved.insert(IdleTimeout(), kTimeout);
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
    QCOMPARE(rig.LastPayload(wire::kSetChatDefaults),
             (QJsonObject{{QStringLiteral("retention_sec"), kDay}, {QStringLiteral("send_receipts"), false}}));
    rig.Frame(wire::kChatDefaultsChanged, rig.LastHaomaId(wire::kSetChatDefaults),
              {{QStringLiteral("retention_sec"), kDay}, {QStringLiteral("send_receipts"), false}});
    QCOMPARE(rig.Draft(), em::SettingsDraft{});
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 2);
}

void SettingsDraftTest::PresetAloneSendsNoWrite() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Save();
    QCOMPARE(rig.Step(sd::Where::Vault), SaveStep::None);
    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QCOMPARE(rig.Frames(wire::kSetChatDefaults).size(), 1);
    QCOMPARE(rig.Draft().fields, (QJsonObject{{Retention(), kDay}}));
}

void SettingsDraftTest::RefusedPresetStopsTheRest() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    rig.KeeperRefused(rig.LastKeeperId(keeper::kApplyPreset), keeper::kCodeResealFailed);
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
    QVERIFY(rig.Frames(wire::kSetChatDefaults).isEmpty());
    QCOMPARE(rig.Lines(keeper::kReadSettings).size(), 1);
    QCOMPARE(rig.Reason(Preset()), Word(keeper::kCodeResealFailed));
    QCOMPARE(rig.Reason(PanicAction()), Word(keeper::kCodeResealFailed));
    QCOMPARE(rig.Reason(IdleTimeout()), Word(sd::kWithRefused));
    QCOMPARE(rig.Reason(Nick()), Word(sd::kWithRefused));
    QCOMPARE(rig.Reason(Retention()), Word(sd::kWithRefused));
}

void SettingsDraftTest::KeeperGoneEndsThePresetAndTheRest() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Save();
    rig.System(system_events::kKeeperGone);
    QVERIFY(!sd::Waiting(rig.Draft()));
    QCOMPARE(rig.Reason(Preset()), Word(sd::kNotSent));
    QCOMPARE(rig.Reason(IdleTimeout()), Word(sd::kNotSent));
    QCOMPARE(rig.Reason(Retention()), Word(sd::kNotSent));
}

void SettingsDraftTest::PresetKeepsASavedValueTurnedBack() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(Shell(), false);
    QVERIFY(rig.Changed(Shell()));
    rig.Save();
    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QCOMPARE(rig.Written(), (QJsonObject{{Shell(), false}}));

    Rig other;
    ReadyWithPresets(other);
    other.Edit(Preset(), Power());
    other.Edit(Shell(), false);
    other.Person(person::kResetSetting, {{QStringLiteral("key"), Preset()}});
    QVERIFY(other.Draft().fields.isEmpty());
}

void SettingsDraftTest::PresetResetTakesBackItsValues() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Person(person::kResetSetting, {{QStringLiteral("key"), Preset()}});
    QCOMPARE(rig.Draft().fields, (QJsonObject{{IdleTimeout(), 1}}));
}

void SettingsDraftTest::PresetClearSendsTheEmptyWord() {
    Rig rig;
    ReadyWithPresets(rig, SavedAfter(Power()));
    rig.Edit(Preset(), QString());
    QCOMPARE(rig.Draft().fields, (QJsonObject{{Preset(), QString()}}));
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kApplyPreset).last().value(QStringLiteral("args")).toObject(),
             (QJsonObject{{QStringLiteral("preset"), QString()}}));
}

void SettingsDraftTest::PresetKeepsAResetField() {
    Rig rig;
    ReadyWithPresets(rig);
    const QJsonValue saved = rig.store.settings.vaultFields.value(IdleTimeout());
    QVERIFY(saved != QJsonValue(kPowerIdle));
    rig.Edit(Preset(), Power());
    rig.Person(person::kResetSetting, {{QStringLiteral("key"), IdleTimeout()}});
    QCOMPARE(rig.Draft().fields.value(IdleTimeout()), saved);
    QVERIFY(rig.Changed(IdleTimeout()));
    rig.Edit(Retention(), sd::Saved(rig.store, *sd::FindField(Retention())));
    QVERIFY(!rig.Changed(Retention()));
    rig.Save();
    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QCOMPARE(rig.Written(), (QJsonObject{{IdleTimeout(), saved}}));
}

void SettingsDraftTest::PresetPickAfterATierTakesItBack() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Edit(Preset(), QString());
    QCOMPARE(rig.Draft().fields, (QJsonObject{{IdleTimeout(), 1}}));

    Rig other;
    ReadyWithPresets(other, SavedAfter(Power()));
    other.Edit(Preset(), Nobody());
    other.Edit(Preset(), QString());
    QCOMPARE(other.Draft().fields, (QJsonObject{{Preset(), QString()}}));
}

void SettingsDraftTest::RefusedWriteAfterThePresetSendsHaomaParts() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeResealFailed);
    QCOMPARE(rig.Reason(IdleTimeout()), Word(keeper::kCodeResealFailed));
    QCOMPARE(rig.Frames(wire::kSetNick).size(), 1);
    QCOMPARE(rig.Frames(wire::kSetChatDefaults).size(), 1);
}

void SettingsDraftTest::HaomaLostWhileThePresetIsOut() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    rig.System(system_events::kHaomaConnectionLost);
    QCOMPARE(rig.Reason(Nick()), Word(sd::kNotSent));
    QCOMPARE(rig.Step(sd::Where::Preset), SaveStep::Out);
    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QCOMPARE(rig.Written(), (QJsonObject{{IdleTimeout(), 1}}));
    QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
}

void SettingsDraftTest::PresetWaitsPastAnotherId() {
    Rig rig;
    ReadyWithPresets(rig);
    rig.Edit(Preset(), Power());
    rig.Edit(IdleTimeout(), 1);
    rig.Save();
    rig.KeeperOk(QStringLiteral("k-other"), {{QStringLiteral("fields"), SavedAfter(Power())}});
    rig.KeeperRefused(QStringLiteral("k-other"), keeper::kCodeResealFailed);
    QCOMPARE(rig.Step(sd::Where::Preset), SaveStep::Out);
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QVERIFY(rig.Reason(Preset()).isEmpty());
    rig.KeeperOk(rig.LastKeeperId(keeper::kApplyPreset), {{QStringLiteral("fields"), SavedAfter(Power())}});
    QCOMPARE(rig.Written(), (QJsonObject{{IdleTimeout(), 1}}));
}

void SettingsDraftTest::PresetStatusFollowsTheSavedValues() {
    Rig rig;
    ReadyWithPresets(rig);
    QCOMPARE(sd::PresetStatus(rig.store), QStringLiteral("Not picked yet"));
    ReadyWithPresets(rig, SavedAfter(Power()));
    QCOMPARE(sd::PresetStatus(rig.store), QStringLiteral("People with power"));
    rig.Edit(Shell(), false);
    QVERIFY(rig.Changed(Shell()));
    QCOMPARE(sd::PresetStatus(rig.store), QStringLiteral("People with power"));
    QJsonObject drifted = SavedAfter(Power());
    drifted.insert(Shell(), false);
    ReadyWithPresets(rig, drifted);
    QCOMPARE(sd::PresetStatus(rig.store), QStringLiteral("People with power — changed since"));
}

}  
