
#include <QtTest/QtTest>

#include <QFile>
#include <QFileDevice>
#include <QHostAddress>
#include <QList>
#include <QPointer>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QWebSocket>
#include <QWebSocketServer>

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>

#include "src/app/haoma_link.h"

namespace {

using haoma::desktop::HaomaLink;
using std::chrono::milliseconds;

constexpr const char* kPinnedCert =
    "-----BEGIN CERTIFICATE-----\n"
    "MIICGTCCAb6gAwIBAgIUc4FR7YUcNdAOMB3tOCYUumB3QUYwCgYIKoZIzj0EAwIw\n"
    "KTEOMAwGA1UECgwFSGFvbWExFzAVBgNVBAMMDmhhb21hLWZyb250ZW5kMCAXDTI2\n"
    "MTEyMDAzMjQ0MloYDzIxMjYxMDI3MDMyNDQyWjApMQ4wDAYDVQQKDAVIYW9tYTEX\n"
    "MBUGA1UEAwwOaGFvbWEtZnJvbnRlbmQwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNC\n"
    "AAQ6xrpChqrG8zdZOAdM2yFtU9DU5ktpVKw6hmtdc0ru/vGyF8yNo2o0vZG/DBUU\n"
    "moCtfUOTspE0eeQ+umVrvqYJo4HBMIG+MB0GA1UdDgQWBBQXcN5TaMQU2IrkmcGn\n"
    "+wUkRgM0SjAfBgNVHSMEGDAWgBQXcN5TaMQU2IrkmcGn+wUkRgM0SjAPBgNVHRMB\n"
    "Af8EBTADAQH/MA4GA1UdDwEB/wQEAwIFoDAdBgNVHSUEFjAUBggrBgEFBQcDAQYI\n"
    "KwYBBQUHAwIwPAYDVR0RBDUwM4IJbG9jYWxob3N0gg5oYW9tYS1mcm9udGVuZIcE\n"
    "fwAAAYcQAAAAAAAAAAAAAAAAAAAAATAKBggqhkjOPQQDAgNJADBGAiEAr0Q7+dof\n"
    "ibta63zVxtVNBIIlCTK58TxnEpLVzt7Ju50CIQCiNU2rwsdAzNGc/sEha0IPqEeF\n"
    "PEZWFcyExlS/I/v4TQ==\n"
    "-----END CERTIFICATE-----\n";
constexpr const char* kPinnedKey =
    "-----BEGIN PRIVATE KEY-----\n"
    "MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgGIk6HbAaqzhdxPZh\n"
    "X9vXq4oOn8W/tpqATl1I/LmVx7ShRANCAAQ6xrpChqrG8zdZOAdM2yFtU9DU5ktp\n"
    "VKw6hmtdc0ru/vGyF8yNo2o0vZG/DBUUmoCtfUOTspE0eeQ+umVrvqYJ\n"
    "-----END PRIVATE KEY-----\n";
constexpr const char* kOtherCert =
    "-----BEGIN CERTIFICATE-----\n"
    "MIICGDCCAb6gAwIBAgIUYidgxdI8iZlvlS6RCCP4ValPcqQwCgYIKoZIzj0EAwIw\n"
    "KTEOMAwGA1UECgwFSGFvbWExFzAVBgNVBAMMDmhhb21hLWZyb250ZW5kMCAXDTI2\n"
    "MTEyMDAzMjQ0MloYDzIxMjYxMDI3MDMyNDQyWjApMQ4wDAYDVQQKDAVIYW9tYTEX\n"
    "MBUGA1UEAwwOaGFvbWEtZnJvbnRlbmQwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNC\n"
    "AAR8jzOk98uGNmfZOsBsyRWhMGZkUQ7ysXBqjUNhCG8Zb7UCawP3OruMN6xH0+aQ\n"
    "CCvlC0Uup2xdMvZ31/6Ekgnwo4HBMIG+MB0GA1UdDgQWBBR01G1fGtoi4kEPbEoy\n"
    "+JzwBxAzwDAfBgNVHSMEGDAWgBR01G1fGtoi4kEPbEoy+JzwBxAzwDAPBgNVHRMB\n"
    "Af8EBTADAQH/MA4GA1UdDwEB/wQEAwIFoDAdBgNVHSUEFjAUBggrBgEFBQcDAQYI\n"
    "KwYBBQUHAwIwPAYDVR0RBDUwM4IJbG9jYWxob3N0gg5oYW9tYS1mcm9udGVuZIcE\n"
    "fwAAAYcQAAAAAAAAAAAAAAAAAAAAATAKBggqhkjOPQQDAgNIADBFAiEApxvaRyuu\n"
    "UAn07tBm3ecpg+i1Z38J5sCp6qOU9GQqDCQCID9FujAZZvI58B2w0O2ffrLu9alX\n"
    "UlRGLHiIyPSpvUpJ\n"
    "-----END CERTIFICATE-----\n";
constexpr const char* kOtherKey =
    "-----BEGIN PRIVATE KEY-----\n"
    "MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgicoA4Ctsuyz+bRdv\n"
    "wfO5v2qzRbgV1Z5yYs+6LtkH3HOhRANCAAR8jzOk98uGNmfZOsBsyRWhMGZkUQ7y\n"
    "sXBqjUNhCG8Zb7UCawP3OruMN6xH0+aQCCvlC0Uup2xdMvZ31/6Ekgnw\n"
    "-----END PRIVATE KEY-----\n";

constexpr QFileDevice::Permissions kMode600 = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
constexpr QFileDevice::Permissions kMode644 =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther;

struct Pair {
    const char* cert;
    const char* key;
};
constexpr Pair kPinned{.cert = kPinnedCert, .key = kPinnedKey};
constexpr Pair kOther{.cert = kOtherCert, .key = kOtherKey};

constexpr int kComeMs = 20000;
constexpr int kNotComeMs = 600;
constexpr HaomaLink::Timing kFast{.firstWait = milliseconds{20},
                                  .maxWait = milliseconds{80},
                                  .welcomeWait = milliseconds{10000},
                                  .silenceCap = milliseconds{10000}};
constexpr std::array<milliseconds, 4> kFastWaits{milliseconds{20}, milliseconds{40}, milliseconds{80},
                                                 milliseconds{80}};
constexpr milliseconds kSlowFirstWait{300};
constexpr milliseconds kNoRetry{60000};
constexpr milliseconds kShortWelcome{4000};
constexpr milliseconds kSilenceCap{6000};
constexpr int kQuietMs = 3000;

class FakeHaoma {
   public:
    explicit FakeHaoma(Pair pair) : server_(QStringLiteral("fake"), QWebSocketServer::SecureMode) {
        QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
        ssl.setLocalCertificate(QSslCertificate(QByteArray(pair.cert), QSsl::Pem));
        ssl.setPrivateKey(QSslKey(QByteArray(pair.key), QSsl::Ec, QSsl::Pem));
        ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
        server_.setSslConfiguration(ssl);
        QObject::connect(&server_, &QWebSocketServer::newConnection, &server_, [this] {
            while (server_.hasPendingConnections()) {
                QWebSocket* socket = server_.nextPendingConnection();
                socket->setParent(&server_);
                auths_.append(socket->request().rawHeader("Authorization"));
                paths_.append(socket->requestUrl().path());
                QObject::connect(socket, &QWebSocket::textMessageReceived, &server_,
                                 [this](const QString& text) { texts_.append(text); });
                QObject::connect(socket, &QWebSocket::disconnected, &server_, [this] { ++closed_; });
                last_ = socket;
            }
        });
        listening_ = server_.listen(QHostAddress::LocalHost, 0);
    }

