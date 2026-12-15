
#include "src/notes/notes_link.h"

#include <QLoggingCategory>

#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop::notes {
namespace {

Q_LOGGING_CATEGORY(lcNotes, "haoma.notes")

}  

NotesLink::NotesLink(Dispatcher* dispatcher, Options options)
    : dispatcher_(dispatcher), options_(std::move(options)) {
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this] { FireTimer(); });
    QObject::connect(&trashAgeTimer_, &QTimer::timeout, &trashAgeTimer_, [this] { SendTrashAge(); });
}

NotesLink::~NotesLink() { Stop(); }

void NotesLink::Send(const QJsonObject& request) {
    if (!worker_) {
        if (Parked()) {
            qCDebug(lcNotes) << "request id" << request.value(QLatin1StringView("id")).toString()
                             << ": the disk side from before still works; dropped";
            return;
        }
        parked_ = nullptr;
        qCDebug(lcNotes) << "the disk side starts";
        NotesWorker::Options worker;
        worker.backend = DiskBackend(options_.disk);
        worker.beforeEach = options_.beforeEach;
        worker_ = std::make_unique<NotesWorker>(std::move(worker));
        QObject::connect(worker_.get(), &NotesWorker::Replied, worker_.get(),
                         [this](const QJsonObject& reply) { dispatcher_->OnDiskReply(reply); });
    }
    worker_->Send(request);
}

void NotesLink::Follow(const NotesPart& notes) {
    if (notes.running) {
        if (!timer_.isActive()) {
            qCDebug(lcNotes) << "the scan timer starts";
            timer_.start(options_.scanEvery);
        }
        if (options_.trashTtlDays > 0 && !trashAgeTimer_.isActive()) {
            qCDebug(lcNotes) << "the trash age timer starts";
            trashAgeTimer_.start(options_.trashAgeEvery);
        }
        return;
    }
    if (timer_.isActive()) {
        qCDebug(lcNotes) << "the scan timer stops";
        timer_.stop();
    }
    if (trashAgeTimer_.isActive()) {
        qCDebug(lcNotes) << "the trash age timer stops";
        trashAgeTimer_.stop();
    }
    if (worker_) {
        StopWorker();
        worker_.reset();
    }
}

void NotesLink::FireTimer() { dispatcher_->OnAction(Source::System, system_events::kNotesScanTimer); }

void NotesLink::SendTrashAge() {
    if (options_.trashTtlDays <= 0) {
        qCDebug(lcNotes) << "trash_ttl_days is off; no age check";
        return;
    }
    const QDateTime now = options_.now ? options_.now().toUTC() : QDateTime::currentDateTimeUtc();
    dispatcher_->OnAction(Source::System, system_events::kNotesTrashAge,
                          {{QLatin1StringView("now"), TimeWord(now)},
                           {QLatin1StringView("ttl_days"), options_.trashTtlDays}});
}

void NotesLink::Stop() {
    timer_.stop();
    trashAgeTimer_.stop();
    if (worker_) {
        StopWorker();
    }
}

bool NotesLink::Parked() const { return parked_ && parked_(); }

void NotesLink::StopWorker() {
    const bool finished = worker_->Stop(options_.stopCap);
    qCDebug(lcNotes) << "the disk side stops; its queue" << (finished ? "finished" : "was dropped");
    if (!finished) {
        parked_ = worker_->ThreadRunning();
    }
}

}  
