
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QTimer>
#include <QVariantMap>

#include <time.h>

#include <array>
#include <chrono>
#include <optional>
#include <utility>

#include "src/app/system_events.h"
#include "src/core/events_map.h"

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcSystem, "haoma.system")

constexpr std::chrono::seconds kSleepHold{4};
constexpr std::chrono::seconds kInhibitRetryWait{1};
constexpr int kInhibitRetries = 5;

constexpr QLatin1StringView kLogind{"org.freedesktop.login1"};
constexpr QLatin1StringView kLogindPath{"/org/freedesktop/login1"};
constexpr QLatin1StringView kLogindManager{"org.freedesktop.login1.Manager"};
constexpr QLatin1StringView kLogindSession{"org.freedesktop.login1.Session"};
constexpr QLatin1StringView kUpower{"org.freedesktop.UPower"};
constexpr QLatin1StringView kUpowerPath{"/org/freedesktop/UPower"};
constexpr QLatin1StringView kProperties{"org.freedesktop.DBus.Properties"};
constexpr QLatin1StringView kInProgress{"org.freedesktop.login1.OperationInProgress"};

struct Screensaver {
    QLatin1StringView service;
    QLatin1StringView path;
};

constexpr auto kScreensavers = std::to_array<Screensaver>({
    {QLatin1StringView("org.freedesktop.ScreenSaver"), QLatin1StringView("/org/freedesktop/ScreenSaver")},
    {QLatin1StringView("org.gnome.ScreenSaver"), QLatin1StringView("/org/gnome/ScreenSaver")},
});
constexpr Screensaver kSaverHold = kScreensavers.front();
constexpr QLatin1StringView kServiceUnknown{"org.freedesktop.DBus.Error.ServiceUnknown"};
constexpr QLatin1StringView kNameHasNoOwner{"org.freedesktop.DBus.Error.NameHasNoOwner"};

struct IdleHold {
    QDBusUnixFileDescriptor fd;
    bool asking = false;
    bool asked = false;
    int retries = 0;
};

struct SaverHold {
    std::optional<uint> cookie;
    bool asking = false;
    bool asked = false;
};

class LinuxSystemEvents : public SystemEvents {
    Q_OBJECT

   public:
    LinuxSystemEvents(QGuiApplication& app, Sink sink);
    void SleepReady() override;
    void KeepAwake(bool on) override;

   private slots:
    void OnPrepareForSleep(bool start);
    void OnPrepareForShutdown(bool start);
    void OnSessionLock();
    void OnScreensaver(bool active);
    void OnUpowerChanged(const QString& interface, const QVariantMap& changed, const QStringList& invalidated);

   private:
    void ListenSystem();
    void ListenSession();
    void FindSession(const QString& id);
    void TakeInhibitor();
    void LetGo(const char* why);
    void FollowIdleHold();
    void AskIdleHold();
    void FollowSaverHold();
    void AskSaverHold();
    void DropCookie(uint cookie);

    QDBusConnection system_ = QDBusConnection::systemBus();
    QDBusConnection session_ = QDBusConnection::sessionBus();
    QDBusUnixFileDescriptor inhibitor_;
    bool asking_ = false;
    bool holding_ = false;
    bool sleeping_ = false;
    int retries_ = 0;
    QTimer hold_;
    bool awake_ = false;
    IdleHold idle_;
    SaverHold saver_;
};

LinuxSystemEvents::LinuxSystemEvents(QGuiApplication& app, Sink sink) : SystemEvents(app, std::move(sink)) {
    hold_.setSingleShot(true);
    hold_.setInterval(kSleepHold);
    connect(&hold_, &QTimer::timeout, this, [this] { LetGo("after the hold's cap"); });
    ListenSystem();
    ListenSession();
}

void LinuxSystemEvents::ListenSystem() {
    if (!system_.isConnected()) {
        qCDebug(lcSystem).noquote() << "no system bus:" << system_.lastError().message()
                                    << "; no logind, no inhibitor, no lid";
        return;
    }
    const bool sleep = system_.connect(kLogind, kLogindPath, kLogindManager, QStringLiteral("PrepareForSleep"), this,
                                       SLOT(OnPrepareForSleep(bool)));
    const bool shutdown = system_.connect(kLogind, kLogindPath, kLogindManager, QStringLiteral("PrepareForShutdown"),
                                          this, SLOT(OnPrepareForShutdown(bool)));
    const bool lid = system_.connect(kUpower, kUpowerPath, kProperties, QStringLiteral("PropertiesChanged"), this,
                                     SLOT(OnUpowerChanged(QString, QVariantMap, QStringList)));
    qCDebug(lcSystem) << "system bus: listening; sleep" << sleep << "shutdown" << shutdown << "lid" << lid;
    FindSession(QStringLiteral("auto"));
    TakeInhibitor();
}