    [[nodiscard]] bool listening() const { return listening_; }
    [[nodiscard]] QString addr() const { return QStringLiteral("127.0.0.1:%1").arg(server_.serverPort()); }
    [[nodiscard]] const QList<QByteArray>& auths() const { return auths_; }
    [[nodiscard]] const QList<QString>& paths() const { return paths_; }
    [[nodiscard]] const QList<QString>& texts() const { return texts_; }
    [[nodiscard]] int closed() const { return closed_; }
    void Say(const QString& text) const {
        if (last_ != nullptr) {
            last_->sendTextMessage(text);
        }
    }
    void SayBinary(const QByteArray& bytes) const {
        if (last_ != nullptr) {
            last_->sendBinaryMessage(bytes);
        }
    }
    void CloseLast() const {
        if (last_ != nullptr) {
            last_->close();
        }
    }

   private:
    QWebSocketServer server_;
    QPointer<QWebSocket> last_;
    QList<QByteArray> auths_;
    QList<QString> paths_;
    QList<QString> texts_;
    int closed_ = 0;
    bool listening_ = false;
};

struct Files {
    QTemporaryDir dir;
    QString cert;
    QString token;

    explicit Files(const QByteArray& token_text, QFileDevice::Permissions mode = kMode600) {
        cert = dir.filePath(QStringLiteral("cert.pem"));
        token = dir.filePath(QStringLiteral("token"));
        Write(cert, QByteArray(kPinnedCert));
        Write(token, token_text);
        QFile::setPermissions(token, mode);
    }
    static void Write(const QString& path, const QByteArray& bytes) {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(bytes);
        }
    }
    [[nodiscard]] HaomaLink::Target To(const FakeHaoma& haoma) const { return {haoma.addr(), cert, token}; }
};

