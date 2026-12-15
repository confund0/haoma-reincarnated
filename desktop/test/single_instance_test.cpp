
#include <QtTest/QtTest>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include "src/app/single_instance.h"

using haoma::desktop::InstanceName;
using haoma::desktop::SingleInstance;
using std::chrono::milliseconds;

namespace {

constexpr milliseconds kShortLockWait{200};
constexpr milliseconds kConnectWait{1000};
constexpr int kWaitMs = 1000;
constexpr milliseconds kLongLockWait{5000};
constexpr int kInLoopMs = 400;
constexpr std::chrono::milliseconds kSettle{100};

void WriteStaleLock(const QString& lockPath, qint64 deadPid) {
    QTemporaryDir donorDir;
    QVERIFY(donorDir.isValid());
    const QString donorPath = donorDir.filePath(QStringLiteral("donor.lock"));
    QLockFile donor(donorPath);
    QVERIFY(donor.tryLock(0));

    QFile donorFile(donorPath);
    QVERIFY(donorFile.open(QIODevice::ReadOnly));
    const QByteArray content = donorFile.readAll();
    donorFile.close();

    const qsizetype firstNewline = content.indexOf('\n');
    QVERIFY(firstNewline != -1);
    QByteArray forged = QByteArray::number(deadPid) + content.mid(firstNewline);

    QFile target(lockPath);
    QVERIFY(target.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(target.write(forged), static_cast<qint64>(forged.size()));
    target.close();
}

}  

class SingleInstanceTest : public QObject {
    Q_OBJECT

   private slots:
    void NameFromDataDir();
    void FirstListens();
    void SecondSendsShow();
    void StaleTakenOver();
    void BadLinesDropped();
    void SilentClientClosed();
    void QuitNoSocket();
    void NameIsCanonical();
    void LaterSocketReached();
    void LockFreedDuringWait();
};

void SingleInstanceTest::NameFromDataDir() {
    const QString nameA = InstanceName(QStringLiteral("/home/alice/.local/share/haoma-notes"));
    const QString nameB = InstanceName(QStringLiteral("/home/bob/.local/share/haoma-notes"));

    QVERIFY(nameA.startsWith(QStringLiteral("haoma-notes-")));
    QCOMPARE(nameA.size(), static_cast<qsizetype>(QStringLiteral("haoma-notes-").size() + 16));
    for (const QChar ch : nameA.mid(QStringLiteral("haoma-notes-").size())) {
        QVERIFY((ch >= QChar('0') && ch <= QChar('9')) || (ch >= QChar('a') && ch <= QChar('f')));
    }

    QCOMPARE(InstanceName(QStringLiteral("/home/alice/.local/share/haoma-notes")), nameA);
    QVERIFY(nameA != nameB);
}

void SingleInstanceTest::FirstListens() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SingleInstance::Options options;
    options.dir = dir.path();
    options.name = QStringLiteral("inst-a");
    SingleInstance instance(options);

    QCOMPARE(instance.Start(QByteArray()), SingleInstance::Role::First);
    QVERIFY(QFile::exists(dir.filePath(QStringLiteral("inst-a.sock"))));
}

void SingleInstanceTest::SecondSendsShow() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SingleInstance::Options options;
    options.dir = dir.path();
    options.name = QStringLiteral("inst-b");
    options.connectWait = kConnectWait;

    SingleInstance first(options);
    QCOMPARE(first.Start(QByteArray()), SingleInstance::Role::First);
    QSignalSpy shown(&first, &SingleInstance::ShowAsked);

    SingleInstance second(options);
    QCOMPARE(second.Start(QByteArray("tok-1")), SingleInstance::Role::Second);
    QVERIFY(shown.wait(kConnectWait.count()));
    QCOMPARE(shown.size(), 1);
    QCOMPARE(shown.at(0).at(0).toByteArray(), QByteArray("tok-1"));

    SingleInstance third(options);
    QCOMPARE(third.Start(QByteArray()), SingleInstance::Role::Second);
    QVERIFY(shown.wait(kConnectWait.count()));
    QCOMPARE(shown.size(), 2);
    QCOMPARE(shown.at(1).at(0).toByteArray(), QByteArray());
}

void SingleInstanceTest::StaleTakenOver() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString name = QStringLiteral("inst-c");
    const QString lockPath = dir.filePath(name + QStringLiteral(".lock"));
    const QString sockPath = dir.filePath(name + QStringLiteral(".sock"));

    QProcess dead;
    dead.start(QStringLiteral("true"), {});
    QVERIFY(dead.waitForFinished(5000));
    const qint64 deadPid = dead.processId() != 0 ? dead.processId() : 999999;

    WriteStaleLock(lockPath, deadPid);
    QFile plainSocketFile(sockPath);
    QVERIFY(plainSocketFile.open(QIODevice::WriteOnly));
    plainSocketFile.close();

    SingleInstance::Options options;
    options.dir = dir.path();
    options.name = name;
    SingleInstance instance(options);

    QCOMPARE(instance.Start(QByteArray()), SingleInstance::Role::First);
    QVERIFY(QFile::exists(sockPath));
}