void LinuxSystemEvents::ListenSession() {
    if (!session_.isConnected()) {
        qCDebug(lcSystem).noquote() << "no session bus:" << session_.lastError().message() << "; no screensaver";
        return;
    }
    for (const Screensaver& saver : kScreensavers) {
        const bool ok = session_.connect(saver.service, saver.path, saver.service, QStringLiteral("ActiveChanged"),
                                         this, SLOT(OnScreensaver(bool)));
        qCDebug(lcSystem).noquote() << "session bus: listening to" << saver.service << ok;
    }
}

void LinuxSystemEvents::FindSession(const QString& id) {
    QDBusMessage call = QDBusMessage::createMethodCall(kLogind, kLogindPath, kLogindManager, QStringLiteral("GetSession"));
    call << id;
    auto* watcher = new QDBusPendingCallWatcher(system_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, id](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> reply = *done;
        if (reply.isError()) {
            qCDebug(lcSystem).noquote() << "logind: no session" << id << ":" << reply.error().name();
            const QString fromEnv = qEnvironmentVariable("XDG_SESSION_ID");
            if (id == QLatin1StringView("auto") && !fromEnv.isEmpty()) {
                FindSession(fromEnv);
            }
            return;
        }
        const QString path = reply.value().path();
        const bool ok =
            system_.connect(kLogind, path, kLogindSession, QStringLiteral("Lock"), this, SLOT(OnSessionLock()));
        qCDebug(lcSystem).noquote() << "logind: listening to the session's lock" << path << ok;
    });
}

void LinuxSystemEvents::TakeInhibitor() {
    if (asking_ || inhibitor_.isValid() || sleeping_) {
        return;
    }
    asking_ = true;
    QDBusMessage call = QDBusMessage::createMethodCall(kLogind, kLogindPath, kLogindManager, QStringLiteral("Inhibit"));
    call << QStringLiteral("sleep") << QStringLiteral("Notes") << QStringLiteral("Prepares for sleep")
         << QStringLiteral("delay");
    auto* watcher = new QDBusPendingCallWatcher(system_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        asking_ = false;
        const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *done;
        if (reply.isError()) {
            qCDebug(lcSystem).noquote() << "logind: no sleep inhibitor:" << reply.error().name();
            if (reply.error().name() == kInProgress && retries_ < kInhibitRetries) {
                ++retries_;
                qCDebug(lcSystem) << "logind: asking for the sleep inhibitor again, try" << retries_;
                QTimer::singleShot(kInhibitRetryWait, this, [this] { TakeInhibitor(); });
            }
            return;
        }
        retries_ = 0;
        if (sleeping_) {
            qCDebug(lcSystem) << "logind: sleep inhibitor came during a sleep; not kept";
            return;
        }
        inhibitor_ = reply.value();
        qCDebug(lcSystem) << "logind: sleep inhibitor held" << inhibitor_.isValid();
    });
}

void LinuxSystemEvents::LetGo(const char* why) {
    hold_.stop();
    holding_ = false;
    if (!inhibitor_.isValid()) {
        return;
    }
    inhibitor_ = QDBusUnixFileDescriptor();
    qCDebug(lcSystem) << "logind: sleep inhibitor let go" << why;
}

void LinuxSystemEvents::SleepReady() {
    if (holding_) {
        LetGo("when the lock was done");
    }
}

void LinuxSystemEvents::KeepAwake(bool on) {
    if (on == awake_) {
        return;
    }
    awake_ = on;
    qCInfo(lcSystem) << (on ? "screen kept awake" : "screen may sleep");
    if (on) {
        idle_.asked = false;
        idle_.retries = 0;
        saver_.asked = false;
    }
    FollowIdleHold();
    FollowSaverHold();
}

void LinuxSystemEvents::FollowIdleHold() {
    if (idle_.asking) {
        return;
    }
    if (!awake_ && idle_.fd.isValid()) {
        idle_.fd = QDBusUnixFileDescriptor();
        qCDebug(lcSystem) << "logind idle hold let go";
    } else if (awake_ && !idle_.fd.isValid() && !idle_.asked) {
        AskIdleHold();
    }
}

