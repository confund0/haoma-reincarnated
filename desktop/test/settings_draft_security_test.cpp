
#include "test/settings_draft_rig.h"

#include <chrono>
#include <limits>

#include "src/app/idle_timer.h"

namespace settings_draft_rig {
namespace {

QString IdleAction() { return Word(sd::kIdleActionKey); }
QString IdleTimeout() { return Word(sd::kIdleTimeoutKey); }
QString PinValidity() { return Word(sd::kPinValidityKey); }
QString PanicAction() { return Word(sd::kPanicActionKey); }

QJsonObject VaultFieldsWith(const QJsonObject& fields) {
    QJsonObject read = VaultFields();
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        read.insert(it.key(), it.value());
    }
    return read;
}

}  

void SettingsDraftTest::SecurityFieldsGoInTheVaultWrite() {
    constexpr int kTimeout = 600;
    constexpr int kValidity = 30;
    Rig rig;
    rig.Ready();
    rig.Edit(IdleTimeout(), 0);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(IdleAction(), QStringLiteral("hard-lock"));
    rig.Edit(IdleTimeout(), kTimeout);
    rig.Edit(PinValidity(), kValidity);
    rig.Edit(PanicAction(), QStringLiteral("hard-lock"));
    rig.Edit(Shell(), true);
    QCOMPARE(sd::ChangedCount(rig.store), 5);
    QVERIFY(sd::SectionChanged(rig.store, sd::Section::Security));
    QCOMPARE(sd::ChangedFields(rig.store).first(), QStringLiteral("Notifications: Enable per-OS notifications"));
    QCOMPARE(sd::ChangedFields(rig.store).last(), QStringLiteral("Security: Panic action"));
    rig.Save();
    QCOMPARE(rig.Lines(keeper::kWriteSettings).size(), 1);
    const QJsonObject written = rig.Written();
    QCOMPARE(written, (QJsonObject{{IdleAction(), QStringLiteral("hard-lock")},
                                   {IdleTimeout(), kTimeout},
                                   {PinValidity(), kValidity},
                                   {PanicAction(), QStringLiteral("hard-lock")},
                                   {Shell(), true}}));
    QVERIFY(rig.Frames(wire::kSyncSettings).isEmpty());
    rig.KeeperOk(rig.LastKeeperId(keeper::kWriteSettings), {{QStringLiteral("fields"), VaultFieldsWith(written)}});
    QVERIFY(rig.Draft().fields.isEmpty());
    QVERIFY(!sd::Waiting(rig.Draft()));
    QCOMPARE(sd::Saved(rig.store, *sd::FindField(IdleTimeout())), QJsonValue(kTimeout));
    QCOMPARE(sd::Saved(rig.store, *sd::FindField(PanicAction())), QJsonValue(QStringLiteral("hard-lock")));
    const QJsonObject synced =
        rig.LastPayload(wire::kSyncSettings).value(QStringLiteral("settings")).toObject();
    QCOMPARE(synced.value(IdleAction()).toString(), QStringLiteral("hard-lock"));
    QCOMPARE(synced.value(IdleTimeout()).toInt(), kTimeout);
    QCOMPARE(synced.value(PinValidity()).toInt(), kValidity);
    QCOMPARE(synced.value(PanicAction()).toString(), QStringLiteral("hard-lock"));
}

void SettingsDraftTest::EmptyIdleActionIsSafeLock() {
    Rig rig;
    rig.Messenger();
    rig.Read(VaultFieldsWith({{IdleAction(), QString()}}));
    const sd::Field& idle = *sd::FindField(IdleAction());
    QCOMPARE(sd::Saved(rig.store, idle), QJsonValue(QStringLiteral("safe-lock")));
    rig.Edit(IdleAction(), QStringLiteral("safe-lock"));
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(IdleAction(), QString());
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(IdleAction(), QStringLiteral("soft-lock"));
    QVERIFY(rig.Changed(IdleAction()));
    rig.Edit(IdleAction(), QStringLiteral("safe-lock"));
    QVERIFY(rig.Draft().fields.isEmpty());
}

void SettingsDraftTest::ChoiceTakesItsItemsOrTheSavedValue() {
    const QString later = QStringLiteral("a-later-action");
    {
        Rig rig;
        rig.Ready();
        rig.Edit(PanicAction(), later);
        QVERIFY(rig.Draft().fields.isEmpty());
        rig.Edit(PanicAction(), QStringLiteral("self-destruct"));
        QVERIFY(!rig.Changed(PanicAction()));
        rig.Edit(PanicAction(), QStringLiteral("hard-lock"));
        QVERIFY(rig.Changed(PanicAction()));
    }
    Rig rig;
    rig.Messenger();
    rig.Read(VaultFieldsWith({{PanicAction(), later}}));
    rig.Edit(IdleAction(), QStringLiteral("self-destruct"));
    rig.Edit(IdleAction(), 1);
    rig.Edit(PanicAction(), QStringLiteral("soft-lock"));
    rig.Edit(PanicAction(), later);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(PanicAction(), QString());
    QVERIFY(rig.Changed(PanicAction()));
    QCOMPARE(sd::Value(rig.store, *sd::FindField(PanicAction())), QJsonValue(QString()));
    rig.Edit(PanicAction(), later);
    QVERIFY(rig.Draft().fields.isEmpty());
}

static_assert(em::IdleTimer::kDefaultTimeout == std::chrono::seconds(sd::kDefaultIdleSeconds));

void SettingsDraftTest::SecondsTakeWholeNumbersFromTheLeast() {
    constexpr double kHalf = 1.5;
    const qint64 past = qint64{std::numeric_limits<int>::max()} + 1;
    Rig rig;
    rig.Messenger();
    QJsonObject read = VaultFieldsWith({{PinValidity(), kIdleSeconds}});
    read.remove(IdleTimeout());
    rig.Read(read);
    QCOMPARE(sd::Saved(rig.store, *sd::FindField(IdleTimeout())), QJsonValue(sd::kDefaultIdleSeconds));
    rig.Edit(IdleTimeout(), kHalf);
    rig.Edit(IdleTimeout(), QStringLiteral("600"));
    rig.Edit(IdleTimeout(), past);
    rig.Edit(IdleTimeout(), 0);
    rig.Edit(PinValidity(), -1);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(IdleTimeout(), 1);
    QVERIFY(rig.Changed(IdleTimeout()));
    rig.Edit(IdleTimeout(), sd::kDefaultIdleSeconds);
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(IdleTimeout(), std::numeric_limits<int>::max());
    QVERIFY(rig.Changed(IdleTimeout()));
    rig.Edit(PinValidity(), 0);
    QVERIFY(rig.Changed(PinValidity()));
    rig.Save();
    QCOMPARE(rig.Written(),
             (QJsonObject{{IdleTimeout(), std::numeric_limits<int>::max()}, {PinValidity(), 0}}));
}

}  
