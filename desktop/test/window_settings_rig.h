
#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QToolButton>

#include <algorithm>
#include <string_view>

#include "src/core/store.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

constexpr int kStubIdleSeconds = 900;
inline QString StubSaveDir() { return QStringLiteral("/home/ann/Downloads"); }
inline QJsonObject StubVaultFields() {
    return {{QStringLiteral("notify_shell_enabled"), true},
            {QStringLiteral("notify_show_sender"), false},
            {QStringLiteral("notify_show_body"), false},
            {QStringLiteral("notifications_on_lock"), false},
            {QStringLiteral("notify_persist_until_open"), false},
            {QStringLiteral("notify_deep_link"), false},
            {QStringLiteral("show_failed_destroy_attempts"), false},
            {QStringLiteral("idle_action"), QStringLiteral("soft-lock")},
            {QStringLiteral("idle_timeout_seconds"), kStubIdleSeconds},
            {QStringLiteral("pin_validity_sec"), 0},
            {QStringLiteral("panic_action"), QStringLiteral("safe-lock")},
            {QStringLiteral("default_save_dir"), StubSaveDir()},
            {QStringLiteral("default_attach_start_dir"), QString()},
            {QStringLiteral("url_force_chooser"), true},
            {QStringLiteral("threat_profile"), QStringLiteral("nobody")}};
}

struct StubTier {
    bool loginForm = true;
    const char* idle = "";
    int idleSeconds = 0;
    int validity = 0;
    const char* panic = "";
    qint64 retention = 0;
    bool shell = false;
    bool sender = false;
    bool disguise = false;
    bool noisy = false;
    bool persist = false;
    bool deepLink = false;
    bool onLock = false;
    bool shareTarget = false;
    bool failedDestroy = false;
};

inline QJsonObject StubPreset(const StubTier& t) {
    return {{QStringLiteral("show_login_form"), t.loginForm},
            {QStringLiteral("say_passphrase_is_default"), t.loginForm},
            {QStringLiteral("idle_action"), QString::fromUtf8(t.idle)},
            {QStringLiteral("idle_timeout_seconds"), t.idleSeconds},
            {QStringLiteral("pin_validity_sec"), t.validity},
            {QStringLiteral("panic_action"), QString::fromUtf8(t.panic)},
            {QStringLiteral("notify_shell_enabled"), t.shell},
            {QStringLiteral("notify_show_sender"), t.sender},
            {QStringLiteral("notify_show_body"), false},
            {QStringLiteral("notify_disguise_enabled"), t.disguise},
            {QStringLiteral("notify_noisy"), t.noisy},
            {QStringLiteral("notify_persist_until_open"), t.persist},
            {QStringLiteral("notify_deep_link"), t.deepLink},
            {QStringLiteral("notifications_on_lock"), t.onLock},
            {QStringLiteral("share_target_enabled"), t.shareTarget},
            {QStringLiteral("show_failed_destroy_attempts"), t.failedDestroy},
            {QStringLiteral("default_retention_sec"), t.retention}};
}

inline QJsonObject StubPresets() {
    constexpr qint64 kHourSeconds = 3600;
    constexpr qint64 kDaySeconds = 24 * kHourSeconds;
    constexpr qint64 kWeekSeconds = 7 * kDaySeconds;
    constexpr qint64 kFourWeekSeconds = 4 * kWeekSeconds;
    constexpr int kNobodyIdle = 900;
    constexpr int kDomesticIdle = 300;
    constexpr int kPowerIdle = 60;
    constexpr int kForceIdle = 30;
    constexpr int kDomesticValidity = 86400;
    constexpr int kPowerValidity = 300;
    constexpr int kForceValidity = 30;
    return {
        {QStringLiteral("nobody"), StubPreset({.loginForm = false,
                                               .idle = "soft-lock",
                                               .idleSeconds = kNobodyIdle,
                                               .retention = kFourWeekSeconds,
                                               .shell = true,
                                               .sender = true,
                                               .noisy = true,
                                               .persist = true,
                                               .deepLink = true,
                                               .onLock = true,
                                               .shareTarget = true,
                                               .failedDestroy = true})},
        {QStringLiteral("domestic"), StubPreset({.idle = "soft-lock",
                                                 .idleSeconds = kDomesticIdle,
                                                 .validity = kDomesticValidity,
                                                 .panic = "safe-lock",
                                                 .retention = kWeekSeconds,
                                                 .shell = true,
                                                 .disguise = true,
                                                 .persist = true,
                                                 .onLock = true})},
        {QStringLiteral("power"), StubPreset({.idle = "safe-lock",
                                              .idleSeconds = kPowerIdle,
                                              .validity = kPowerValidity,
                                              .panic = "hard-lock",
                                              .retention = kDaySeconds,
                                              .shell = true,
                                              .disguise = true})},
        {QStringLiteral("force"), StubPreset({.idle = "hard-lock",
                                              .idleSeconds = kForceIdle,
                                              .validity = kForceValidity,
                                              .panic = "hard-lock",
                                              .retention = kHourSeconds,
                                              .disguise = true})},
    };
}

struct SettingsStub {
    QJsonObject vault = StubVaultFields();
    qsizetype keeperSeen = 0;
    qsizetype haomaSeen = 0;
    QString pin = QStringLiteral("78963");
    QString passphrase = QStringLiteral("good-girls-go-to-heaven");
    bool torPasswordSet = false;
};