struct Seen {
    int made = 0;
    int lost = 0;
    QList<QByteArray> frames;

    HaomaLink::Hooks Hooks() {
        return {.onFrame = [this](const QByteArray& frame) { frames.append(frame); },
                .onMade = [this] { ++made; },
                .onLost = [this] { ++lost; }};
    }
};

}  

class HaomaLinkTest : public QObject {
    Q_OBJECT

   private slots:
    static void Connects_WithBearerOverPinnedTls();
    static void OtherCertificate_NeverMade();
    static void TokenModeNot600_NoDial();
    static void EmptyToken_NoDial();
    static void MissingCertificate_NoDial();
    static void FailedDials_WaitDoubles_UpToMax();
    static void ServerCloses_LostThenFirstWaitAndMadeAgain();
    static void NoWelcome_Dropped();
    static void StalledHandshake_DialsAgain();
    static void Silence_Dropped();
    static void Stop_LostOnce_NoMoreDials();
    static void NewTarget_DropsAndDialsNew();
    static void StopInsideLost_NoDial();
    static void SameTarget_NothingNew();
    static void FollowInsideLost_OneDial();
    static void Send_NoConnection_Dropped();
    static void Close_NoHook_FollowIgnored();
    static void Binary_Dropped();
};

void HaomaLinkTest::Connects_WithBearerOverPinnedTls() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files(" tok-123 \n");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    QVERIFY(link.Connected());
    QCOMPARE(haoma.auths(), QList<QByteArray>{QByteArray("Bearer tok-123")});
    QCOMPARE(haoma.paths(), QList<QString>{QStringLiteral("/ws")});
    link.Send(QByteArray(R"({"type":"hello"})"));
    QVERIFY(QTest::qWaitFor([&] { return haoma.texts().size() == 1; }, kComeMs));
    QCOMPARE(haoma.texts().first(), QStringLiteral(R"({"type":"hello"})"));
    haoma.Say(QStringLiteral(R"({"type":"welcome","payload":{"self_nick":"ü"}})"));
    QVERIFY(QTest::qWaitFor([&] { return seen.frames.size() == 1; }, kComeMs));
    QCOMPARE(seen.frames.first(), QStringLiteral(R"({"type":"welcome","payload":{"self_nick":"ü"}})").toUtf8());
    QCOMPARE(seen.lost, 0);
}

void HaomaLinkTest::OtherCertificate_NeverMade() {
    FakeHaoma haoma(kOther);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return link.Dials() >= 3; }, kComeMs));
    QVERIFY(haoma.auths().isEmpty());
    QCOMPARE(seen.made, 0);
    QCOMPARE(seen.lost, 0);
    QVERIFY(!link.Connected());
}

void HaomaLinkTest::TokenModeNot600_NoDial() {
#if defined(Q_OS_UNIX)
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok", kMode644);
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return link.Dials() >= 3; }, kComeMs));
    QTest::qWait(kNotComeMs / 4);
    QVERIFY(haoma.auths().isEmpty());
    QVERIFY(QFile::setPermissions(files.token, kMode600));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
#else
    QSKIP("the token's mode is checked on an OS with Unix modes");
#endif
}

void HaomaLinkTest::EmptyToken_NoDial() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files(" \n\t");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return link.Dials() >= 3; }, kComeMs));
    QTest::qWait(kNotComeMs / 4);
    QVERIFY(haoma.auths().isEmpty());
    QCOMPARE(seen.made, 0);
}

void HaomaLinkTest::MissingCertificate_NoDial() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    Files files("tok");
    QVERIFY(QFile::remove(files.cert));
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return link.Dials() >= 3; }, kComeMs));
    QTest::qWait(kNotComeMs / 4);
    QVERIFY(haoma.auths().isEmpty());
    Files::Write(files.cert, QByteArray(kPinnedCert));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
}

void HaomaLinkTest::FailedDials_WaitDoubles_UpToMax() {
    const Files files("");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow({QStringLiteral("127.0.0.1:1"), files.cert, files.token});
    std::array<milliseconds, kFastWaits.size()> waits{link.NextWait()};
    for (std::uint64_t dial = 2; dial <= kFastWaits.size(); ++dial) {
        QVERIFY(QTest::qWaitFor([&] { return link.Dials() == dial; }, kComeMs));
        waits.at(dial - 1) = link.NextWait();
    }
    QVERIFY(waits == kFastWaits);
}

