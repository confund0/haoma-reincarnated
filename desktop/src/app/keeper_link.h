
#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <chrono>
#include <functional>
#include <memory>

class QSocketNotifier;

namespace haoma::desktop {

class KeeperLink final : public QObject {
    Q_OBJECT

   public:
    static constexpr std::chrono::milliseconds kStopCap{25000};

    struct Options {
        QString program{};
        QStringList arguments{};
        std::chrono::milliseconds stopCap = kStopCap;
        bool forwardStderr = false;
    };
    struct Hooks {
        std::function<void(const QByteArray&)> onLine;
        std::function<void()> onGone;
    };

    KeeperLink(Options options, Hooks hooks);
    ~KeeperLink() override;
    KeeperLink(const KeeperLink&) = delete;
    KeeperLink& operator=(const KeeperLink&) = delete;
    KeeperLink(KeeperLink&&) = delete;
    KeeperLink& operator=(KeeperLink&&) = delete;

    void Start();
    void Write(const QByteArray& line);
    void CloseInput();
    bool WaitStopped();
    [[nodiscard]] bool ExitedCleanly() const { return exitedCleanly_; }

    [[nodiscard]] bool Running() const;
    [[nodiscard]] qsizetype PendingBytesForTest() const;

   private:
    void OnStdout();
    void OnStderr();
    void OnFinished();
    void OnError(QProcess::ProcessError error);
    void Flush();
    void CloseWriteEnd();
    void Gone();

    Options options_;
    Hooks hooks_;
    QProcess process_;
    int writeFd_ = -1;
    std::unique_ptr<QSocketNotifier> writable_;
    QByteArray pending_;
    bool started_ = false;
    bool stopping_ = false;
    bool goneTold_ = false;
    bool exitedCleanly_ = false;
    std::chrono::steady_clock::time_point closedAt_{};
};

}  
