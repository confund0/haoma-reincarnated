
#include "test/settings_draft_rig.h"

#include "src/core/secret_text.h"

namespace settings_draft_rig {
namespace {

QString SaveDir() { return QStringLiteral("default_save_dir"); }
QString AttachDir() { return QStringLiteral("default_attach_start_dir"); }
QString Chooser() { return QStringLiteral("url_force_chooser"); }

QString Password() { return QStringLiteral("tor \"pass\" \\ word"); }
QString OtherPassword() { return QStringLiteral("other-one"); }

void Started(Rig& rig, bool systemTor) {
    rig.Keeper({{QStringLiteral("event"), Word(keeper::kStarted)},
                {QStringLiteral("first_run"), false},
                {QStringLiteral("vault_exists"), true},
                {QStringLiteral("mode"), Word(keeper::kModeUnlocked)},
                {QStringLiteral("arm_keys"), QString()},
                {QStringLiteral("system_tor"), systemTor}});
}

void ReadyWith(Rig& rig, bool systemTor) {
    rig.Messenger();
    Started(rig, systemTor);
    rig.Read();
    rig.Clear();
}

QString Write(Rig& rig, const QString& text) {
    em::SecretText secret(em::SecretText::kPassphraseBytes);
    if (!secret.Append(text)) {
        return {};
    }
    return rig.dispatcher.RequestSecret(keeper::kWriteTorPassword, secret);
}

qsizetype FrameIndex(const Rig& rig, std::string_view type) {
    for (qsizetype i = 0; i < rig.outbox.haoma.size(); ++i) {
        if (rig.outbox.haoma.at(i).value(QStringLiteral("type")).toString() == Word(type)) {
            return i;
        }
    }
    return -1;
}

}  

void SettingsDraftTest::FilesAndAdvancedGoInTheVaultWrite() {
    constexpr int kNumber = 5;
    Rig rig;
    rig.Messenger();
    QJsonObject read = VaultFields();
    read.insert(SaveDir(), QString());
    read.insert(AttachDir(), QStringLiteral("/srv/in"));
    read.insert(Chooser(), true);
    rig.Read(read);
    rig.Edit(SaveDir(), QStringLiteral("relative/dir"));
    rig.Edit(SaveDir(), kNumber);
    rig.Edit(AttachDir(), QStringLiteral("/srv/in"));
    QVERIFY(rig.Draft().fields.isEmpty());
    rig.Edit(SaveDir(), QStringLiteral("/srv/out"));
    rig.Edit(AttachDir(), QString());
    rig.Edit(Chooser(), false);
    QVERIFY(rig.Changed(SaveDir()));
    QVERIFY(rig.Changed(AttachDir()));
    QVERIFY(rig.Changed(Chooser()));
    QVERIFY(sd::SectionChanged(rig.store, sd::Section::Files));
    QVERIFY(sd::SectionChanged(rig.store, sd::Section::Advanced));
    QVERIFY(!sd::SectionChanged(rig.store, sd::Section::Tor));
    rig.Save();
    QCOMPARE(rig.Written(), (QJsonObject{{SaveDir(), QStringLiteral("/srv/out")},
                                         {AttachDir(), QString()},
                                         {Chooser(), false}}));
}

void SettingsDraftTest::TorStatusFollowsTheKeeperAndTheVault() {
    Rig rig;
    rig.Messenger();
    Started(rig, true);
    QCOMPARE(QString::fromUtf8(sd::TorStatusOf(rig.store).line), QString());
    QVERIFY(!sd::TorStatusOf(rig.store).warn);
    Started(rig, false);
    QVERIFY(!rig.store.session.systemTor);
    rig.Read();
    QVERIFY(!rig.store.settings.torPasswordSet);
    sd::TorStatus status = sd::TorStatusOf(rig.store);
    QCOMPARE(QString::fromUtf8(status.head), QStringLiteral("Embedded tor — cookie auth"));
    QCOMPARE(QString::fromUtf8(status.line), QStringLiteral("Password override: not set."));
    QVERIFY(!status.warn);

    rig.KeeperOk(Write(rig, Password()), {{QStringLiteral("tor_password_set"), true}});
    status = sd::TorStatusOf(rig.store);
    QVERIFY(QString::fromUtf8(status.line).startsWith(QStringLiteral("Password override: set, and not used")));
    QVERIFY(!status.warn);

    Started(rig, true);
    QVERIFY(rig.store.session.systemTor);
    status = sd::TorStatusOf(rig.store);
    QCOMPARE(QString::fromUtf8(status.head), QStringLiteral("System tor — control-port password"));
    QCOMPARE(QString::fromUtf8(status.line), QStringLiteral("Password: configured."));
    QVERIFY(!status.warn);

    rig.Person(person::kOpenSettings);
    rig.KeeperOk(rig.LastKeeperId(keeper::kReadSettings),
                 {{QStringLiteral("fields"), VaultFields()}, {QStringLiteral("tor_password_set"), false}});
    QVERIFY(!rig.store.settings.torPasswordSet);
    status = sd::TorStatusOf(rig.store);
    QVERIFY(QString::fromUtf8(status.line).startsWith(QStringLiteral("Password: not set")));
    QVERIFY(status.warn);
}

void SettingsDraftTest::TorPasswordWithItsOwnTor() {
    Rig rig;
    ReadyWith(rig, false);
    const std::optional<QJsonObject> sync = sd::SyncArgs(rig.store);
    QVERIFY(sync.has_value());
    QCOMPARE(sync.value_or(QJsonObject())
                 .value(QStringLiteral("settings"))
                 .toObject()
                 .value(QStringLiteral("has_tor_password")),
             QJsonValue(false));
    const QString id = Write(rig, Password());
    QVERIFY(!id.isEmpty());
    QCOMPARE(rig.Lines(keeper::kWriteTorPassword).size(), 1);
    QCOMPARE(rig.Lines(keeper::kWriteTorPassword)
                 .last()
                 .value(QStringLiteral("args"))
                 .toObject()
                 .value(QStringLiteral("password"))
                 .toString(),
             Password());
    rig.KeeperOk(id, {{QStringLiteral("tor_password_set"), true}});
    QVERIFY(rig.store.settings.torPasswordSet);
    QCOMPARE(rig.store.settings.actionAnswerId, id);
    QVERIFY(rig.store.settings.actionAnswerCode.isEmpty());
    QCOMPARE(rig.LastPayload(wire::kSyncSettings)
                 .value(QStringLiteral("settings"))
                 .toObject()
                 .value(QStringLiteral("has_tor_password")),
             QJsonValue(true));
    QVERIFY(rig.Frames(wire::kSetTorPassword).isEmpty());
}

void SettingsDraftTest::TorPasswordWithASystemTor() {
    Rig rig;
    ReadyWith(rig, true);
    const QString first = Write(rig, OtherPassword());
    const QString second = Write(rig, Password());
    rig.KeeperOk(first, {{QStringLiteral("tor_password_set"), true}});
    QVERIFY(rig.Frames(wire::kSetTorPassword).isEmpty());
    QCOMPARE(rig.Frames(wire::kSyncSettings).size(), 1);
    rig.KeeperOk(second, {{QStringLiteral("tor_password_set"), true}});
    QCOMPARE(rig.Frames(wire::kSetTorPassword).size(), 1);
    QCOMPARE(rig.LastPayload(wire::kSetTorPassword), (QJsonObject{{QStringLiteral("password"), Password()}}));
    QVERIFY(!rig.LastHaomaId(wire::kSetTorPassword).isEmpty());
    QVERIFY(FrameIndex(rig, wire::kSyncSettings) < FrameIndex(rig, wire::kSetTorPassword));
    rig.KeeperOk(second, {{QStringLiteral("tor_password_set"), true}});
    QCOMPARE(rig.Frames(wire::kSetTorPassword).size(), 1);
    rig.Frame(wire::kTorPasswordAccepted, rig.LastHaomaId(wire::kSetTorPassword), {});
    QCOMPARE(rig.Frames(wire::kSetTorPassword).size(), 1);
}

void SettingsDraftTest::TorPasswordNotSentOnWhenNoReplyOrNoHaoma() {
    const LogCapture capture;
    const auto zeroed = [](const QString& id) {
        return CapturedLog().contains(QStringLiteral("held Tor password of id \"%1\" zeroed").arg(id));
    };
    Rig rig;
    ReadyWith(rig, true);
    const QString refused = Write(rig, Password());
    rig.KeeperRefused(refused, keeper::kCodeResealFailed);
    QVERIFY(zeroed(refused));
    QCOMPARE(rig.store.settings.actionAnswerCode, Word(keeper::kCodeResealFailed));
    QVERIFY(!rig.store.settings.torPasswordSet);

    const QString lost = Write(rig, Password());
    rig.System(system_events::kHaomaConnectionLost);
    rig.KeeperOk(lost, {{QStringLiteral("tor_password_set"), true}});
    QVERIFY(zeroed(lost));
    QVERIFY(rig.store.settings.torPasswordSet);

    const QString gone = Write(rig, Password());
    rig.System(system_events::kKeeperGone);
    QVERIFY(zeroed(gone));
    rig.Connect();
    rig.KeeperOk(gone, {{QStringLiteral("tor_password_set"), true}});
    QVERIFY(rig.Frames(wire::kSetTorPassword).isEmpty());
}

void SettingsDraftTest::TorPasswordNotSentAfterALock() {
    Rig rig;
    ReadyWith(rig, true);
    const QString idle = Write(rig, Password());
    rig.System(system_events::kIdleTimer);
    QVERIFY(!rig.Lines(keeper::kIdle).isEmpty());
    rig.KeeperOk(idle, {{QStringLiteral("tor_password_set"), true}});
    QVERIFY(rig.Frames(wire::kSetTorPassword).isEmpty());

    Rig keeperLock;
    ReadyWith(keeperLock, true);
    const QString id = Write(keeperLock, Password());
    keeperLock.Mode(keeper::kModeSoftLock);
    keeperLock.KeeperOk(id, {{QStringLiteral("tor_password_set"), true}});
    QVERIFY(keeperLock.Frames(wire::kSetTorPassword).isEmpty());
}

void SettingsDraftTest::TorPasswordOnlyFromASecret() {
    Rig rig;
    ReadyWith(rig, true);
    QVERIFY(rig.dispatcher
                .Request(Source::Keeper, keeper::kWriteTorPassword, {{QStringLiteral("password"), Password()}})
                .isEmpty());
    QVERIFY(rig.dispatcher.Request(Source::Haoma, wire::kSetTorPassword, {{QStringLiteral("password"), Password()}})
                .isEmpty());
    QVERIFY(rig.outbox.keeper.isEmpty());
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void SettingsDraftTest::TorPasswordNeverInTheLog() {
    const LogCapture capture;
    Rig rig;
    ReadyWith(rig, true);
    const QString first = Write(rig, OtherPassword());
    rig.KeeperRefused(first, keeper::kCodeInvalidValue);
    const QString id = Write(rig, Password());
    rig.KeeperOk(id, {{QStringLiteral("tor_password_set"), true}});
    QCOMPARE(rig.Frames(wire::kSetTorPassword).size(), 1);
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(QStringLiteral("pass\\\"")) && !line.contains(QStringLiteral("pass\"")) &&
                     !line.contains(OtherPassword()),
                 qPrintable(line));
    }
}

}  
