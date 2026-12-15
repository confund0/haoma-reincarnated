
#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QJsonObject>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>

#include <atomic>
#include <chrono>
#include <memory>
#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"
#include "src/notes/notes_backend.h"
#include "src/notes/notes_disk.h"
#include "src/notes/notes_link.h"
#include "src/notes/notes_worker.h"

namespace {

namespace em = haoma::desktop;
namespace notes = haoma::desktop::notes;
namespace disk = haoma::desktop::disk;

constexpr int kMany = 20;
constexpr std::chrono::milliseconds kNever{std::chrono::hours(1)};

QString Word(std::string_view word) { return QString::fromUtf8(word.data(), static_cast<qsizetype>(word.size())); }

notes::NotesWorker::Options WorkerOptions(const QString& root) {
    notes::NotesDisk::Options disk;
    disk.root = root;
    notes::NotesWorker::Options options;
    options.backend = notes::DiskBackend(disk);
    return options;
}

struct BackendThreads {
    QThread* madeOn = nullptr;
    std::atomic<QThread*> endedOn{nullptr};
};

class CountingBackend final : public notes::NotesBackend {
   public:
    explicit CountingBackend(BackendThreads* threads) : threads_(threads) { threads_->madeOn = QThread::currentThread(); }
    ~CountingBackend() override { threads_->endedOn = QThread::currentThread(); }
    CountingBackend(const CountingBackend&) = delete;
    CountingBackend& operator=(const CountingBackend&) = delete;
    CountingBackend(CountingBackend&&) = delete;
    CountingBackend& operator=(CountingBackend&&) = delete;

    QJsonObject Handle(const QJsonObject& request) override {
        ++handled_;
        return {{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                {QStringLiteral("ok"), true},
                {QStringLiteral("handled"), handled_}};
    }

   private:
    BackendThreads* threads_;
    int handled_ = 0;
};

QJsonObject Request(int id, std::string_view verb, const QJsonObject& args = {}) {
    return {{QStringLiteral("id"), QStringLiteral("d%1").arg(id)},
            {QStringLiteral("verb"), Word(verb)},
            {QStringLiteral("args"), args}};
}

struct Heard {
    QStringList ids;
    QList<QThread*> threads;
};

void Listen(notes::NotesWorker& worker, Heard& heard) {
    QObject::connect(&worker, &notes::NotesWorker::Replied, &worker, [&heard](const QJsonObject& reply) {
        heard.ids.append(reply.value(QStringLiteral("id")).toString());
        heard.threads.append(QThread::currentThread());
    });
}

class LinkOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray&  ) override {}
    void ToKeeper(const QByteArray&  ) override {}
    void ToDisk(const QJsonObject& request) override {
        ++sent;
        if (link != nullptr) {
            link->Send(request);
        }
    }

    notes::NotesLink* link = nullptr;
    int sent = 0;
};

}  

class NotesWorkerTest : public QObject {
    Q_OBJECT

   private slots:
    void RepliesComeInOrderOnTheCallersThread();
    void AnyBackendRunsOnTheDiskSidesThread();
    void StopFinishesTheQueueWithinItsCap();
    void StopPastItsCapDropsTheRest();
    void StopKeepsTheQueueInOrder();
    void LinkFollowsTheCoverNotes();
    void LinkSendsTheTrashAgeOnlyWhenOn();
    void LinkStartsNoDiskSideWhileOneIsParked();
};