void HaomaLinkTest::ServerCloses_LostThenFirstWaitAndMadeAgain() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok", kMode644);
    Seen seen;
    std::unique_ptr<HaomaLink> link;
    milliseconds waitAtLost{0};
    bool connectedAtLost = true;
    HaomaLink::Hooks hooks = seen.Hooks();
    hooks.onLost = [&] {
        ++seen.lost;
        waitAtLost = link->NextWait();
        connectedAtLost = link->Connected();
    };
    link = std::make_unique<HaomaLink>(hooks, kFast);
    link->Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return link->Dials() >= 4; }, kComeMs));
    QVERIFY(QFile::setPermissions(files.token, kMode600));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    haoma.Say(QStringLiteral(R"({"type":"welcome"})"));
    QVERIFY(QTest::qWaitFor([&] { return seen.frames.size() == 1; }, kComeMs));
    haoma.CloseLast();
    QVERIFY(QTest::qWaitFor([&] { return seen.lost == 1; }, kComeMs));
    QVERIFY(!connectedAtLost);
    QCOMPARE(waitAtLost, kFast.firstWait);
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 2; }, kComeMs));
    QCOMPARE(haoma.auths().size(), 2);
    QCOMPARE(seen.lost, 1);
}

void HaomaLinkTest::NoWelcome_Dropped() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink::Timing timing = kFast;
    timing.firstWait = kSlowFirstWait;
    timing.maxWait = kNoRetry;
    timing.welcomeWait = kShortWelcome;
    std::unique_ptr<HaomaLink> link;
    milliseconds waitAtLost{0};
    HaomaLink::Hooks hooks = seen.Hooks();
    hooks.onLost = [&] {
        ++seen.lost;
        waitAtLost = link->NextWait();
    };
    link = std::make_unique<HaomaLink>(hooks, timing);
    link->Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    QVERIFY(QTest::qWaitFor([&] { return seen.lost == 1; }, kComeMs));
    QCOMPARE(waitAtLost, kSlowFirstWait);
    QVERIFY(QTest::qWaitFor([&] { return haoma.closed() >= 1; }, kComeMs));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 2; }, kComeMs));
    QVERIFY(QTest::qWaitFor([&] { return seen.lost == 2; }, kComeMs));
    QCOMPARE(waitAtLost, 2 * kSlowFirstWait);
}

void HaomaLinkTest::StalledHandshake_DialsAgain() {
    QTcpServer mute;
    QVERIFY(mute.listen(QHostAddress::LocalHost, 0));
    const Files files("tok");
    Seen seen;
    HaomaLink::Timing timing = kFast;
    timing.welcomeWait = kShortWelcome;
    HaomaLink link(seen.Hooks(), timing);
    link.Follow({QStringLiteral("127.0.0.1:%1").arg(mute.serverPort()), files.cert, files.token});
    QVERIFY(QTest::qWaitFor([&] { return link.Dials() >= 3; }, kComeMs));
    QCOMPARE(seen.made, 0);
}

void HaomaLinkTest::Silence_Dropped() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink::Timing timing = kFast;
    timing.welcomeWait = kSilenceCap;
    timing.silenceCap = kSilenceCap;
    HaomaLink link(seen.Hooks(), timing);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    haoma.Say(QStringLiteral(R"({"type":"welcome"})"));
    QVERIFY(QTest::qWaitFor([&] { return seen.frames.size() == 1; }, kComeMs));
    QTest::qWait(kQuietMs);
    haoma.Say(QStringLiteral(R"({"type":"ping"})"));
    QVERIFY(QTest::qWaitFor([&] { return seen.frames.size() == 2; }, kComeMs));
    QTest::qWait(kQuietMs);
    QCOMPARE(seen.lost, 0);
    QVERIFY(QTest::qWaitFor([&] { return seen.lost == 1; }, kComeMs));
    QVERIFY(QTest::qWaitFor([&] { return haoma.closed() == 1; }, kComeMs));
}

void HaomaLinkTest::Stop_LostOnce_NoMoreDials() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    link.Stop();
    QCOMPARE(seen.lost, 1);
    QVERIFY(!link.Connected());
    const std::uint64_t dials = link.Dials();
    link.Stop();
    QVERIFY(QTest::qWaitFor([&] { return haoma.closed() == 1; }, kComeMs));
    QTest::qWait(kNotComeMs);
    QCOMPARE(link.Dials(), dials);
    QCOMPARE(seen.lost, 1);
    QCOMPARE(haoma.auths().size(), 1);
}

