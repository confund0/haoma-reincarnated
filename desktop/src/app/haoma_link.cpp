
#include "src/app/haoma_link.h"

#include <QAbstractSocket>
#include <QByteArrayView>
#include <QChar>
#include <QFile>
#include <QFileDevice>
#include <QList>
#include <QLoggingCategory>
#include <QNetworkRequest>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslSocket>
#include <QUrl>
#include <QWebSocket>

#include <algorithm>
#include <cstring>
#include <utility>

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcLink, "haoma.link")

constexpr QFileDevice::Permissions kModeBits =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup |
    QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther |
    QFileDevice::ExeOther;
constexpr QFileDevice::Permissions kMode600 = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

void Zero(QByteArray& bytes) {
    if (!bytes.isEmpty()) {
        ::explicit_bzero(bytes.data(), static_cast<std::size_t>(bytes.size()));
    }
}

QSslCertificate ReadCertificate(const QString& path, QString& why) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        why = file.errorString();
        return QSslCertificate();
    }
    const QList<QSslCertificate> certificates = QSslCertificate::fromData(file.readAll(), QSsl::Pem);
    if (certificates.isEmpty() || certificates.first().isNull()) {
        why = QStringLiteral("no PEM certificate in it");
        return QSslCertificate();
    }
    return certificates.first();
}

QByteArray ReadBearer(const QString& path, QString& why) {
#if defined(Q_OS_UNIX)
    const QFileDevice::Permissions mode = QFile::permissions(path) & kModeBits;
    if (QFile::exists(path) && mode != kMode600) {
        why = QStringLiteral("its mode is not 600");
        return {};
    }
#endif
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        why = file.errorString();
        return {};
    }
    QByteArray text = file.readAll();
    qsizetype begin = 0;
    qsizetype end = text.size();
    while (begin < end && QChar::isSpace(static_cast<unsigned char>(text.at(begin)))) {
        ++begin;
    }
    while (end > begin && QChar::isSpace(static_cast<unsigned char>(text.at(end - 1)))) {
        --end;
    }
    QByteArray header;
    if (end > begin) {
        constexpr QByteArrayView kScheme{"Bearer "};
        header.reserve(kScheme.size() + (end - begin));
        header.append(kScheme).append(QByteArrayView(text).sliced(begin, end - begin));
    }
    Zero(text);
    if (header.isEmpty()) {
        why = QStringLiteral("it is empty");
    }
    return header;
}

}  

HaomaLink::HaomaLink(Hooks hooks) : HaomaLink(std::move(hooks), Timing{}) {}

HaomaLink::HaomaLink(Hooks hooks, Timing timing)
    : hooks_(std::move(hooks)), timing_(timing), wait_(timing.firstWait) {
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, [this] {
        if (active_ && socket_ == nullptr) {
            Dial();
        }
    });
    silence_.setSingleShot(true);
    connect(&silence_, &QTimer::timeout, this, &HaomaLink::OnSilence);
}

HaomaLink::~HaomaLink() { Close(); }

void HaomaLink::Follow(const Target& target) {
    if (closed_) {
        return;
    }
    if (target.addr.isEmpty()) {
        Stop();
        return;
    }
    if (active_ && target == target_) {
        return;
    }
    if (active_) {
        qCDebug(lcLink).noquote() << "haoma's address changed to" << target.addr << "; the connection is dropped";
    }
    target_ = target;
    active_ = true;
    retry_.stop();
    wait_ = timing_.firstWait;
    gotFrame_ = false;
    if (DropSocket()) {
        hooks_.onLost();
        if (!active_ || !(target_ == target) || socket_ != nullptr || retry_.isActive()) {
            return;
        }
    }
    Dial();
}

void HaomaLink::Stop() {
    if (!active_) {
        return;
    }
    qCDebug(lcLink) << "stop: haoma's address is gone";
    active_ = false;
    target_ = {};
    retry_.stop();
    wait_ = timing_.firstWait;
    gotFrame_ = false;
    if (DropSocket()) {
        hooks_.onLost();
    }
}

void HaomaLink::Close() {
    closed_ = true;
    active_ = false;
    target_ = {};
    retry_.stop();
    (void)DropSocket();
}

void HaomaLink::Send(const QByteArray& frame) {
    if (!made_ || socket_ == nullptr) {
        qCDebug(lcLink) << "no connection; a frame dropped";
        return;
    }
    socket_->sendTextMessage(QString::fromUtf8(frame));
}

std::chrono::milliseconds HaomaLink::NextWait() const {
    return retry_.isActive() ? retry_.intervalAsDuration() : std::chrono::milliseconds{0};
}

