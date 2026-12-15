
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QTimer>

#include <chrono>
#include <functional>
#include <memory>

#include "src/core/dispatcher.h"
#include "src/core/store.h"
#include "src/notes/notes_disk.h"
#include "src/notes/notes_worker.h"

namespace haoma::desktop::notes {

inline constexpr std::chrono::milliseconds kScanEvery{3000};
inline constexpr std::chrono::milliseconds kTrashAgeEvery{std::chrono::hours(1)};

class NotesLink {
   public:
    struct Options {
        NotesDisk::Options disk;
        int trashTtlDays = 0;
        std::function<QDateTime()> now;
        std::chrono::milliseconds scanEvery{kScanEvery};
        std::chrono::milliseconds trashAgeEvery{kTrashAgeEvery};
        std::chrono::milliseconds stopCap{kStopCap};
        std::function<void()> beforeEach;
    };

    NotesLink(Dispatcher* dispatcher, Options options);
    ~NotesLink();
    NotesLink(const NotesLink&) = delete;
    NotesLink& operator=(const NotesLink&) = delete;
    NotesLink(NotesLink&&) = delete;
    NotesLink& operator=(NotesLink&&) = delete;

    void Send(const QJsonObject& request);
    void Follow(const NotesPart& notes);
    void FireTimer();
    void SendTrashAge();
    void Stop();
    [[nodiscard]] bool Parked() const;

    [[nodiscard]] bool TimerActive() const { return timer_.isActive(); }
    [[nodiscard]] bool TrashAgeTimerActive() const { return trashAgeTimer_.isActive(); }
    [[nodiscard]] bool DiskRunning() const { return worker_ != nullptr; }

   private:
    void StopWorker();

    Dispatcher* dispatcher_;
    Options options_;
    QTimer timer_;
    QTimer trashAgeTimer_;
    std::unique_ptr<NotesWorker> worker_;
    std::function<bool()> parked_;
};

}  