inline QJsonObject AnswerSecurity(SettingsStub& stub, const QString& verb, const QJsonObject& args) {
    const auto refused = [](std::string_view code) {
        return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(code)}};
    };
    const QString current = args.value(QStringLiteral("old")).toString();
    const QString next = args.value(QStringLiteral("new")).toString();
    if (verb == nr::Word(em::keeper::kChangePin)) {
        if (current != stub.pin) {
            return refused(em::keeper::kCodeWrongPin);
        }
        stub.pin = next;
        return {{QStringLiteral("ok"), true}, {QStringLiteral("vault_copy"), true}};
    }
    if (verb == nr::Word(em::keeper::kChangePassphrase)) {
        const QString form = current.trimmed().isEmpty() ? QStringLiteral("good-girls-go-to-heaven") : current;
        if (form != stub.passphrase) {
            return refused(em::keeper::kCodeWrongPassphrase);
        }
        stub.passphrase = next;
        return {{QStringLiteral("ok"), true}};
    }
    if (verb == nr::Word(em::keeper::kWriteTorPassword)) {
        const QString password = args.value(QStringLiteral("password")).toString();
        if (std::ranges::any_of(password, [](QChar c) { return c.category() == QChar::Other_Control; })) {
            return refused(em::keeper::kCodeInvalidValue);
        }
        stub.torPasswordSet = !password.isEmpty();
        return {{QStringLiteral("ok"), true}, {QStringLiteral("tor_password_set"), stub.torPasswordSet}};
    }
    return {{QStringLiteral("ok"), true}, {QStringLiteral("arm_keys"), args.value(QStringLiteral("arm_keys"))}};
}

inline void AnswerSettings(NotesWindow& r, SettingsStub& stub) {
    const QList<QByteArray>& lines = r.core.outbox.keeper;
    for (; stub.keeperSeen < lines.size(); ++stub.keeperSeen) {
        const QJsonObject line = QJsonDocument::fromJson(lines.at(stub.keeperSeen)).object();
        const QString verb = line.value(QStringLiteral("verb")).toString();
        if (verb == nr::Word(em::keeper::kChangePin) || verb == nr::Word(em::keeper::kChangePassphrase) ||
            verb == nr::Word(em::keeper::kWriteUnlockKeys) || verb == nr::Word(em::keeper::kWriteTorPassword)) {
            QJsonObject answer = AnswerSecurity(stub, verb, line.value(QStringLiteral("args")).toObject());
            answer.insert(QStringLiteral("id"), line.value(QStringLiteral("id")));
            Keeper(r, answer);
            continue;
        }
        if (verb == nr::Word(em::keeper::kWriteSettings)) {
            const QJsonObject fields =
                line.value(QStringLiteral("args")).toObject().value(QStringLiteral("fields")).toObject();
            for (auto it = fields.begin(); it != fields.end(); ++it) {
                stub.vault.insert(it.key(), it.value());
            }
        } else if (verb == nr::Word(em::keeper::kApplyPreset)) {
            const QString tier = line.value(QStringLiteral("args")).toObject().value(QStringLiteral("preset")).toString();
            const QJsonObject values = StubPresets().value(tier).toObject();
            for (auto it = values.begin(); it != values.end(); ++it) {
                if (it.key() != QStringLiteral("default_retention_sec")) {
                    stub.vault.insert(it.key(), it.value());
                }
            }
            stub.vault.insert(QStringLiteral("threat_profile"), tier);
        } else if (verb != nr::Word(em::keeper::kReadSettings)) {
            continue;
        }
        Keeper(r, {{QStringLiteral("id"), line.value(QStringLiteral("id"))},
                   {QStringLiteral("ok"), true},
                   {QStringLiteral("fields"), stub.vault},
                   {QStringLiteral("tor_password_set"), stub.torPasswordSet},
                   {QStringLiteral("presets"), StubPresets()}});
    }
    const QList<QJsonObject>& frames = r.core.outbox.haoma;
    for (; stub.haomaSeen < frames.size(); ++stub.haomaSeen) {
        const QJsonObject& frame = frames.at(stub.haomaSeen);
        const QString type = frame.value(QStringLiteral("type")).toString();
        QJsonObject payload = frame.value(QStringLiteral("payload")).toObject();
        std::string_view replyType;
        if (type == nr::Word(haoma::wire::kSetNick)) {
            replyType = haoma::wire::kNick;
            payload = {{QStringLiteral("nick"), payload.value(QStringLiteral("nick")).toString().trimmed()}};
        } else if (type == nr::Word(haoma::wire::kSetChatDefaults)) {
            replyType = haoma::wire::kChatDefaultsChanged;
        } else {
            continue;
        }
        const QJsonObject reply{{QStringLiteral("type"), nr::Word(replyType)},
                                {QStringLiteral("id"), frame.value(QStringLiteral("id"))},
                                {QStringLiteral("payload"), payload}};
        r.core.dispatcher.OnHaomaFrame(QJsonDocument(reply).toJson(QJsonDocument::Compact));
    }
}

struct Drawn {
    QString theme;
    double zoom = 0.0;
};

inline void DrawSettings(const NotesWindow& r, Drawn& drawn) {
    const em::SettingsPart& s = r.core.store.settings;
    if (s.theme == drawn.theme && s.zoom == drawn.zoom) {
        return;
    }
    em::theme::Apply(Qapp(), em::theme::FindTheme(s.theme), s.zoom);
    drawn = {.theme = s.theme, .zoom = s.zoom};
}

inline em::SettingsPage* OpenSettings(NotesWindow& r) {
    auto* button = r.window.findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"));
    if (button == nullptr) {
        return nullptr;
    }
    button->click();
    Welcome(r);
    AnswerKeeper(r, em::keeper::kReadSettings,
                 {{QStringLiteral("fields"), StubVaultFields()}, {QStringLiteral("presets"), StubPresets()}});
    QApplication::processEvents();
    return r.window.findChild<em::SettingsPage*>();
}

}  