void HaomaLinkTest::NewTarget_DropsAndDialsNew() {
    FakeHaoma first(kPinned);
    FakeHaoma second(kPinned);
    QVERIFY(first.listening() && second.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink::Timing timing = kFast;
    timing.firstWait = kNoRetry;
    HaomaLink link(seen.Hooks(), timing);
    link.Follow(files.To(first));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    link.Follow(files.To(second));
    QCOMPARE(seen.lost, 1);
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 2; }, kComeMs));
    QCOMPARE(second.auths().size(), 1);
    QVERIFY(QTest::qWaitFor([&] { return first.closed() == 1; }, kComeMs));
    QCOMPARE(first.auths().size(), 1);
}

void HaomaLinkTest::StopInsideLost_NoDial() {
    FakeHaoma first(kPinned);
    FakeHaoma second(kPinned);
    QVERIFY(first.listening() && second.listening());
    const Files files("tok");
    Seen seen;
    std::unique_ptr<HaomaLink> link;
    HaomaLink::Hooks hooks = seen.Hooks();
    hooks.onLost = [&] {
        ++seen.lost;
        link->Stop();
    };
    link = std::make_unique<HaomaLink>(hooks, kFast);
    link->Follow(files.To(first));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    link->Follow(files.To(second));
    QCOMPARE(seen.lost, 1);
    QTest::qWait(kNotComeMs);
    QCOMPARE(link->Dials(), std::uint64_t{1});
    QVERIFY(second.auths().isEmpty());
}

void HaomaLinkTest::SameTarget_NothingNew() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    link.Follow(files.To(haoma));
    QTest::qWait(kNotComeMs);
    QCOMPARE(link.Dials(), std::uint64_t{1});
    QCOMPARE(seen.lost, 0);
    QCOMPARE(haoma.auths().size(), 1);
}

void HaomaLinkTest::FollowInsideLost_OneDial() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink::Timing timing = kFast;
    timing.firstWait = kSlowFirstWait;
    std::unique_ptr<HaomaLink> link;
    HaomaLink::Hooks hooks = seen.Hooks();
    hooks.onLost = [&] {
        ++seen.lost;
        link->Follow(files.To(haoma));
    };
    link = std::make_unique<HaomaLink>(hooks, timing);
    link->Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    haoma.CloseLast();
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 2; }, kComeMs));
    QTest::qWait(kNotComeMs);
    QCOMPARE(link->Dials(), std::uint64_t{2});
    QCOMPARE(haoma.auths().size(), 2);
}

void HaomaLinkTest::Send_NoConnection_Dropped() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Send(QByteArray(R"({"type":"pong"})"));
    link.Follow(files.To(haoma));
    link.Send(QByteArray(R"({"type":"pong"})"));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    link.Send(QByteArray(R"({"type":"hello"})"));
    QVERIFY(QTest::qWaitFor([&] { return !haoma.texts().isEmpty(); }, kComeMs));
    QCOMPARE(haoma.texts(), QList<QString>{QStringLiteral(R"({"type":"hello"})")});
}

void HaomaLinkTest::Close_NoHook_FollowIgnored() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    link.Close();
    QCOMPARE(seen.lost, 0);
    QVERIFY(!link.Connected());
    link.Follow(files.To(haoma));
    QTest::qWait(kNotComeMs);
    QCOMPARE(link.Dials(), std::uint64_t{1});
    QCOMPARE(seen.made, 1);
}

void HaomaLinkTest::Binary_Dropped() {
    FakeHaoma haoma(kPinned);
    QVERIFY(haoma.listening());
    const Files files("tok");
    Seen seen;
    HaomaLink link(seen.Hooks(), kFast);
    link.Follow(files.To(haoma));
    QVERIFY(QTest::qWaitFor([&] { return seen.made == 1; }, kComeMs));
    haoma.SayBinary(QByteArray(R"({"type":"welcome"})"));
    haoma.Say(QStringLiteral(R"({"type":"ping"})"));
    QVERIFY(QTest::qWaitFor([&] { return !seen.frames.isEmpty(); }, kComeMs));
    QCOMPARE(seen.frames, QList<QByteArray>{QByteArray(R"({"type":"ping"})")});
    QVERIFY(link.Connected());
}

QTEST_GUILESS_MAIN(HaomaLinkTest)

#include "haoma_link_test.moc"
