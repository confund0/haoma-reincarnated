
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QPushButton>
#include <QToolButton>

#include <cstdint>

#include "src/core/settings_draft.h"
#include "src/ui/messenger/section_tabs.h"
#include "src/ui/messenger/settings_page.h"
#include "test/e2e_rig.h"

namespace e2e_rig {

void E2eTest::initTestCase() {
    QVERIFY2(AbsoluteEnv("HAOMA_E2E_RUN_DIR"), "HAOMA_E2E_RUN_DIR is not an absolute path");
    for (const char* name : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME"}) {
        QVERIFY2(AbsoluteEnv(name), qPrintable(QStringLiteral("%1 is not an absolute path").arg(QLatin1StringView(name))));
    }
    runDir_ = qEnvironmentVariable("HAOMA_E2E_RUN_DIR");
    torBin_ = qEnvironmentVariable("HAOMA_E2E_TOR_BIN");
    QVERIFY2(QFileInfo(runDir_ + QStringLiteral("/bin/haoma-keeper")).isExecutable(),
             "the run dir has no bin/haoma-keeper");
    QApplication::setApplicationName(QStringLiteral("haoma-notes"));
    QApplication::setOrganizationName(QString());
    QApplication::setOrganizationDomain(QString());
    paths_ = desktop::Paths::Standard();
    const QString under = Resolved(runDir_) + QLatin1Char('/');
    for (const QString& path : {paths_.settingsFile, paths_.dataDir, paths_.stateDir, paths_.logFile}) {
        QVERIFY2(Resolved(path).startsWith(under),
                 qPrintable(QStringLiteral("%1 is not under the run dir").arg(path)));
    }
    QVERIFY(QDir().mkpath(paths_.stateDir));
    desktop::log::Options options;
    options.path = paths_.logFile;
    options.level = desktop::log::Level::Debug;
    QVERIFY(desktop::log::Install(options));
#if defined(Q_OS_LINUX)
    QString why;
    QVERIFY2(bus_.Start(why), qPrintable(why));
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", bus_.Address().toUtf8());
    logind_ = std::make_unique<fake_bus::FakeLogind>();
    QVERIFY(bus_.Fake().registerVirtualObject(fake_bus::kLogindPath, logind_.get()));
    QVERIFY(bus_.Fake().registerService(fake_bus::kLogind));
    QVERIFY2(QDBusConnection::systemBus().isConnected(), "the system bus is not the private daemon");
#endif
}

void E2eTest::cleanupTestCase() {
#if defined(Q_OS_LINUX)
    bus_.Fake().unregisterObject(fake_bus::kLogindPath);
    bus_.Stop();
#endif
    desktop::log::Uninstall();
}

std::optional<desktop::KeeperLink::Options> E2eTest::Keeper(QString& refused, const QString& cfg) const {
    QStringList arguments{QStringLiteral("haoma-notes"),
                          QStringLiteral("--cfg-dir"),
                          cfg.isEmpty() ? runDir_ + QStringLiteral("/cfg") : cfg,
                          QStringLiteral("--haoma-keeper-bin"),
                          runDir_ + QStringLiteral("/bin/haoma-keeper"),
                          QStringLiteral("--log-level"),
                          QStringLiteral("debug")};
    if (!torBin_.isEmpty()) {
        arguments << QStringLiteral("--tor-bin") << torBin_;
    }
    const desktop::ParsedCommandLine parsed = desktop::ParseCommandLine(arguments, QStringLiteral("e2e"));
    if (!parsed.run) {
        refused = parsed.output;
        return std::nullopt;
    }
    desktop::KeeperLink::Options keeper;
    keeper.program = desktop::KeeperProgram(parsed.line, QString());
    keeper.arguments = desktop::KeeperArguments(parsed.line, desktop::log::Level::Debug,
                                                desktop::KeeperLogFile(paths_.logFile, true));
    return keeper;
}

void E2eTest::PinOpensPassphraseWindow(App& app) {
    app.Start();
    const bool answered = QTest::qWaitFor(
        [&app] { return !app.state().lock.mode.isEmpty() || app.state().session.keeperGone; }, kKeeperWaitMs);
    QVERIFY2(answered && app.state().lock.mode == ToQString(desktop::keeper::kModeHardLock),
             qPrintable(QStringLiteral("started at hard-lock: ") + Seen(app)));

    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));
    auto* search = app.window().findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QVERIFY(search != nullptr);
    QTest::keyClick(search, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY2(app.state().lock.screen == desktop::screens::Screen::Armed,
             qPrintable(QStringLiteral("the keys arm the field: ") + Seen(app)));
    QTest::keyClicks(search, QString::fromLatin1(kFactoryPin));
    QCOMPARE(search->text(), QString());
    QTest::keyClick(search, Qt::Key_Return);
    QCOMPARE(app.state().lock.pinChecks, 1);
    const bool replied = QTest::qWaitFor(
        [&app] { return app.state().lock.pinChecks == 0 || app.state().session.keeperGone; }, kKeeperWaitMs);
    QVERIFY2(replied && app.state().lock.screen == desktop::screens::Screen::PassphraseWindow,
             qPrintable(QStringLiteral("the PIN opens the passphrase window: ") + Seen(app)));
    QCOMPARE(search->text(), QString());
    QCOMPARE(app.state().lock.mode, ToQString(desktop::keeper::kModeHardLock));
}