void LinuxSystemEvents::AskIdleHold() {
    idle_.asking = true;
    idle_.asked = true;
    QDBusMessage call = QDBusMessage::createMethodCall(kLogind, kLogindPath, kLogindManager, QStringLiteral("Inhibit"));
    call << QStringLiteral("idle") << QStringLiteral("Notes") << QStringLiteral("Keeps the screen on")
         << QStringLiteral("block");
    auto* watcher = new QDBusPendingCallWatcher(system_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        idle_.asking = false;
        const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *done;
        if (reply.isError()) {
            qCDebug(lcSystem).noquote() << "logind idle hold refused:" << reply.error().name();
            if (awake_ && reply.error().name() == kInProgress && idle_.retries < kInhibitRetries) {
                ++idle_.retries;
                idle_.asked = false;
                qCDebug(lcSystem) << "logind: asking for the idle hold again, try" << idle_.retries;
                QTimer::singleShot(kInhibitRetryWait, this, [this] { FollowIdleHold(); });
                return;
            }
            qCInfo(lcSystem) << "logind idle hold no";
            FollowIdleHold();
            return;
        }
        idle_.retries = 0;
        qCInfo(lcSystem) << "logind idle hold yes";
        if (!awake_) {
            qCDebug(lcSystem) << "logind idle hold came late; let go";
            return;
        }
        idle_.fd = reply.value();
    });
}

void LinuxSystemEvents::FollowSaverHold() {
    if (saver_.asking) {
        return;
    }
    if (!awake_ && saver_.cookie.has_value()) {
        DropCookie(saver_.cookie.value_or(0));
        saver_.cookie.reset();
    } else if (awake_ && !saver_.cookie.has_value() && !saver_.asked) {
        AskSaverHold();
    }
}

void LinuxSystemEvents::AskSaverHold() {
    saver_.asking = true;
    saver_.asked = true;
    QDBusMessage call =
        QDBusMessage::createMethodCall(kSaverHold.service, kSaverHold.path, kSaverHold.service, QStringLiteral("Inhibit"));
    call.setAutoStartService(false);
    call << QStringLiteral("Notes") << QStringLiteral("Keeps the screen on");
    auto* watcher = new QDBusPendingCallWatcher(session_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        saver_.asking = false;
        const QDBusPendingReply<uint> reply = *done;
        if (reply.isError()) {
            const QString name = reply.error().name();
            const bool none = name == kServiceUnknown || name == kNameHasNoOwner;
            qCInfo(lcSystem) << (none ? "screensaver hold none" : "screensaver hold no");
            qCDebug(lcSystem).noquote() << "screensaver hold refused:" << name;
            FollowSaverHold();
            return;
        }
        qCInfo(lcSystem) << "screensaver hold yes";
        if (!awake_) {
            qCDebug(lcSystem) << "screensaver hold came late; let go";
            DropCookie(reply.value());
            return;
        }
        saver_.cookie = reply.value();
    });
}

void LinuxSystemEvents::DropCookie(uint cookie) {
    QDBusMessage call = QDBusMessage::createMethodCall(kSaverHold.service, kSaverHold.path, kSaverHold.service,
                                                       QStringLiteral("UnInhibit"));
    call.setAutoStartService(false);
    call << cookie;
    session_.send(call);
    qCDebug(lcSystem) << "screensaver hold let go";
}

void LinuxSystemEvents::OnPrepareForSleep(bool start) {
    sleeping_ = start;
    if (start) {
        holding_ = inhibitor_.isValid();
        if (holding_) {
            hold_.start();
        } else {
            qCDebug(lcSystem) << "logind: no sleep inhibitor held; the sleep is not held back";
        }
        Emit(system_events::kSuspend);
        return;
    }
    LetGo("at the resume");
    retries_ = 0;
    TakeInhibitor();
    Emit(system_events::kResume);
}

void LinuxSystemEvents::OnPrepareForShutdown(bool start) {
    if (start) {
        Emit(system_events::kSessionEnding);
    }
}

void LinuxSystemEvents::OnSessionLock() { Emit(system_events::kScreenLock); }

void LinuxSystemEvents::OnScreensaver(bool active) {
    if (active) {
        Emit(system_events::kScreensaver);
    }
}

void LinuxSystemEvents::OnUpowerChanged(const QString& interface, const QVariantMap& changed,
                                        const QStringList&  ) {
    if (interface != kUpower) {
        return;
    }
    const auto closed = changed.constFind(QStringLiteral("LidIsClosed"));
    if (closed != changed.constEnd() && closed->toBool()) {
        Emit(system_events::kLidClosed);
    }
}

}  

std::optional<std::chrono::nanoseconds> SleptSoFar() {
    timespec boot{};
    timespec awake{};
    if (clock_gettime(CLOCK_BOOTTIME, &boot) != 0 || clock_gettime(CLOCK_MONOTONIC, &awake) != 0) {
        return std::nullopt;
    }
    return (std::chrono::seconds(boot.tv_sec) + std::chrono::nanoseconds(boot.tv_nsec)) -
           (std::chrono::seconds(awake.tv_sec) + std::chrono::nanoseconds(awake.tv_nsec));
}

std::unique_ptr<SystemEvents> SystemEvents::Start(QGuiApplication& app, Sink sink) {
    return std::make_unique<LinuxSystemEvents>(app, std::move(sink));
}

}  

#include "system_events_linux.moc"
