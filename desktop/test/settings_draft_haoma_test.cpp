
#include "test/settings_draft_rig.h"

namespace settings_draft_rig {

void SettingsDraftTest::HaomaFieldsNeedTheWelcomeAndTheirValues() {
    Rig rig;
    rig.store.lock.started = true;
    rig.store.lock.mode = Word(keeper::kModeUnlocked);
    rig.store.lock.screen = em::screens::Screen::Messenger;
    rig.System(system_events::kHaomaConnectionMade);
    rig.Edit(Retention(), kHour);
    rig.Edit(Receipts(), true);
    QVERIFY(rig.Draft().fields.isEmpty());

    rig.Connect();
    rig.Edit(Retention(), kHour + 1);
    rig.Edit(Retention(), QStringLiteral("1h"));
    rig.Edit(Receipts(), 1);
    QVERIFY(rig.Draft().fields.isEmpty());

    rig.Edit(Retention(), kHour);
    rig.Edit(Receipts(), true);
    QCOMPARE(sd::ChangedCount(rig.store), 2);
    QVERIFY(sd::SectionChanged(rig.store, sd::Section::ChatDefaults));
    QCOMPARE(sd::ChangedFields(rig.store), (QStringList{QStringLiteral("Chat defaults: Disappearing messages"),
                                                        QStringLiteral("Chat defaults: Send read receipts by default")}));
}

void SettingsDraftTest::SavedValueOffTheLevelsIsTaken() {
    constexpr qint64 kHourAndAHalf = kHour + (kHour / 2);
    Rig rig;
    rig.store.lock.started = true;
    rig.store.lock.mode = Word(keeper::kModeUnlocked);
    rig.store.lock.screen = em::screens::Screen::Messenger;
    rig.Connect({{QStringLiteral("default_retention_sec"), kHourAndAHalf}});
    QCOMPARE(sd::Value(rig.store, *sd::FindField(Retention())).toInteger(), kHourAndAHalf);
    rig.Edit(Retention(), kHour);
    QCOMPARE(sd::ChangedCount(rig.store), 1);
    rig.Edit(Retention(), kHourAndAHalf);
    QVERIFY(rig.Draft().fields.isEmpty());
}

void SettingsDraftTest::SaveSendsHaomaPartsAfterTheVault() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Retention(), kHour);
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kWriteSettings).size(), 1);
    QVERIFY(rig.Frames(wire::kSetChatDefaults).isEmpty());
    QCOMPARE(rig.Step(sd::Where::ChatDefaults), SaveStep::Held);
    QCOMPARE(rig.Step(sd::Where::Nick), SaveStep::None);

    QJsonObject saved = VaultFields();
    saved.insert(Shell(), true);
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
    QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
    QCOMPARE(rig.LastPayload(wire::kSetChatDefaults),
             (QJsonObject{{QStringLiteral("retention_sec"), kHour}, {QStringLiteral("send_receipts"), false}}));
    QVERIFY(sd::Waiting(rig.Draft()));
    rig.Frame(wire::kChatDefaultsChanged, rig.LastHaomaId(wire::kSetChatDefaults),
              {{QStringLiteral("retention_sec"), kHour}, {QStringLiteral("send_receipts"), false}});
    QCOMPARE(rig.store.settings.defaultRetentionSec, static_cast<std::uint64_t>(kHour));
    QCOMPARE(rig.Draft(), em::SettingsDraft{});
}

void SettingsDraftTest::ChatDefaultsCarryTheOtherSavedValue() {
    Rig rig;
    rig.store.lock.started = true;
    rig.store.lock.mode = Word(keeper::kModeUnlocked);
    rig.store.lock.screen = em::screens::Screen::Messenger;
    rig.Connect({{QStringLiteral("default_retention_sec"), kDay}, {QStringLiteral("default_send_receipts"), true}});
    rig.Read();
    rig.Clear();
    rig.Edit(Receipts(), false);
    rig.Save();
    QVERIFY(rig.Lines(keeper::kWriteSettings).isEmpty());
    QCOMPARE(rig.LastPayload(wire::kSetChatDefaults),
             (QJsonObject{{QStringLiteral("retention_sec"), kDay}, {QStringLiteral("send_receipts"), false}}));
    QCOMPARE(rig.Step(sd::Where::ChatDefaults), SaveStep::Out);
}