void E2eTest::ToMessenger(App& app) {
    TypePassphrase(app, QString::fromLatin1(kDefaultPassphrase));
    const bool unlocked = QTest::qWaitFor(
        [&app] {
            const desktop::screens::Screen screen = app.state().lock.screen;
            return screen == desktop::screens::Screen::Messenger || screen != desktop::screens::Screen::Unlocking ||
                   app.state().session.keeperGone;
        },
        kUnlockWaitMs);
    QVERIFY2(unlocked && app.state().lock.screen == desktop::screens::Screen::Messenger,
             qPrintable(QStringLiteral("the messenger: ") + Seen(app)));
}

void E2eTest::Welcomed(App& app) {
    const bool welcomed = QTest::qWaitFor(
        [&app] {
            return (app.state().session.haomaConnected && !app.state().session.daemonVersion.isEmpty()) ||
                   app.state().lock.screen != desktop::screens::Screen::Messenger ||
                   app.state().session.keeperGone;
        },
        kWelcomeWaitMs);
    QVERIFY2(welcomed && app.state().session.haomaConnected && app.state().session.protocolVersion > 0,
             qPrintable(QStringLiteral("haoma's welcome: ") + Seen(app)));
}

void E2eTest::QuitAndWait(App& app) {
    bool done = false;
    app.SetQuitHooks({.started = {}, .done = [&done] { done = true; }});
    QTest::keyClick(&app.window(), Qt::Key_Q, Qt::ControlModifier);
    QVERIFY(!app.window().isVisible());
    QVERIFY(app.state().lock.quitting);
    const bool ended = QTest::qWaitFor([&done] { return done; }, kLockWaitMs);
    app.SetQuitHooks({});
    QVERIFY2(ended && app.state().lock.locksOut == 0 &&
                 app.state().lock.mode == ToQString(desktop::keeper::kModeHardLock),
             qPrintable(QStringLiteral("the quit ends after lock hard-lock: ") + Seen(app)));
}

void E2eTest::EndsCleanly(App& app, EndOnReturn& end) {
    QVERIFY2(!app.state().session.keeperGone, "the keeper ended before End");
    const App::Ended ended = end.End();
    QVERIFY(ended.notesStopped);
    QVERIFY2(ended.keeperStopped, "the keeper was killed after its cap");
    QVERIFY2(ended.keeperExitedCleanly, "the keeper's exit was not code 0, or it crashed");
}