void SingleInstanceTest::BadLinesDropped() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SingleInstance::Options options;
    options.dir = dir.path();
    options.name = QStringLiteral("inst-d");
    SingleInstance instance(options);
    QCOMPARE(instance.Start(QByteArray()), SingleInstance::Role::First);
    QSignalSpy shown(&instance, &SingleInstance::ShowAsked);
    const QString sockPath = dir.filePath(QStringLiteral("inst-d.sock"));

    const QByteArray kTooLong(600, 'x');
    const QList<QByteArray> badLines = {
        QByteArray("open x\n"),
        QByteArray("show a b\n"),
        QByteArray("show \x01\n"),
        kTooLong,
    };
    for (const QByteArray& line : badLines) {
        QLocalSocket client;
        client.connectToServer(sockPath);
        QVERIFY(client.waitForConnected(kWaitMs));
        client.write(line);
        client.waitForBytesWritten(kWaitMs);
        QTest::qWait(static_cast<int>(kSettle.count()));
    }
    QCOMPARE(shown.size(), 0);

    QLocalSocket good;
    good.connectToServer(sockPath);
    QVERIFY(good.waitForConnected(kWaitMs));
    good.write("show\n");
    good.waitForBytesWritten(kWaitMs);
    QVERIFY(shown.wait(kWaitMs));
    QCOMPARE(shown.size(), 1);
}

void SingleInstanceTest::SilentClientClosed() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SingleInstance::Options options;
    options.dir = dir.path();
    options.name = QStringLiteral("inst-e");
    SingleInstance instance(options);
    QCOMPARE(instance.Start(QByteArray()), SingleInstance::Role::First);
    const QString sockPath = dir.filePath(QStringLiteral("inst-e.sock"));

    QLocalSocket client;
    client.connectToServer(sockPath);
    QVERIFY(client.waitForConnected(1000));
    QVERIFY(QTest::qWaitFor([&client] { return client.state() == QLocalSocket::UnconnectedState; }, 2000));
}

void SingleInstanceTest::QuitNoSocket() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SingleInstance::Options options;
    options.dir = dir.path();
    options.name = QStringLiteral("inst-f");

    auto first = std::make_unique<SingleInstance>(options);
    QCOMPARE(first->Start(QByteArray()), SingleInstance::Role::First);
    first->StopListening();
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("inst-f.sock"))));

    SingleInstance::Options failOptions = options;
    failOptions.lockWait = kShortLockWait;
    SingleInstance second(failOptions);
    QCOMPARE(second.Start(QByteArray()), SingleInstance::Role::Failed);

    first.reset();
    SingleInstance third(options);
    QCOMPARE(third.Start(QByteArray()), SingleInstance::Role::First);
}

void SingleInstanceTest::NameIsCanonical() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString real = dir.filePath(QStringLiteral("real"));
    const QString link = dir.filePath(QStringLiteral("link"));
    QVERIFY(QDir().mkpath(real + QStringLiteral("/store")));
    QVERIFY(QFile::link(real, link));
    const QString name = InstanceName(real + QStringLiteral("/store"));
    QCOMPARE(InstanceName(real + QStringLiteral("/store/")), name);
    QCOMPARE(InstanceName(link + QStringLiteral("/store")), name);
    const QString before = InstanceName(link + QStringLiteral("/later/store"));
    QVERIFY(QDir().mkpath(real + QStringLiteral("/later/store")));
    QCOMPARE(InstanceName(link + QStringLiteral("/later/store")), before);
    QCOMPARE(InstanceName(real + QStringLiteral("/later/store")), before);
    QVERIFY(before != name);
}

void SingleInstanceTest::LaterSocketReached() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QLockFile held(dir.filePath(QStringLiteral("inst-l.lock")));
    QVERIFY(held.tryLock(0));
    std::atomic<int> role{-1};
    std::thread launch([&dir, &role] {
        SingleInstance::Options options;
        options.dir = dir.path();
        options.name = QStringLiteral("inst-l");
        options.lockWait = kLongLockWait;
        SingleInstance second(options);
        role = static_cast<int>(second.Start(QByteArrayLiteral("tok-l")));
    });
    QTest::qWait(kInLoopMs);
    QLocalServer server;
    const bool listening = server.listen(dir.filePath(QStringLiteral("inst-l.sock")));
    QLocalSocket* client = nullptr;
    if (listening && QTest::qWaitFor([&server] { return server.hasPendingConnections(); }, kWaitMs)) {
        client = server.nextPendingConnection();
    }
    launch.join();
    QVERIFY(listening && client != nullptr);
    QCOMPARE(role.load(), static_cast<int>(SingleInstance::Role::Second));
    QVERIFY(QTest::qWaitFor([client] { return client->canReadLine(); }, kWaitMs));
    QCOMPARE(client->readLine(), QByteArrayLiteral("show tok-l\n"));
}

void SingleInstanceTest::LockFreedDuringWait() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QLockFile held(dir.filePath(QStringLiteral("inst-w.lock")));
    QVERIFY(held.tryLock(0));
    std::atomic<int> role{-1};
    std::thread launch([&dir, &role] {
        SingleInstance::Options options;
        options.dir = dir.path();
        options.name = QStringLiteral("inst-w");
        options.lockWait = kLongLockWait;
        SingleInstance waiting(options);
        role = static_cast<int>(waiting.Start(QByteArray()));
    });
    QTest::qWait(kInLoopMs);
    held.unlock();
    launch.join();
    QCOMPARE(role.load(), static_cast<int>(SingleInstance::Role::First));
}

QTEST_MAIN(SingleInstanceTest)
#include "single_instance_test.moc"