void SettingsDraftTest::RefusedChatDefaultsKeepTheirDraft() {
    Rig rig;
    rig.Ready();
    rig.Edit(Receipts(), true);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Save();
    rig.Frame(wire::kError, rig.LastHaomaId(wire::kSetChatDefaults),
              {{QStringLiteral("code"), QStringLiteral("persist_failed")}, {QStringLiteral("message"), QStringLiteral("x")}});
    QCOMPARE(rig.Reason(Receipts()), QStringLiteral("persist_failed"));
    QVERIFY(!rig.Draft().refused.contains(Retention()));
    QVERIFY(!rig.Draft().refused.contains(Nick()));
    QVERIFY(rig.Changed(Receipts()));
    QVERIFY(sd::Waiting(rig.Draft()));
    rig.Frame(wire::kNick, rig.LastHaomaId(wire::kSetNick), {{QStringLiteral("nick"), QStringLiteral("bob")}});
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(rig.heardViews.last().Has(em::View::Settings));
}

void SettingsDraftTest::LostConnectionEndsEveryHaomaPart() {
    Rig rig;
    rig.Ready();
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Edit(Retention(), kDay);
    rig.Save();
    const QStringList ids{rig.LastHaomaId(wire::kSetNick), rig.LastHaomaId(wire::kSetChatDefaults)};
    rig.System(system_events::kHaomaConnectionLost);
    for (const QString& key : {Nick(), Retention()}) {
        QCOMPARE(rig.Reason(key), Word(sd::kNotSent));
    }
    QVERIFY(!sd::Waiting(rig.Draft()));
    for (const QString& id : ids) {
        QVERIFY(!id.isEmpty());
        QVERIFY(!rig.dispatcher.IsPending(id));
    }
}

void SettingsDraftTest::NewConnectionEndsThePartsHeldForTheVault() {
    for (const std::string_view event : {system_events::kHaomaConnectionLost, system_events::kHaomaConnectionMade}) {
        Rig rig;
        rig.Ready();
        rig.Edit(Shell(), true);
        rig.Edit(Receipts(), true);
        rig.Edit(Nick(), QStringLiteral("bob"));
        rig.Save();
        rig.System(event);
        QCOMPARE(rig.Reason(Receipts()), Word(sd::kNotSent));
        QCOMPARE(rig.Reason(Nick()), Word(sd::kNotSent));
        QVERIFY(sd::Waiting(rig.Draft()));
        QJsonObject saved = VaultFields();
        saved.insert(Shell(), true);
        rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), saved}});
        QVERIFY(rig.Frames(wire::kSetChatDefaults).isEmpty());
        QVERIFY(rig.Frames(wire::kSetNick).isEmpty());
        QVERIFY(!sd::Waiting(rig.Draft()));
        QVERIFY(!rig.Changed(Shell()));
    }
}

void SettingsDraftTest::RefusedVaultStillSendsHaomaParts() {
    Rig rig;
    rig.Ready();
    rig.Edit(Shell(), true);
    rig.Edit(Retention(), kDay);
    rig.Save();
    rig.KeeperRefused(rig.LastKeeperId(keeper::kWriteSettings), keeper::kCodeResealFailed);
    QCOMPARE(rig.Frames(wire::kSetChatDefaults).size(), 1);
    QCOMPARE(rig.Step(sd::Where::ChatDefaults), SaveStep::Out);
}

void SettingsDraftTest::ChatDefaultsNotSentEndRefused() {
    Rig rig;
    rig.Ready();
    rig.Edit(Receipts(), true);
    rig.store.session.haomaConnected = false;
    rig.Clear();
    rig.Save();
    QVERIFY(rig.outbox.haoma.isEmpty());
    QCOMPARE(rig.Reason(Receipts()), Word(sd::kNotSent));
    QVERIFY(!sd::Waiting(rig.Draft()));
    QVERIFY(rig.heardViews.last().Has(em::View::Settings));
}

void SettingsDraftTest::ChatDefaultsPushFollowsTheDraft() {
    Rig rig;
    rig.Ready();
    rig.Edit(Retention(), kHour);
    rig.Edit(Receipts(), true);
    rig.Frame(wire::kChatDefaultsChanged, {},
              {{QStringLiteral("retention_sec"), kHour}, {QStringLiteral("send_receipts"), false}});
    QVERIFY(!rig.Changed(Retention()));
    QVERIFY(rig.Changed(Receipts()));
}

void SettingsDraftTest::ChatFontScaleIsHeldNeverSent() {
    constexpr double kLarger = 1.1;
    Rig rig;
    rig.Ready();
    QVERIFY(sd::FindField(QStringLiteral("chat_font_scale")) == nullptr);
    rig.Edit(QStringLiteral("chat_font_scale"), kLarger);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Frame(wire::kChatFontScale, {}, {{QStringLiteral("scale"), kLarger}});
    QCOMPARE(rig.store.settings.chatFontScale, kLarger);
    rig.Edit(Shell(), true);
    rig.Edit(Nick(), QStringLiteral("bob"));
    rig.Edit(Receipts(), true);
    rig.Save();
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), VaultFields()}});
    QVERIFY(rig.Frames(wire::kSetChatFontScale).isEmpty());
}

}  
