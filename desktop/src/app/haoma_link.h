
#pragma once

#include <QByteArray>
#include <QObject>
#include <QSslCertificate>
#include <QString>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <functional>

class QWebSocket;

namespace haoma::desktop {

class HaomaLink final : public QObject {
    Q_OBJECT

   public:
    struct Target {
        QString addr;
        QString certPath;
        QString tokenPath;

        bool operator==(const Target&) const = default;
    };
    struct Hooks {
        std::function<void(const QByteArray&)> onFrame;
        std::function<void()> onMade;
        std::function<void()> onLost;
    };
    struct Timing {
        std::chrono::milliseconds firstWait{500};
        std::chrono::milliseconds maxWait{30000};
        std::chrono::milliseconds welcomeWait{10000};
        std::chrono::milliseconds silenceCap{45000};
    };

    explicit HaomaLink(Hooks hooks);
    HaomaLink(Hooks hooks, Timing timing);
    ~HaomaLink() override;
    HaomaLink(const HaomaLink&) = delete;
    HaomaLink& operator=(const HaomaLink&) = delete;
    HaomaLink(HaomaLink&&) = delete;
    HaomaLink& operator=(HaomaLink&&) = delete;

    void Follow(const Target& target);
    void Stop();
    void Close();
    void Send(const QByteArray& frame);

    [[nodiscard]] bool Connected() const { return made_; }
    [[nodiscard]] std::chrono::milliseconds NextWait() const;
    [[nodiscard]] std::uint64_t Dials() const { return dials_; }

   private:
    void Dial();
    void Retry();
    bool DropSocket();
    void OnConnected(std::uint64_t gen);
    void OnDisconnected(std::uint64_t gen);
    void OnText(std::uint64_t gen, const QString& text);
    void OnBinary(std::uint64_t gen);
    void OnSilence();

    Hooks hooks_;
    Timing timing_;
    Target target_;
    bool active_ = false;
    bool closed_ = false;
    bool made_ = false;
    bool gotFrame_ = false;
    std::chrono::milliseconds wait_;
    std::uint64_t gen_ = 0;
    std::uint64_t dials_ = 0;
    QWebSocket* socket_ = nullptr;
    QSslCertificate pinned_;
    QTimer retry_;
    QTimer silence_;
};

}  
