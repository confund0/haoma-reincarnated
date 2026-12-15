
#pragma once

#include <QtTest/QtTest>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>

#include <algorithm>
#include <csignal>
#include <memory>
#include <optional>

#include "src/app/app.h"
#include "src/app/command_line.h"
#include "src/app/keeper_link.h"
#include "src/app/local_settings.h"
#include "src/app/log.h"
#include "src/core/events_map.h"
#include "src/core/screens.h"
#include "src/ui/cover_window.h"
#include "src/ui/landing_page.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/passphrase_field.h"
#if defined(Q_OS_LINUX)
#include <QDBusConnection>

#include <sys/types.h>
#include <unistd.h>

#include "test/e2e_peer.h"
#include "test/fake_bus.h"
#endif
#include "src/ui/messenger/chat_list.h"
#include "src/ui/messenger/timeline_list.h"

namespace e2e_rig {

namespace desktop = haoma::desktop;
using desktop::App;
using desktop::Source;

constexpr int kKeeperWaitMs = 10000;
constexpr int kUnlockWaitMs = 120000;
constexpr int kLockWaitMs = 30000;
constexpr int kWelcomeWaitMs = 15000;
constexpr qint64 kBeforeSleepCapMs = 3000;
constexpr int kKeeperStoppedMs = 500;
constexpr int kPairWaitMs = 420000;
constexpr int kLinkWaitMs = 700000;
constexpr int kLinkCheckWaitMs = 200000;
constexpr const char* kAppDestroyPin = "2468";
constexpr const char* kSiblingDestroyPin = "1357";
constexpr int kHaomaWaitMs = 15000;
constexpr int kSendWaitMs = 225000;
constexpr int kInboundWaitMs = 180000;
constexpr int kReadWaitMs = 75000;
constexpr int kFileReadyWaitMs = 180000;
constexpr int kFileSentWaitMs = 45000;
constexpr int kResetWaitMs = 180000;
constexpr int kRingWaitMs = 45000;
constexpr int kDeclineWaitMs = 25000;
constexpr int kCallEndWaitMs = 60000;
constexpr int kAnswerWaitMs = 25000;
constexpr int kPeerEndedWaitMs = 40000;
constexpr int kAcceptedWaitMs = 45000;
constexpr int kStreamSampleWaitMs = 10000;
constexpr int kUnreadHoldMs = 2000;
constexpr QLatin1StringView kFactoryPin{"78963"};
constexpr QLatin1StringView kDefaultPassphrase{"good-girls-go-to-heaven"};

inline QApplication& Qapp() { return *qobject_cast<QApplication*>(QCoreApplication::instance()); }

inline QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

inline QString Seen(const App& app) {
    return QStringLiteral(
               "saw mode=%1 reason=%2 screen=%3 keeper_gone=%4 haoma_address=%5 haoma_connected=%6 "
               "welcome=%7")
        .arg(app.state().lock.mode.isEmpty() ? QStringLiteral("-") : app.state().lock.mode,
             app.state().lock.reason.isEmpty() ? QStringLiteral("-") : app.state().lock.reason,
             ToQString(desktop::screens::ScreenWord(app.state().lock.screen)),
             app.state().session.keeperGone ? QStringLiteral("yes") : QStringLiteral("no"),
             app.state().session.apiAddr.isEmpty() ? QStringLiteral("no") : QStringLiteral("yes"),
             app.state().session.haomaConnected ? QStringLiteral("yes") : QStringLiteral("no"),
             app.state().session.daemonVersion.isEmpty() ? QStringLiteral("no") : QStringLiteral("yes"));
}

class EndOnReturn {
   public:
    explicit EndOnReturn(App& app) : app_(app) {}
    ~EndOnReturn() {
        if (!ended_) {
            (void)app_.End();
        }
    }
    EndOnReturn(const EndOnReturn&) = delete;
    EndOnReturn& operator=(const EndOnReturn&) = delete;
    EndOnReturn(EndOnReturn&&) = delete;
    EndOnReturn& operator=(EndOnReturn&&) = delete;

    App::Ended End() {
        ended_ = true;
        return app_.End();
    }

   private:
    App& app_;
    bool ended_ = false;
};

inline QString Resolved(const QString& path) {
    QFileInfo info(QDir::cleanPath(path));
    QString rest;
    while (!info.exists() && !info.isRoot()) {
        rest.prepend(QLatin1Char('/') + info.fileName());
        info = QFileInfo(info.path());
    }
    return QDir::cleanPath(info.canonicalFilePath() + rest);
}

#if defined(Q_OS_LINUX)
inline pid_t KeeperPid() {
    const QString self = QString::number(::getpid());
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& pid : pids) {
        QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
        if (!stat.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QString line = QString::fromUtf8(stat.readAll());
        const qsizetype open = line.indexOf(QLatin1Char('('));
        const qsizetype close = line.lastIndexOf(QLatin1Char(')'));
        if (open < 0 || close < open) {
            continue;
        }
        const QStringList rest = line.mid(close + 2).split(QLatin1Char(' '));
        if (line.mid(open + 1, close - open - 1) == QLatin1StringView("haoma-keeper") && rest.size() > 1 &&
            rest.at(0) != QLatin1StringView("Z") && rest.at(1) == self) {
            return static_cast<pid_t>(pid.toInt());
        }
    }
    return 0;
}
#endif

inline bool AbsoluteEnv(const char* name) {
    const QString value = qEnvironmentVariable(name);
    return !value.isEmpty() && QDir::isAbsolutePath(value);
}

inline void TypePassphrase(const App& app, const QString& passphrase) {
    auto* field = app.window().findChild<desktop::PassphraseField*>();
    QVERIFY(field != nullptr && field->isVisible());
    QTest::keyClicks(field, passphrase);
    QTest::keyClick(field, Qt::Key_Return);
}

class E2eTest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase();
    void cleanupTestCase();
    void HardLockPin();
    void Unlock();
    void WrongPassphrase();
    void IdleLocks();
    void SuspendLocks();
    void Panic();
    void Pair();
    void ReadReceipt();
    void Mute();
    void Search();
    void Send();
    void Reply();
    void Edit();
    void Delete();
    void React();
    void SaveFile();
    void ShowImage();
    void SendFile();
    void ViewFiles();
    void PasteImage();
    void ResetTor();
    void CallDeclined();
    void CallNoAnswer();
    void CallAnswered();
    void Details();
    void Contacts();
    void Link();
    void Settings();
    void Credentials();
    void Erase();

   private:
    QString OpenChatOf(App& app, const QString& peerId);
    void PinOpensPassphraseWindow(App& app);
    void ToMessenger(App& app);
    void Welcomed(App& app);
    void QuitAndWait(App& app);
    void EndsCleanly(App& app, EndOnReturn& end);

    [[nodiscard]] std::optional<desktop::KeeperLink::Options> Keeper(QString& refused, const QString& cfg = {}) const;

    QString runDir_;
    QString torBin_;
    desktop::Paths paths_;
#if defined(Q_OS_LINUX)
    fake_bus::PrivateBus bus_;
    std::unique_ptr<fake_bus::FakeLogind> logind_;
    e2e_peer::PeerLink peer_;
    bool peerOpen_ = false;
    QString pairedPeer_;
    QString pairMsgId_;
    QString replyMsgId_;
    QString sentFileId_;
#endif
};

}  
