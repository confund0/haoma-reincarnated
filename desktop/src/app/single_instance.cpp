
#include "src/app/single_instance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QTimer>

#include <chrono>
#include <optional>
#include <utility>

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcInstance, "haoma.instance")

constexpr qsizetype kMaxLineBytes = 512;
constexpr qsizetype kMinTokenBytes = 1;
constexpr qsizetype kMaxTokenBytes = 500;
constexpr int kConnectionTimeoutMs = 1000;
constexpr unsigned char kFirstTokenByte = 0x21;  
constexpr unsigned char kLastTokenByte = 0x7e;   
constexpr qsizetype kNameHexChars = 16;
constexpr std::chrono::milliseconds kLockRetry{250};

bool IsTokenByte(char byte) {
    const auto value = static_cast<unsigned char>(byte);
    return value >= kFirstTokenByte && value <= kLastTokenByte;
}

void SendShow(QLocalSocket& socket, const QByteArray& token, std::chrono::milliseconds wait) {
    QByteArray line = "show";
    if (!token.isEmpty()) {
        line += ' ';
        line += token;
    }
    line += '\n';
    socket.write(line);
    socket.waitForBytesWritten(static_cast<int>(wait.count()));
    socket.disconnectFromServer();
}

std::optional<QByteArray> ParseShowLine(const QByteArray& line) {
    if (line == "show") {
        return QByteArray();
    }
    if (!line.startsWith("show ")) {
        return std::nullopt;
    }
    const QByteArray token = line.mid(5);
    if (token.size() < kMinTokenBytes || token.size() > kMaxTokenBytes) {
        return std::nullopt;
    }
    for (const char byte : token) {
        if (!IsTokenByte(byte)) {
            return std::nullopt;
        }
    }
    return token;
}

}  

QString InstanceName(const QString& dataDir) {
    QString rest;
    QString path = QDir::cleanPath(QFileInfo(dataDir).absoluteFilePath());
    QString canonical = QFileInfo(path).canonicalFilePath();
    while (canonical.isEmpty() && path != QDir::rootPath()) {
        const QFileInfo info(path);
        rest = QStringLiteral("/") + info.fileName() + rest;
        path = info.path();
        canonical = QFileInfo(path).canonicalFilePath();
    }
    path = QDir::cleanPath(canonical + rest);
    const QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("haoma-notes-") + QString::fromLatin1(hash.toHex().left(kNameHexChars));
}

SingleInstance::SingleInstance(Options options, QObject* parent) : QObject(parent), options_(std::move(options)) {}

SingleInstance::Role SingleInstance::Start(const QByteArray& token) {
    const QString lockPath = options_.dir + QStringLiteral("/") + options_.name + QStringLiteral(".lock");
    const QString sockPath = options_.dir + QStringLiteral("/") + options_.name + QStringLiteral(".sock");

    lock_ = std::make_unique<QLockFile>(lockPath);
    if (lock_->tryLock(0)) {
        qCDebug(lcInstance) << "lock taken, listening";
        Listen(sockPath);
        return Role::First;
    }

    if (lock_->error() != QLockFile::LockFailedError) {
        qCDebug(lcInstance) << "lock error, running with no server:" << static_cast<int>(lock_->error());
        return Role::First;
    }

    QElapsedTimer waited;
    waited.start();
    bool logged = false;
    while (true) {
        QLocalSocket socket;
        socket.connectToServer(sockPath);
        if (socket.waitForConnected(static_cast<int>(options_.connectWait.count()))) {
            SendShow(socket, token, options_.connectWait);
            qCDebug(lcInstance) << "lock held, show sent";
            return Role::Second;
        }
        if (!logged) {
            qCDebug(lcInstance) << "lock held and no socket, waiting for the lock";
            logged = true;
        }
        if (lock_->tryLock(static_cast<int>(kLockRetry.count()))) {
            qCDebug(lcInstance) << "lock wait ended: taken";
            Listen(sockPath);
            return Role::First;
        }
        if (waited.durationElapsed() >= options_.lockWait) {
            qCDebug(lcInstance) << "lock wait ended: not taken";
            return Role::Failed;
        }
    }
}

void SingleInstance::Listen(const QString& sockPath) {
    QLocalServer::removeServer(sockPath);
    server_ = std::make_unique<QLocalServer>(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_->listen(sockPath)) {
        qCWarning(lcInstance) << "listen failed; a second launch cannot reach this client:"
                              << server_->errorString();
        server_.reset();
        return;
    }
    connect(server_.get(), &QLocalServer::newConnection, this, &SingleInstance::OnNewConnection);
}

void SingleInstance::StopListening() {
    if (server_) {
        server_->close();
        server_.reset();
    }
}

void SingleInstance::OnNewConnection() {
    while (server_ != nullptr && server_->hasPendingConnections()) {
        QLocalSocket* socket = server_->nextPendingConnection();
        if (socket == nullptr) {
            continue;
        }
        socket->setParent(this);
        socket->setReadBufferSize(kMaxLineBytes + 1);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { ReadLine(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            buffers_.remove(socket);
            socket->deleteLater();
        });
        auto* timer = new QTimer(socket);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, [socket] {
            qCDebug(lcInstance) << "line dropped: timeout";
            socket->close();
        });
        timer->start(kConnectionTimeoutMs);
    }
}

void SingleInstance::ReadLine(QLocalSocket* socket) {
    QByteArray& buffer = buffers_[socket];
    buffer += socket->readAll();

    const qsizetype newline = buffer.indexOf('\n');
    if (newline == -1) {
        if (buffer.size() > kMaxLineBytes) {
            qCDebug(lcInstance) << "line dropped: too long";
            socket->close();
        }
        return;
    }
    if (newline > kMaxLineBytes - 1) {
        qCDebug(lcInstance) << "line dropped: too long";
        socket->close();
        return;
    }

    const QByteArray line = buffer.left(newline);
    const std::optional<QByteArray> token = ParseShowLine(line);
    if (!token.has_value()) {
        qCDebug(lcInstance) << "line dropped: unknown";
        socket->close();
        return;
    }
    emit ShowAsked(*token);
    socket->close();
}

}  