void E2eTest::HardLockPin() {
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

void E2eTest::Unlock() {
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }

    TypePassphrase(app, QString::fromLatin1(kDefaultPassphrase));
    QVERIFY2(app.state().lock.screen == desktop::screens::Screen::Unlocking,
             qPrintable(QStringLiteral("Enter sends unlock: ") + Seen(app)));
    const bool unlocked = QTest::qWaitFor(
        [&app] {
            const desktop::screens::Screen screen = app.state().lock.screen;
            return (screen == desktop::screens::Screen::Messenger && !app.state().session.apiAddr.isEmpty()) ||
                   (screen != desktop::screens::Screen::Messenger &&
                    screen != desktop::screens::Screen::Unlocking) ||
                   app.state().session.keeperGone;
        },
        kUnlockWaitMs);
    QVERIFY2(unlocked && app.state().lock.mode == ToQString(desktop::keeper::kModeUnlocked) &&
                 app.state().lock.screen == desktop::screens::Screen::Messenger &&
                 !app.state().session.apiAddr.isEmpty(),
             qPrintable(QStringLiteral("the passphrase unlocks with haoma's address: ") + Seen(app)));
    const auto* messenger = app.window().findChild<desktop::MessengerPage*>();
    QVERIFY(messenger != nullptr && messenger->isVisible());
    const auto* landing = app.window().findChild<desktop::LandingPage*>();
    QVERIFY(landing != nullptr && landing->isVisible());

    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }

    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(app.state().lock.reason == ToQString(desktop::keeper::kReasonPerson) &&
                 app.state().session.apiAddr.isEmpty() && !app.state().session.haomaConnected,
             qPrintable(QStringLiteral("lock hard-lock: ") + Seen(app)));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(app.window().findChild<desktop::MessengerPage*>(), nullptr);

    EndsCleanly(app, end);
}

