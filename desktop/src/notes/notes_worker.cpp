
#include "src/notes/notes_worker.h"

#include <QDeadlineTimer>
#include <QList>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QWaitCondition>

#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop::notes {
namespace {

Q_LOGGING_CATEGORY(lcNotes, "haoma.notes")

void Park(QThread* thread) {
    static QMutex mutex;
    static auto* parked = new QList<QThread*>();
    const QMutexLocker locker(&mutex);
    parked->append(thread);
}

}  

struct NotesWorker::State {
    explicit State(Options options)
        : makeBackend(std::move(options.backend)),
          beforeEach(std::move(options.beforeEach)),
          onExit(std::move(options.onExit)) {}

    std::function<std::unique_ptr<NotesBackend>()> makeBackend;
    std::unique_ptr<NotesBackend> backend;
    std::function<void()> beforeEach;
    std::function<void()> onExit;
    QMutex mutex;
    QWaitCondition wake;  
    QWaitCondition idle;  
    QList<QJsonObject> queue;
    bool busy = false;
    bool stopping = false;
    bool dropping = false;
    bool running = true;
    NotesWorker* owner = nullptr;
};

NotesWorker::NotesWorker(Options options, QObject* parent)
    : QObject(parent), state_(std::make_shared<State>(std::move(options))) {
    state_->owner = this;
    thread_.reset(QThread::create([state = state_] { Run(*state); }));
    thread_->start();
}

NotesWorker::~NotesWorker() { Stop(kStopCap); }

void NotesWorker::Send(const QJsonObject& request) {
    const QMutexLocker locker(&state_->mutex);
    if (state_->stopping) {
        qCDebug(lcNotes) << "request id" << request.value(QLatin1StringView("id")).toString()
                         << ": the disk side stopped; dropped";
        return;
    }
    state_->queue.append(request);
    state_->wake.wakeAll();
}

bool NotesWorker::Stop(std::chrono::milliseconds cap) {
    if (stopped_) {
        return finished_;
    }
    stopped_ = true;
    {
        State& state = *state_;
        const QMutexLocker locker(&state.mutex);
        state.stopping = true;
        state.wake.wakeAll();
        const QDeadlineTimer deadline(cap);
        while ((!state.queue.isEmpty() || state.busy) && state.idle.wait(&state.mutex, deadline)) {
        }
        finished_ = state.queue.isEmpty() && !state.busy;
        if (!finished_) {
            qCDebug(lcNotes) << "the disk side did not finish within" << cap.count() << "ms;"
                             << state.queue.size() << "requests dropped; its thread is left to end on its own";
            state.dropping = true;
            state.queue.clear();
            state.owner = nullptr;
        }
    }
    if (finished_) {
        thread_->wait();
    } else {
        Park(thread_.release());
    }
    return finished_;
}

bool NotesWorker::Dropping() const {
    const QMutexLocker locker(&state_->mutex);
    return state_->dropping;
}

std::function<bool()> NotesWorker::ThreadRunning() const {
    return [state = state_] {
        const QMutexLocker locker(&state->mutex);
        return state->running;
    };
}

void NotesWorker::Run(State& state) {
    {
        const QMutexLocker locker(&state.mutex);
        state.busy = true;
    }
    if (state.makeBackend) {
        state.backend = state.makeBackend();
    }
    {
        const QMutexLocker locker(&state.mutex);
        state.busy = false;
        if (state.queue.isEmpty()) {
            state.idle.wakeAll();
        }
    }
    for (;;) {
        QJsonObject request;
        {
            const QMutexLocker locker(&state.mutex);
            while (state.queue.isEmpty() && !state.stopping) {
                state.wake.wait(&state.mutex);
            }
            if (state.dropping || state.queue.isEmpty()) {
                state.idle.wakeAll();
                break;
            }
            request = state.queue.takeFirst();
            state.busy = true;
        }
        if (state.beforeEach) {
            state.beforeEach();
        }
        QJsonObject reply;
        if (state.backend) {
            reply = state.backend->Handle(request);
        } else {
            qCDebug(lcNotes) << "request id" << request.value(QLatin1StringView("id")).toString()
                             << ": no backend; refused io";
            reply = QJsonObject{{QLatin1StringView("id"), request.value(QLatin1StringView("id"))},
                                {QLatin1StringView("ok"), false},
                                {QLatin1StringView("error"),
                                 QString::fromUtf8(disk::kCodeIo.data(), static_cast<qsizetype>(disk::kCodeIo.size()))}};
        }
        {
            const QMutexLocker locker(&state.mutex);
            state.busy = false;
            if (state.owner != nullptr) {
                emit state.owner->Replied(reply);
            }
            if (state.queue.isEmpty()) {
                state.idle.wakeAll();
            }
        }
    }
    state.backend.reset();
    if (state.onExit) {
        state.onExit();
    }
    const QMutexLocker locker(&state.mutex);
    state.running = false;
}

}  
