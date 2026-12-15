
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace fake_bus {

constexpr int kStartWait = 5000;

constexpr QLatin1StringView kLogind{"org.freedesktop.login1"};
constexpr QLatin1StringView kLogindPath{"/org/freedesktop/login1"};
constexpr QLatin1StringView kManager{"org.freedesktop.login1.Manager"};
constexpr QLatin1StringView kOurSession{"/org/freedesktop/login1/session/c1"};
constexpr QLatin1StringView kSaver{"org.freedesktop.ScreenSaver"};

class FakeLogind : public QDBusVirtualObject {
   public:
    ~FakeLogind() override {
        for (const int fd : readEnds) {
            ::close(fd);
        }
    }
    FakeLogind() = default;
    FakeLogind(const FakeLogind&) = delete;
    FakeLogind& operator=(const FakeLogind&) = delete;
    FakeLogind(FakeLogind&&) = delete;
    FakeLogind& operator=(FakeLogind&&) = delete;

    QList<QVariantList> inhibits;
    std::vector<int> readEnds;
    int busy = 0;
    int refused = 0;
    int deny = 0;
    bool delay = false;
    QList<QDBusMessage> waiting;

    [[nodiscard]] QString introspect(const QString&  ) const override { return {}; }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override {
        if (message.member() == QLatin1StringView("GetSession")) {
            connection.send(message.createReply(QVariant::fromValue(QDBusObjectPath(QString(kOurSession)))));
            return true;
        }
        if (message.member() == QLatin1StringView("Inhibit")) {
            if (message.interface() != kManager || message.signature() != QLatin1StringView("ssss")) {
                connection.send(message.createErrorReply(QDBusError::InvalidSignature, message.signature()));
                return true;
            }
            if (delay) {
                waiting.append(message);
                connection_ = connection;
                return true;
            }
            Answer(message, connection);
            return true;
        }
        return false;
    }

    void Release() {
        const QList<QDBusMessage> answer = std::exchange(waiting, {});
        for (const QDBusMessage& message : answer) {
            Answer(message, connection_);
        }
    }

   private:
    void Answer(const QDBusMessage& message, const QDBusConnection& connection) {
        if (busy > 0) {
            --busy;
            ++refused;
            connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.login1.OperationInProgress"),
                                                     QStringLiteral("in progress")));
            return;
        }
        if (deny > 0) {
            --deny;
            ++refused;
            connection.send(message.createErrorReply(QDBusError::AccessDenied, QStringLiteral("denied")));
            return;
        }
        std::array<int, 2> fds{};
        if (::pipe2(fds.data(), O_CLOEXEC) != 0) {
            connection.send(message.createErrorReply(QDBusError::Failed, QStringLiteral("pipe")));
            return;
        }
        const QDBusUnixFileDescriptor write(fds[1]);
        ::close(fds[1]);
        readEnds.push_back(fds[0]);
        inhibits.append(message.arguments());
        connection.send(message.createReply(QVariant::fromValue(write)));
    }

    QDBusConnection connection_{QStringLiteral("fake")};
};

class FakeSaver : public QDBusVirtualObject {
   public:
    FakeSaver() = default;
    ~FakeSaver() override = default;
    FakeSaver(const FakeSaver&) = delete;
    FakeSaver& operator=(const FakeSaver&) = delete;
    FakeSaver(FakeSaver&&) = delete;
    FakeSaver& operator=(FakeSaver&&) = delete;

    QList<uint> inhibited;
    QList<uint> uninhibited;
    bool delay = false;
    bool refuse = false;
    QList<QDBusMessage> waiting;
    QList<uint> waitingCookies;

    [[nodiscard]] QString introspect(const QString&  ) const override { return {}; }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override {
        const bool inhibit = message.member() == QLatin1StringView("Inhibit");
        const bool uninhibit = message.member() == QLatin1StringView("UnInhibit");
        if (!inhibit && !uninhibit) {
            return false;
        }
        const QLatin1StringView wanted(inhibit ? "ss" : "u");
        if (message.interface() != kSaver || message.signature() != wanted) {
            connection.send(message.createErrorReply(QDBusError::InvalidSignature, message.signature()));
            return true;
        }
        if (inhibit && refuse) {
            connection.send(message.createErrorReply(QDBusError::AccessDenied, QStringLiteral("denied")));
            return true;
        }
        if (inhibit) {
            const uint cookie = ++last_;
            inhibited.append(cookie);
            if (delay) {
                waiting.append(message);
                waitingCookies.append(cookie);
                connection_ = connection;
                return true;
            }
            connection.send(message.createReply(QVariant::fromValue(cookie)));
            return true;
        }
        uninhibited.append(message.arguments().value(0).toUInt());
        connection.send(message.createReply());
        return true;
    }

