
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <chrono>
#include <functional>

class QCoreApplication;
class QEvent;

namespace haoma::desktop {

class IdleTimer : public QObject {
   public:
    static constexpr std::chrono::milliseconds kDefaultTimeout{std::chrono::seconds(1800)};

    IdleTimer(QCoreApplication& app, std::function<void()> idle);
    ~IdleTimer() override;
    IdleTimer(const IdleTimer&) = delete;
    IdleTimer& operator=(const IdleTimer&) = delete;
    IdleTimer(IdleTimer&&) = delete;
    IdleTimer& operator=(IdleTimer&&) = delete;

    void SetRunning(bool running);
    void SetTimeout(std::chrono::milliseconds timeout);

    [[nodiscard]] bool Running() const { return running_; }
    [[nodiscard]] std::chrono::milliseconds Timeout() const { return timeout_; }
    [[nodiscard]] std::chrono::milliseconds NextCheck() const { return timer_.remainingTimeAsDuration(); }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void Wait();
    void Check();

    QCoreApplication& app_;
    std::function<void()> idle_;
    QElapsedTimer sinceInput_;
    QTimer timer_;
    std::chrono::milliseconds timeout_ = kDefaultTimeout;
    bool running_ = false;
};

}  
