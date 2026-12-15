
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include "src/core/settings_draft.h"
#include "src/core/wipe.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/messenger/wipe_block.h"
#include "test/e2e_rig.h"

namespace e2e_rig {

namespace {

namespace wipe = desktop::wipe;

constexpr int kEraseWaitMs = 60000;
constexpr qint64 kHaomadEraseMs = 40000;

constexpr QLatin1StringView kWrongPin{"1111"};

struct Answers {
    QString pin;
    QString word;
};

void TypeAndPress(desktop::WipeBlock* block, const Answers& answers) {
    block->PinField()->setFocus();
    QTest::keyClicks(block->PinField(), answers.pin);
    block->WordField()->setFocus();
    QTest::keyClicks(block->WordField(), answers.word);
    block->Button()->click();
}

}  

void E2eTest::Erase() {
    const QString cfg = runDir_ + QStringLiteral("/cfg-erase");
    QVERIFY2(!QFileInfo::exists(cfg), "the run dir has a cfg-erase already");
    QVERIFY(QDir().mkpath(cfg));
    QVERIFY(QFile::setPermissions(cfg, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused, cfg);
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
    QVERIFY(QFileInfo::exists(cfg + QStringLiteral("/vault.enc")));

    auto* button = app.window().findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"));
    QVERIFY(button != nullptr);
    button->click();
    auto* page = app.window().findChild<desktop::SettingsPage*>();
    QVERIFY(page != nullptr);
    const QList<QPushButton*> items = page->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
    const auto advanced = std::ranges::find(desktop::settings_draft::kSections, desktop::settings_draft::Section::Advanced);
    items.at(advanced - desktop::settings_draft::kSections.begin())->click();
    QApplication::processEvents();
    desktop::WipeBlock* block = page->Wipe();
    QVERIFY(block != nullptr && block->isVisible());

    TypeAndPress(block, {.pin = kWrongPin, .word = QStringLiteral("ERASE")});
    QVERIFY2(QTest::qWaitFor([block] { return !block->Note().isEmpty() && block->Button()->isEnabled(); },
                             kKeeperWaitMs),
             qPrintable(QStringLiteral("the wrong PIN answered: ") + Seen(app)));
    QCOMPARE(block->Note(), QString::fromUtf8(wipe::kWrongPin));
    QVERIFY(QFileInfo::exists(cfg + QStringLiteral("/vault.enc")));

    const QStringList notes = QDir(paths_.dataDir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    const QString keeperLog = QFileInfo(paths_.logFile).absolutePath() + QStringLiteral("/haoma-keeper.log");
    const qint64 logStart = QFileInfo(keeperLog).size();
    QElapsedTimer took;
    took.start();
    TypeAndPress(block, {.pin = kFactoryPin, .word = QStringLiteral("ERASE")});
    QVERIFY2(QTest::qWaitFor([&app] { return app.state().session.beingDestroyed || app.state().session.keeperGone; },
                             kHaomaWaitMs),
             qPrintable(QStringLiteral("destroy_device came: note=") + app.state().wipe.note + QLatin1Char(' ') +
                        Seen(app)));
    QVERIFY(app.window().DestroyNoticeText().startsWith(QStringLiteral("This device is being erased: ")));
    const bool erased = QTest::qWaitFor(
        [&app] { return !app.state().session.beingDestroyed || app.state().session.keeperGone; }, kEraseWaitMs);
    QVERIFY2(erased && !app.state().session.keeperGone && app.state().lock.firstRun &&
                 !app.state().lock.vaultExists,
             qPrintable(QStringLiteral("erased as a first run: ") + Seen(app)));
    QVERIFY2(took.elapsed() < kHaomadEraseMs, qPrintable(QStringLiteral("the erase took %1 ms").arg(took.elapsed())));
    QFile log(keeperLog);
    QVERIFY(log.open(QIODevice::ReadOnly) && log.seek(logStart));
    const QByteArray lines = log.readAll();
    QVERIFY2(lines.contains("erase: haomad has ended") && !lines.contains("did not end within the timeout"),
             "the keeper's log says haomad ended by itself");
    QCOMPARE(QDir(paths_.dataDir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), notes);
    QCOMPARE(app.state().lock.mode, ToQString(desktop::keeper::kModeHardLock));
    QCOMPARE(app.state().lock.screen, desktop::screens::Screen::Cover);
    QStringList left = QDir(cfg).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    left.sort();
    QCOMPARE(left, (QStringList{QStringLiteral("disguise.enc"), QStringLiteral("vault.lock")}));

    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
}

}  
