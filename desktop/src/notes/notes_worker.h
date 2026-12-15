
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QThread>

#include <chrono>
#include <functional>
#include <memory>

#include "src/notes/notes_backend.h"

namespace haoma::desktop::notes {

inline constexpr std::chrono::milliseconds kStopCap{2000};

class NotesWorker : public QObject {
    Q_OBJECT

   public:
    struct Options {
        std::function<std::unique_ptr<NotesBackend>()> backend;
        std::function<void()> beforeEach;
        std::function<void()> onExit;
    };

    explicit NotesWorker(Options options, QObject* parent = nullptr);
    ~NotesWorker() override;

    void Send(const QJsonObject& request);
    bool Stop(std::chrono::milliseconds cap);
    [[nodiscard]] bool Dropping() const;
    [[nodiscard]] std::function<bool()> ThreadRunning() const;

   signals:
    void Replied(const QJsonObject& reply);

   private:
    struct State;

    static void Run(State& state);

    std::shared_ptr<State> state_;
    std::unique_ptr<QThread> thread_;
    bool stopped_ = false;
    bool finished_ = true;
};

}  