    void Release() {
        for (qsizetype i = 0; i < waiting.size(); ++i) {
            connection_.send(waiting.at(i).createReply(QVariant::fromValue(waitingCookies.at(i))));
        }
        waiting.clear();
        waitingCookies.clear();
    }

    [[nodiscard]] QList<uint> Held() const {
        QList<uint> held;
        for (const uint cookie : inhibited) {
            if (!uninhibited.contains(cookie)) {
                held.append(cookie);
            }
        }
        return held;
    }

   private:
    uint last_ = 0;
    QDBusConnection connection_{QStringLiteral("fake")};
};

inline bool LetGo(const FakeLogind& logind, std::size_t n) {
    pollfd poll{.fd = logind.readEnds.at(n), .events = POLLIN, .revents = 0};
    return ::poll(&poll, 1, 0) == 1 && (poll.revents & (POLLHUP | POLLIN)) != 0;
}

class PrivateBus {
   public:
    PrivateBus() = default;
    ~PrivateBus() { Stop(); }
    PrivateBus(const PrivateBus&) = delete;
    PrivateBus& operator=(const PrivateBus&) = delete;
    PrivateBus(PrivateBus&&) = delete;
    PrivateBus& operator=(PrivateBus&&) = delete;

    [[nodiscard]] bool Start(QString& why) {
        if (!dir_.isValid()) {
            why = QStringLiteral("no temporary dir");
            return false;
        }
        const QString config = dir_.filePath(QStringLiteral("bus.conf"));
        QFile file(config);
        if (!file.open(QIODevice::WriteOnly)) {
            why = QStringLiteral("cannot write ") + config;
            return false;
        }
        file.write(QStringLiteral("<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
                                  " \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
                                  "<busconfig>\n"
                                  "  <type>session</type>\n"
                                  "  <listen>unix:dir=%1</listen>\n"
                                  "  <auth>EXTERNAL</auth>\n"
                                  "  <policy context=\"default\">\n"
                                  "    <allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
                                  "    <allow eavesdrop=\"true\"/>\n"
                                  "    <allow own=\"*\"/>\n"
                                  "  </policy>\n"
                                  "</busconfig>\n")
                       .arg(dir_.path())
                       .toUtf8());
        file.close();
        bus_.setProcessChannelMode(QProcess::SeparateChannels);
        bus_.start(QStringLiteral("dbus-daemon"), {QStringLiteral("--config-file=") + config,
                                                   QStringLiteral("--nofork"), QStringLiteral("--print-address")});
        if (!bus_.waitForStarted(kStartWait)) {
            why = QStringLiteral("dbus-daemon did not start");
            return false;
        }
        if (!bus_.waitForReadyRead(kStartWait)) {
            why = QString::fromUtf8(bus_.readAllStandardError());
            return false;
        }
        address_ = QString::fromUtf8(bus_.readLine()).trimmed();
        if (address_.isEmpty()) {
            why = QStringLiteral("dbus-daemon printed no address");
            return false;
        }
        fake_ = QDBusConnection::connectToBus(address_, QStringLiteral("fake"));
        if (!fake_.isConnected()) {
            why = fake_.lastError().message();
            return false;
        }
        return true;
    }

    void Stop() {
        if (bus_.state() == QProcess::NotRunning) {
            return;
        }
        QDBusConnection::disconnectFromBus(QStringLiteral("fake"));
        bus_.terminate();
        bus_.waitForFinished(kStartWait);
    }

    [[nodiscard]] const QString& Address() const { return address_; }
    [[nodiscard]] QDBusConnection& Fake() { return fake_; }

    bool Signal(const QString& path, const QString& interface, const QString& name, const QVariantList& args = {}) {
        QDBusMessage signal = QDBusMessage::createSignal(path, interface, name);
        signal.setArguments(args);
        return fake_.send(signal);
    }

   private:
    QTemporaryDir dir_;
    QProcess bus_;
    QString address_;
    QDBusConnection fake_{QStringLiteral("fake")};
};

}  