void NotesWorkerTest::RepliesComeInOrderOnTheCallersThread() {
    QTemporaryDir dir;
    notes::NotesWorker worker(WorkerOptions(dir.path()));
    Heard heard;
    Listen(worker, heard);
    worker.Send(Request(1, disk::kScan));
    worker.Send(Request(2, disk::kCreateNote, {{QStringLiteral("key"), QStringLiteral("notes/20261014-120000-0001.md")}}));
    worker.Send(Request(3, disk::kScan));
    QVERIFY(worker.Stop(notes::kStopCap));
    QVERIFY(heard.ids.isEmpty());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(heard.ids, (QStringList{QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")}));
    for (QThread* thread : heard.threads) {
        QCOMPARE(thread, QThread::currentThread());
    }
    worker.Send(Request(4, disk::kScan));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(heard.ids.size(), qsizetype{3});
}

void NotesWorkerTest::AnyBackendRunsOnTheDiskSidesThread() {
    BackendThreads threads;
    notes::NotesWorker::Options options;
    options.backend = [&threads]() -> std::unique_ptr<notes::NotesBackend> {
        return std::make_unique<CountingBackend>(&threads);
    };
    notes::NotesWorker worker(std::move(options));
    QList<int> handled;
    QObject::connect(&worker, &notes::NotesWorker::Replied, &worker, [&handled](const QJsonObject& reply) {
        handled.append(reply.value(QStringLiteral("handled")).toInt());
    });
    worker.Send(Request(1, disk::kScan));
    worker.Send(Request(2, disk::kOpenNote, {{QStringLiteral("key"), QStringLiteral("any")}}));
    QVERIFY(worker.Stop(notes::kStopCap));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(handled, (QList<int>{1, 2}));
    QVERIFY(threads.madeOn != nullptr);
    QVERIFY(threads.madeOn != QThread::currentThread());
    QCOMPARE(threads.endedOn.load(), threads.madeOn);
}

void NotesWorkerTest::StopFinishesTheQueueWithinItsCap() {
    QTemporaryDir dir;
    notes::NotesWorker worker(WorkerOptions(dir.path()));
    Heard heard;
    Listen(worker, heard);
    for (int id = 1; id <= kMany; ++id) {
        worker.Send(Request(id, disk::kScan));
    }
    QVERIFY(worker.Stop(notes::kStopCap));
    QVERIFY(!worker.Dropping());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(heard.ids.size(), qsizetype{kMany});
    QCOMPARE(heard.ids.last(), QStringLiteral("d%1").arg(kMany));
}

void NotesWorkerTest::StopPastItsCapDropsTheRest() {
    QTemporaryDir dir;
    constexpr int kBound = 5000;
    std::atomic<bool> entered{false};
    std::atomic<bool> released{false};
    std::atomic<bool> hookDone{false};
    QSemaphore gate;
    QSemaphore exited;
    notes::NotesWorker::Options options = WorkerOptions(dir.path());
    options.beforeEach = [&entered, &released, &hookDone, &gate] {
        entered = true;
        released = gate.tryAcquire(1, kBound);
        hookDone = true;
    };
    options.onExit = [&exited] { exited.release(); };
    auto worker = std::make_unique<notes::NotesWorker>(std::move(options));
    Heard heard;
    Listen(*worker, heard);
    worker->Send(Request(1, disk::kScan));
    worker->Send(Request(2, disk::kScan));
    worker->Send(Request(3, disk::kScan));
    while (!entered) {
        QThread::yieldCurrentThread();
    }
    QVERIFY(!worker->Stop(std::chrono::milliseconds(0)));
    QVERIFY(!hookDone);
    QVERIFY(worker->Dropping());
    worker.reset();
    gate.release();
    exited.acquire();
    QVERIFY(released);
    QCoreApplication::sendPostedEvents();
    QVERIFY(heard.ids.isEmpty());
}

void NotesWorkerTest::StopKeepsTheQueueInOrder() {
    QTemporaryDir dir;
    std::atomic<int> count{0};
    std::atomic<bool> entered{false};
    QSemaphore gate;
    notes::NotesWorker::Options options = WorkerOptions(dir.path());
    options.beforeEach = [&count, &entered, &gate] {
        if (count.fetch_add(1) == 0) {
            entered = true;
            gate.acquire();
        }
    };
    notes::NotesWorker worker(std::move(options));
    Heard heard;
    Listen(worker, heard);
    worker.Send(Request(1, disk::kScan));
    while (!entered) {
        QThread::yieldCurrentThread();
    }
    worker.Send(Request(2, disk::kSaveNote, {{QStringLiteral("key"), QStringLiteral("a")}}));
    worker.Send(Request(3, disk::kWriteDraft, {{QStringLiteral("key"), QStringLiteral("a")}}));
    worker.Send(Request(4, disk::kScan));
    constexpr int kLast = 5;
    worker.Send(Request(kLast, disk::kWriteDraft, {{QStringLiteral("key"), QStringLiteral("a")}}));
    constexpr unsigned long kReleaseMs = 50;
    std::unique_ptr<QThread> releaser(QThread::create([&gate] {
        QThread::msleep(kReleaseMs);
        gate.release();
    }));
    releaser->start();
    QVERIFY(worker.Stop(notes::kStopCap));
    releaser->wait();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(heard.ids, (QStringList{QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"),
                                     QStringLiteral("d4"), QStringLiteral("d5")}));
}

void NotesWorkerTest::LinkFollowsTheCoverNotes() {
    QTemporaryDir dir;
    em::Store store;
    LinkOutbox outbox;
    em::Dispatcher dispatcher(&store, &outbox);
    notes::NotesLink::Options options;
    options.disk.root = dir.path();
    options.scanEvery = kNever;
    notes::NotesLink link(&dispatcher, options);
    outbox.link = &link;
    link.Follow(store.coverNotes);
    QVERIFY(!link.TimerActive());

    dispatcher.OnAction(em::Source::System, em::system_events::kNotesStart);
    QCOMPARE(outbox.sent, 1);
    QVERIFY(link.DiskRunning());
    link.Follow(store.coverNotes);
    QVERIFY(link.TimerActive());
    link.FireTimer();
    QCOMPARE(outbox.sent, 1);

    link.Stop();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(dispatcher.PendingCount(), 0);
    QVERIFY(store.coverNotes.items.contains(QStringLiteral("notes")));

    link.Follow(em::NotesPart{});
    QVERIFY(!link.TimerActive());
    QVERIFY(!link.DiskRunning());
    link.FireTimer();
    QCOMPARE(outbox.sent, 2);
    QVERIFY(link.DiskRunning());
    link.Stop();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(dispatcher.PendingCount(), 0);
}

void NotesWorkerTest::LinkSendsTheTrashAgeOnlyWhenOn() {
    constexpr int kTtl = 30;
    QTemporaryDir dir;
    em::Store store;
    LinkOutbox outbox;
    em::Dispatcher dispatcher(&store, &outbox);
    notes::NotesLink::Options options;
    options.disk.root = dir.path();
    options.scanEvery = kNever;
    options.trashAgeEvery = kNever;
    options.trashTtlDays = kTtl;
    constexpr int kYear = 2026;
    constexpr int kMonth = 10;
    constexpr int kDay = 14;
    constexpr int kHour = 12;
    options.now = [] { return QDateTime(QDate(kYear, kMonth, kDay), QTime(kHour, 0), QTimeZone::UTC); };
    notes::NotesLink link(&dispatcher, options);
    outbox.link = &link;
    dispatcher.OnAction(em::Source::System, em::system_events::kNotesStart);
    link.SendTrashAge();
    QCOMPARE(store.coverNotes.trashTtlDays, kTtl);
    QCOMPARE(store.coverNotes.trashNow, QStringLiteral("20261014-120000"));
    link.Follow(store.coverNotes);
    QVERIFY(link.TrashAgeTimerActive());
    link.Follow(em::NotesPart{});
    QVERIFY(!link.TrashAgeTimerActive());

    em::Store offStore;
    em::Dispatcher offDispatcher(&offStore, &outbox);
    notes::NotesLink::Options off = options;
    off.trashTtlDays = 0;
    notes::NotesLink offLink(&offDispatcher, off);
    outbox.link = &offLink;
    offDispatcher.OnAction(em::Source::System, em::system_events::kNotesStart);
    offLink.SendTrashAge();
    QCOMPARE(offStore.coverNotes.trashNow, QString());
    offLink.Follow(offStore.coverNotes);
    QVERIFY(!offLink.TrashAgeTimerActive());
    offLink.Stop();
    outbox.link = &link;
    link.Stop();
    QCoreApplication::sendPostedEvents();
}

void NotesWorkerTest::LinkStartsNoDiskSideWhileOneIsParked() {
    QTemporaryDir dir;
    constexpr int kBound = 5000;
    std::atomic<bool> entered{false};
    std::atomic<int> calls{0};
    QSemaphore gate;
    em::Store store;
    LinkOutbox outbox;
    em::Dispatcher dispatcher(&store, &outbox);
    notes::NotesLink::Options options;
    options.disk.root = dir.path();
    options.scanEvery = kNever;
    options.stopCap = std::chrono::milliseconds(0);
    options.beforeEach = [&entered, &calls, &gate] {
        if (calls++ == 0) {
            entered = true;
            static_cast<void>(gate.tryAcquire(1, kBound));
        }
    };
    notes::NotesLink link(&dispatcher, options);
    outbox.link = &link;
    QVERIFY(!link.Parked());
    dispatcher.OnAction(em::Source::System, em::system_events::kNotesStart);
    while (!entered) {
        QThread::yieldCurrentThread();
    }
    link.Follow(em::NotesPart{});
    QVERIFY(!link.DiskRunning());
    QVERIFY(link.Parked());
    link.Send(Request(1, disk::kScan));
    QVERIFY(!link.DiskRunning());
    QCOMPARE(calls.load(), 1);

    gate.release();
    QVERIFY(QTest::qWaitFor([&link] { return !link.Parked(); }, kBound));
    link.Send(Request(2, disk::kScan));
    QVERIFY(link.DiskRunning());
    QVERIFY(QTest::qWaitFor([&calls] { return calls.load() == 2; }, kBound));
    link.Follow(em::NotesPart{});
    QVERIFY(QTest::qWaitFor([&link] { return !link.Parked(); }, kBound));
}

QTEST_GUILESS_MAIN(NotesWorkerTest)
#include "notes_worker_test.moc"