void E2eTest::WrongPassphrase() {
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(app.state().lock.vaultExists, "no vault in the run dir: the case runs after Unlock");
    const auto* error = app.window().findChild<QLabel*>(QStringLiteral("passphraseError"));
    QVERIFY(error != nullptr);
    for (int strike = 1; strike <= desktop::screens::kMaxStrikes; ++strike) {
        TypePassphrase(app, QStringLiteral("not the passphrase"));
        if (QTest::currentTestFailed()) {
            return;
        }
        const bool answered = QTest::qWaitFor(
            [&app] {
                return app.state().lock.screen != desktop::screens::Screen::Unlocking ||
                       app.state().session.keeperGone;
            },
            kUnlockWaitMs);
        if (strike < desktop::screens::kMaxStrikes) {
            QVERIFY2(answered && app.state().lock.screen == desktop::screens::Screen::PassphraseWindow &&
                         error->isVisible() && error->text() == QStringLiteral("Wrong passphrase."),
                     qPrintable(QStringLiteral("a wrong passphrase shows the error: ") + Seen(app)));
        } else {
            QVERIFY2(answered && app.state().lock.screen == desktop::screens::Screen::Cover &&
                         app.state().lock.mode == ToQString(desktop::keeper::kModeHardLock),
                     qPrintable(QStringLiteral("the third wrong passphrase goes back to the cover: ") + Seen(app)));
        }
    }
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

void E2eTest::IdleLocks() {
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    TypePassphrase(app, QString::fromLatin1(kDefaultPassphrase));
    const bool read = QTest::qWaitFor(
        [&app] {
            const desktop::screens::Screen screen = app.state().lock.screen;
            return (screen == desktop::screens::Screen::Messenger && app.state().settings.vaultFieldsRead) ||
                   (screen != desktop::screens::Screen::Messenger &&
                    screen != desktop::screens::Screen::Unlocking) ||
                   app.state().session.keeperGone;
        },
        kUnlockWaitMs);
    QVERIFY2(read && app.state().lock.screen == desktop::screens::Screen::Messenger &&
                 app.state().settings.vaultFieldsRead,
             qPrintable(QStringLiteral("the messenger and the vault's settings: ") + Seen(app)));
    const int seconds =
        app.state().settings.vaultFields.value(QLatin1StringView("idle_timeout_seconds")).toInt();
    QVERIFY2(seconds > 0, "read_settings holds idle_timeout_seconds");
    QVERIFY(app.idleTimer().Running());
    QCOMPARE(app.idleTimer().Timeout(), std::chrono::milliseconds(std::chrono::seconds(seconds)));

    desktop::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnAction(Source::System, desktop::system_events::kLidClosed);
    QCOMPARE(app.state().lock.screen, desktop::screens::Screen::Cover);
    QCOMPARE(app.state().lock.locksOut, 1);
    QVERIFY(!app.idleTimer().Running());
    auto* search = app.window().findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QVERIFY(search != nullptr);
    QTest::keyClick(search, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(app.state().lock.screen, desktop::screens::Screen::Cover);
    const bool answered = QTest::qWaitFor(
        [&app] { return app.state().lock.locksOut == 0 || app.state().session.keeperGone; }, kLockWaitMs);
    QVERIFY2(answered && app.state().lock.reason == ToQString(desktop::keeper::kReasonIdle) &&
                 app.state().lock.mode != ToQString(desktop::keeper::kModeUnlocked),
             qPrintable(QStringLiteral("lid close runs the idle action: ") + Seen(app)));
    QVERIFY(QTest::qWaitFor([&app] { return app.window().centralWidget()->isEnabled(); }, kKeeperWaitMs));
    QTest::keyClick(search, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY2(app.state().lock.screen == desktop::screens::Screen::Armed,
             qPrintable(QStringLiteral("the keys arm the field after idle's reply: ") + Seen(app)));

    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

void E2eTest::SuspendLocks() {
#if defined(Q_OS_LINUX)
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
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
    QVERIFY2(!logind_->readEnds.empty(), "the App took no sleep inhibitor");
    const std::size_t held = logind_->readEnds.size() - 1;
    QVERIFY(!fake_bus::LetGo(*logind_, held));

    const pid_t keeperPid = KeeperPid();
    QVERIFY2(keeperPid > 0, "no haoma-keeper child of this process");
    QVERIFY(::kill(keeperPid, SIGSTOP) == 0);
    QElapsedTimer clock;
    clock.start();
    const bool sent =
        bus_.Signal(fake_bus::kLogindPath, fake_bus::kManager, QStringLiteral("PrepareForSleep"), {true});
    QTest::qWait(kKeeperStoppedMs);
    const bool heldWhileStopped = !fake_bus::LetGo(*logind_, held);
    const int locksOutWhileStopped = app.state().lock.locksOut;
    QVERIFY(::kill(keeperPid, SIGCONT) == 0);
    QVERIFY(sent);
    QVERIFY2(locksOutWhileStopped == 1 && app.state().lock.screen == desktop::screens::Screen::Cover,
             qPrintable(QStringLiteral("the suspend sends the idle lock: ") + Seen(app)));
    QVERIFY2(heldWhileStopped, "the sleep inhibitor was let go before the keeper answered the lock");
    QVERIFY2(QTest::qWaitFor([this, held] { return fake_bus::LetGo(*logind_, held); }, kLockWaitMs),
             "the sleep inhibitor was never let go");
    const qint64 letGoMs = clock.elapsed();
    QVERIFY2(letGoMs < kBeforeSleepCapMs,
             qPrintable(QStringLiteral("let go after %1 ms: the cap's, not the app's").arg(letGoMs)));
    QVERIFY2(app.state().lock.locksOut == 0 &&
                 app.state().lock.reason == ToQString(desktop::keeper::kReasonIdle) &&
                 app.state().lock.mode != ToQString(desktop::keeper::kModeUnlocked),
             qPrintable(QStringLiteral("the suspend runs the idle action: ") + Seen(app)));

    const qsizetype taken = logind_->inhibits.size();
    QVERIFY(bus_.Signal(fake_bus::kLogindPath, fake_bus::kManager, QStringLiteral("PrepareForSleep"), {false}));
    QVERIFY2(QTest::qWaitFor([this, taken] { return logind_->inhibits.size() == taken + 1; }, kKeeperWaitMs),
             "the resume took no new inhibitor");
    QVERIFY(!fake_bus::LetGo(*logind_, held + 1));

    QVERIFY(QTest::qWaitFor([&app] { return app.window().centralWidget()->isEnabled(); }, kKeeperWaitMs));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("logind is Linux only");
#endif
}

void E2eTest::Panic() {
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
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
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }

    const auto panicGave = [&app](std::string_view mode) {
        return QTest::qWaitFor(
            [&app, mode] {
                return (app.state().lock.locksOut == 0 && app.state().lock.mode == ToQString(mode)) ||
                       app.state().session.keeperGone;
            },
            kLockWaitMs);
    };
    QWindow* window = app.window().windowHandle();
    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY(QTest::qWaitFor([&app] { return app.state().lock.screen == desktop::screens::Screen::Cover; },
                            kKeeperWaitMs));
    QVERIFY2(panicGave(desktop::keeper::kModeSoftLock) &&
                 app.state().lock.reason == ToQString(desktop::keeper::kReasonPanic),
             qPrintable(QStringLiteral("Ctrl+Shift+P runs the panic action: ") + Seen(app)));
    QVERIFY2(app.state().session.haomaConnected && !app.state().session.apiAddr.isEmpty(),
             qPrintable(QStringLiteral("soft-lock keeps the connection to haoma: ") + Seen(app)));

    QVERIFY(QTest::qWaitFor([&app] { return app.window().centralWidget()->isEnabled(); }, kKeeperWaitMs));
    const std::uint64_t refusals = app.state().lock.refusedCount;
    for (int i = 0; i < 3; ++i) {
        QTest::keyClick(window, Qt::Key_Escape);
    }
    QCOMPARE(app.state().lock.locksOut, 1);
    QVERIFY2(panicGave(desktop::keeper::kModeSoftLock) && !app.state().session.keeperGone &&
                 app.state().lock.refusedCount == refusals &&
                 app.state().lock.reason == ToQString(desktop::keeper::kReasonPanic) &&
                 app.state().lock.screen == desktop::screens::Screen::Cover,
             qPrintable(QStringLiteral("triple Escape runs panic again: ") + Seen(app)));

    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

void E2eTest::Settings() {
    const qint64 logStart = QFileInfo(runDir_ + QStringLiteral("/cfg/haoma.log")).size();
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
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
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* button = app.window().findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"));
    QVERIFY(button != nullptr);
    button->click();
    const bool read = QTest::qWaitFor(
        [&app] {
            return (app.state().settings.vaultFieldsRead && app.state().settings.synced) ||
                   app.state().session.keeperGone;
        },
        kKeeperWaitMs);
    QVERIFY2(read && app.state().settings.vaultFieldsRead && app.state().settings.synced,
             qPrintable(QStringLiteral("the vault fields read and sync_settings sent: ") + Seen(app)));

    auto* page = app.window().findChild<desktop::SettingsPage*>();
    QVERIFY(page != nullptr);
    const QString key = QStringLiteral("notify_show_body");
    QCheckBox* body = nullptr;
    for (QCheckBox* box : page->findChildren<QCheckBox*>(QStringLiteral("settingsSwitch"))) {
        body = box->property("key").toString() == key ? box : body;
    }
    auto* nick = page->findChild<QLineEdit*>(QStringLiteral("settingsNick"));
    QVERIFY(body != nullptr && body->isEnabled() && nick != nullptr && nick->isEnabled());
    const bool was = body->isChecked();
    const auto haomaTook = [this, logStart](bool on) {
        QFile log(runDir_ + QStringLiteral("/cfg/haoma.log"));
        if (!log.open(QIODevice::ReadOnly) || !log.seek(logStart)) {
            return false;
        }
        const QByteArray want = QByteArrayLiteral("notify_show_body=") + (on ? "true" : "false");
        const QList<QByteArray> lines = log.readAll().split('\n');
        return std::ranges::any_of(lines, [&want](const QByteArray& line) {
            return line.contains("settings snapshot updated") && line.contains(want);
        });
    };
    QVERIFY2(QTest::qWaitFor([&haomaTook, was] { return haomaTook(was); }, kHaomaWaitMs),
             "haoma took the snapshot sent after the welcome");
    body->click();
    nick->setFocus();
    nick->selectAll();
    QTest::keyClicks(nick, QStringLiteral("e2e self"));
    auto* levels = page->findChild<QComboBox*>(QStringLiteral("settingsLevels"));
    QVERIFY(levels != nullptr && levels->isEnabled());
    const bool receipts = app.state().settings.defaultSendReceipts;
    emit levels->activated(levels->findText(QStringLiteral("1h")));
    page->findChild<QPushButton*>(QStringLiteral("settingsSave"))->click();
    QVERIFY(desktop::settings_draft::Waiting(app.state().drafts.settings));
    const bool saved = QTest::qWaitFor(
        [&app] { return !desktop::settings_draft::Waiting(app.state().drafts.settings) || app.state().session.keeperGone; },
        kHaomaWaitMs);
    const desktop::SettingsDraft& draft = app.state().drafts.settings;
    QVERIFY2(saved && draft.fields.isEmpty() && draft.refused.isEmpty(),
             qPrintable(QStringLiteral("every part saved; reasons: ") + QStringList(draft.refused.keys()).join(u',') +
                        QStringLiteral(" ") + Seen(app)));
    QCOMPARE(app.state().settings.vaultFields.value(key).toBool(), !was);
    QCOMPARE(app.state().settings.selfNick, QStringLiteral("e2e self"));
    constexpr std::uint64_t kHour = 3600;
    QCOMPARE(app.state().settings.defaultRetentionSec, kHour);
    QCOMPARE(app.state().settings.defaultSendReceipts, receipts);
    QVERIFY2(QTest::qWaitFor([&haomaTook, was] { return haomaTook(!was); }, kHaomaWaitMs),
             "haoma took the snapshot sent after the saved write");

    auto* tabs = app.window().findChild<desktop::SectionTabs*>();
    emit tabs->tabCloseRequested(tabs->indexOf(page));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(app.window().findChild<desktop::SettingsPage*>() == nullptr);
    button->click();
    page = app.window().findChild<desktop::SettingsPage*>();
    QVERIFY(page != nullptr);
    body = nullptr;
    for (QCheckBox* box : page->findChildren<QCheckBox*>(QStringLiteral("settingsSwitch"))) {
        body = box->property("key").toString() == key ? box : body;
    }
    QVERIFY(body != nullptr);
    QCOMPARE(body->isChecked(), !was);
    QCOMPARE(page->findChild<QLineEdit*>(QStringLiteral("settingsNick"))->text(), QStringLiteral("e2e self"));
    QCOMPARE(page->findChild<QComboBox*>(QStringLiteral("settingsLevels"))->currentText(), QStringLiteral("1h"));

    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

}  

int main(int argc, char** argv) {
#if defined(Q_OS_LINUX)
    e2e_peer::KeepFromChildren();
#endif
    for (const char* name : {"DBUS_SYSTEM_BUS_ADDRESS", "DBUS_SESSION_BUS_ADDRESS"}) {
        qputenv(name, "unix:path=/nonexistent/no-bus");
    }
    QApplication app(argc, argv);
    e2e_rig::E2eTest test;
    return QTest::qExec(&test, argc, argv);
}