void HaomaLink::Dial() {
    ++dials_;
    const std::uint64_t gen = ++gen_;
    QString why;
    pinned_ = ReadCertificate(target_.certPath, why);
    if (pinned_.isNull()) {
        qCDebug(lcLink).noquote() << "dial" << dials_ << ": the certificate" << target_.certPath << "is refused:" << why;
        Retry();
        return;
    }
    QByteArray bearer = ReadBearer(target_.tokenPath, why);
    if (bearer.isEmpty()) {
        qCDebug(lcLink).noquote() << "dial" << dials_ << ": the token file" << target_.tokenPath << "is refused:" << why;
        Retry();
        return;
    }

    socket_ = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setCaCertificates({pinned_});
    ssl.setProtocol(QSsl::TlsV1_3OrLater);
    ssl.setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket_->setSslConfiguration(ssl);

    connect(socket_, &QWebSocket::connected, this, [this, gen] { OnConnected(gen); }, Qt::QueuedConnection);
    connect(socket_, &QWebSocket::disconnected, this, [this, gen] { OnDisconnected(gen); }, Qt::QueuedConnection);
    connect(
        socket_, &QWebSocket::textMessageReceived, this,
        [this, gen](const QString& text) { OnText(gen, text); }, Qt::QueuedConnection);
    connect(
        socket_, &QWebSocket::binaryMessageReceived, this, [this, gen] { OnBinary(gen); }, Qt::QueuedConnection);
    connect(
        socket_, &QWebSocket::errorOccurred, this, [this, gen] { OnDisconnected(gen); }, Qt::QueuedConnection);
    connect(socket_, &QWebSocket::sslErrors, this, [this, gen](const QList<QSslError>& errors) {
        if (gen != gen_) {
            return;
        }
        for (const QSslError& error : errors) {
            qCDebug(lcLink).noquote() << "TLS error:" << error.errorString();
        }
    });

    QNetworkRequest request(QUrl(QStringLiteral("wss://%1/ws").arg(target_.addr)));
    request.setRawHeader(QByteArrayLiteral("Authorization"), bearer);
    bearer = QByteArray();
    qCDebug(lcLink).noquote() << "dial" << dials_ << "to" << target_.addr;
    silence_.start(timing_.welcomeWait);
    socket_->open(request);
}

void HaomaLink::Retry() {
    if (!active_) {
        return;
    }
    if (gotFrame_) {
        wait_ = timing_.firstWait;
        gotFrame_ = false;
    }
    qCDebug(lcLink) << "dial again in" << wait_.count() << "ms";
    retry_.start(wait_);
    wait_ = std::min(wait_ * 2, timing_.maxWait);
}

bool HaomaLink::DropSocket() {
    ++gen_;
    silence_.stop();
    if (socket_ != nullptr) {
        QObject::disconnect(socket_, nullptr, this, nullptr);
        socket_->abort();
        socket_->deleteLater();
        socket_ = nullptr;
    }
    const bool wasMade = made_;
    made_ = false;
    return wasMade;
}

void HaomaLink::OnConnected(std::uint64_t gen) {
    if (gen != gen_ || socket_ == nullptr) {
        return;
    }
    if (socket_->sslConfiguration().peerCertificate() != pinned_) {
        qCDebug(lcLink) << "the peer's certificate is not the pinned one; the connection is dropped";
        (void)DropSocket();
        Retry();
        return;
    }
    made_ = true;
    gotFrame_ = false;
    qCDebug(lcLink) << "connection made, dial" << dials_;
    hooks_.onMade();
}

void HaomaLink::OnDisconnected(std::uint64_t gen) {
    if (gen != gen_ || socket_ == nullptr || socket_->state() != QAbstractSocket::UnconnectedState) {
        return;
    }
    qCDebug(lcLink).noquote() << "connection lost: close code" << static_cast<int>(socket_->closeCode())
                              << "socket error" << socket_->errorString();
    const bool wasMade = DropSocket();
    Retry();
    if (wasMade) {
        hooks_.onLost();
    }
}

void HaomaLink::OnText(std::uint64_t gen, const QString& text) {
    if (gen != gen_ || !made_) {
        return;
    }
    gotFrame_ = true;
    silence_.start(timing_.silenceCap);
    hooks_.onFrame(text.toUtf8());
}

void HaomaLink::OnBinary(std::uint64_t gen) {
    if (gen != gen_) {
        return;
    }
    qCDebug(lcLink) << "a binary message is dropped";
}

void HaomaLink::OnSilence() {
    if (socket_ == nullptr) {
        return;
    }
    if (gotFrame_) {
        qCDebug(lcLink) << "no frame within" << timing_.silenceCap.count() << "ms; the connection is dropped";
    } else {
        qCDebug(lcLink) << "no welcome within" << timing_.welcomeWait.count() << "ms of the dial"
                        << (made_ ? "(connected)" : "(not connected)") << "; the dial is dropped";
    }
    const bool wasMade = DropSocket();
    Retry();
    if (wasMade) {
        hooks_.onLost();
    }
}

}  
