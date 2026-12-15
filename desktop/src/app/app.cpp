
#include "src/app/app.h"

#include <QApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFontDatabase>
#include <QJsonObject>
#include <QLoggingCategory>

#include <functional>
#include <memory>
#include <utility>

#include "src/app/browser.h"
#include "src/app/log.h"
#include "src/app/missing_parts.h"
#ifdef HAOMA_DEBUG_TRACE
#include "src/dev/trace.h"
#endif
#include "src/core/calls.h"
#include "src/core/clipboard.h"
#include "src/core/devicelink.h"
#include "src/core/image_decode.h"
#include "src/core/inherited.h"
#include "src/core/notes_items.h"
#include "src/core/wipe.h"
#include "src/notes/notes_key.h"
#include "src/ui/cover_window.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {

Q_LOGGING_CATEGORY(lcApp, "haoma.app")

namespace {

constexpr QLatin1StringView kKeyArg{"key"};

constexpr std::chrono::milliseconds kRestoreWait{6000};

constexpr std::chrono::milliseconds kWorkerWait{3000};

void LeaveWorker(std::unique_ptr<QThread>& thread, const char* what) {
    if (thread != nullptr && !thread->wait(QDeadlineTimer(kWorkerWait))) {
        qCDebug(lcApp) << what << "worker still runs after" << kWorkerWait.count() << "ms; left to the exit";
        QThread* running = thread.release();
        QObject::disconnect(running, nullptr, nullptr, nullptr);
    }
}

QString OpenTabsPath(const Paths& paths) { return paths.stateDir + QStringLiteral("/open-tabs"); }

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

class AppOutbox final : public Outbox {
   public:
    struct Sinks {
        std::function<void(const QByteArray&)> toHaoma;
        std::function<void(const QByteArray&)> toKeeper;
        std::function<void(const QJsonObject&)> toDisk;
    };
    explicit AppOutbox(Sinks sinks) : sinks_(std::move(sinks)) {}

    void ToHaoma(const QByteArray& frame) override { sinks_.toHaoma(frame); }
    void ToKeeper(const QByteArray& line) override { sinks_.toKeeper(line); }
    void ToDisk(const QJsonObject& request) override { sinks_.toDisk(request); }

   private:
    Sinks sinks_;
};

notes::NotesLink::Options LinkOptions(const Paths& paths, const LocalSettings& settings) {
    notes::NotesLink::Options options;
    options.disk.root = paths.dataDir;
    options.trashTtlDays = settings.TrashTtlDays();
    return options;
}

}  

NotesStarter::NotesStarter(std::function<void()> start) : start_(std::move(start)) {
    connect(this, &NotesStarter::Due, this, &NotesStarter::Start, Qt::QueuedConnection);
    retry_.setSingleShot(true);
    retry_.setInterval(kRetryEvery);
    connect(&retry_, &QTimer::timeout, this, &NotesStarter::Start);
}

void NotesStarter::RetryLater() { retry_.start(); }

void NotesStarter::Start() { start_(); }

App::App(QApplication& qapp, const Paths& paths, KeeperLink::Options keeper)
    : qapp_(qapp),
      settings_(paths.settingsFile),
      outbox_(std::make_unique<AppOutbox>(
          AppOutbox::Sinks{.toHaoma = [this](const QByteArray& frame) { haoma_->Send(frame); },
                           .toKeeper = [this](const QByteArray& line) { keeper_->Write(line); },
                           .toDisk = [this](const QJsonObject& request) { notes_->Send(request); }})),
      dispatcher_(std::make_unique<Dispatcher>(&store_, outbox_.get())),
      keeper_(std::make_unique<KeeperLink>(
          std::move(keeper),
          KeeperLink::Hooks{
              .onLine =
                  [this](const QByteArray& line) {
                      dispatcher_->OnKeeperLine(line);
                      AfterInput();
                  },
              .onGone =
                  [this] {
                      dispatcher_->OnAction(Source::System, system_events::kKeeperGone);
                      AfterInput();
                  }})),
      haoma_(std::make_unique<HaomaLink>(HaomaLink::Hooks{
          .onFrame =
              [this](const QByteArray& frame) {
                  dispatcher_->OnHaomaFrame(frame);
                  AfterInput();
              },
          .onMade =
              [this] {
                  dispatcher_->OnAction(Source::System, system_events::kHaomaConnectionMade);
                  AfterInput();
              },
          .onLost =
              [this] {
                  dispatcher_->OnAction(Source::System, system_events::kHaomaConnectionLost);
                  AfterInput();
              }})),
      notes_(std::make_unique<notes::NotesLink>(dispatcher_.get(), LinkOptions(paths, settings_))),
      openTabs_(OpenTabsPath(paths)),
      stateDir_(paths.stateDir) {
    restoreTimer_.setSingleShot(true);
    restoreTimer_.setInterval(kRestoreWait);
    dispatcher_->SetListener([this](PartSet parts, ViewSet views) { OnChange(parts, views); });
    dispatcher_->SetNoteKeyRule([](const QString& folder, const QSet<QString>& ids) {
        return notes::NewNoteKey(folder, ids, notes::SystemKeySource());
    });
    window_ = std::make_unique<CoverWindow>(
        &store_,
        [this](std::string_view action, const QJsonObject& args) {
            dispatcher_->OnAction(Source::Person, action, args);
            AfterInput();
        },
        [this](std::string_view name, const QJsonObject& args) { return dispatcher_->Request(Source::Disk, name, args); },
        NotesRoots{ToQString(disk::kNotesArea), ToQString(disk::kTrashArea)}, [this] { OnWindowClosing(); },
        CoverWindow::LockSends{
            .system =
                [this](std::string_view event) {
                    dispatcher_->OnAction(Source::System, event);
                    AfterInput();
                },
            .secret = [this](std::string_view verb,
                             const SecretText& secret) { return dispatcher_->RequestSecret(verb, secret); },
            .change = [this](std::string_view verb, const SecretText& current,
                             const SecretText& next) { return dispatcher_->RequestSecretChange(verb, current, next); },
            .keeper = [this](std::string_view verb, const QJsonObject& args) {
                return dispatcher_->Request(Source::Keeper, verb, args);
            },
            .wipePin = [this](const SecretText& pin) {
                const QString id = dispatcher_->RequestWipePin(pin);
                AfterInput();
                return id;
            },
            .consentPin = [this](const SecretText& pin) {
                const QString id = dispatcher_->RequestPanicConsentPin(pin);
                AfterInput();
                return id;
            }});
    window_->SetVideoFrames(&videoFrames_);
    dispatcher_->SetNotesSink(
        {.opened = [this](const QJsonObject& note) { window_->TakeOpened(note); },
         .saved = [this](const QJsonObject& saved) { window_->TakeSaved(saved); },
         .refused = [this](const QJsonObject& refused) { window_->TakeRefused(refused); },
         .reloadRefused = [this](const QJsonObject& refused) { window_->TakeReloadRefused(refused); },
         .draft = [this](const QJsonObject& draft) { window_->TakeDraft(draft); },
         .read = [this](const QJsonObject& read) { window_->TakeRead(read); },
         .restored = [this](const QJsonObject& restored) { window_->TakeRestored(restored); },
         .search = [this](const QJsonObject& search) { window_->TakeSearchReply(search); },
         .attached = [this](const QJsonObject& attached) { window_->TakeAttached(attached); },
         .foundAttachment = [this](const QJsonObject& found) { window_->TakeFoundAttachment(found); }});
    starter_ = std::make_unique<NotesStarter>([this] {
        if (store_.coverNotes.running || store_.lock.screen == screens::Screen::Messenger) {
            return;
        }
        if (notes_->Parked()) {
            if (!parkedWait_) {
                qCDebug(lcApp) << "the disk side from before still works; notes_start waits for it";
                parkedWait_ = true;
            }
            starter_->RetryLater();
            return;
        }
        if (parkedWait_) {
            qCDebug(lcApp) << "the disk side from before ended; notes_start goes out";
            parkedWait_ = false;
        }
        StartNotes();
    });
    QObject::connect(&restoreTimer_, &QTimer::timeout, starter_.get(), [this] { OnRestoreTimeout(); });
    zoomWrite_.setSingleShot(true);
    zoomWrite_.setInterval(kZoomWriteDelay);
    QObject::connect(&zoomWrite_, &QTimer::timeout, starter_.get(), [this] { WriteSettings(); });
    quitTimer_.setSingleShot(true);
    quitTimer_.setInterval(kQuitCap);
    QObject::connect(&quitTimer_, &QTimer::timeout, starter_.get(),
                     [this] { EndQuit("the lock was not answered within the cap"); });
    pairingTimer_.setInterval(inherited::kTimerMs);
    QObject::connect(&pairingTimer_, &QTimer::timeout, starter_.get(), [this] {
        dispatcher_->OnAction(Source::System, system_events::kPairingTimer,
                              {{QStringLiteral("now"), QDateTime::currentSecsSinceEpoch()}});
        AfterInput();
    });
    pairingTimer_.start();
    linkTimer_.setInterval(devicelink::kTimerMs);
    QObject::connect(&linkTimer_, &QTimer::timeout, starter_.get(), [this] {
        dispatcher_->OnAction(Source::System, system_events::kLinkTimer,
                              {{QStringLiteral("now"), QDateTime::currentMSecsSinceEpoch()}});
        AfterInput();
    });
    callHoldTimer_.setSingleShot(true);
    callHoldTimer_.setInterval(kCallHoldWait);
    QObject::connect(&callHoldTimer_, &QTimer::timeout, starter_.get(), [this] {
        dispatcher_->OnAction(Source::System, system_events::kCallHoldTimeout,
                              {{QStringLiteral("serial"), static_cast<qint64>(callHoldSerial_)}});
        AfterInput();
    });
    callWatchTimer_.setInterval(static_cast<int>(calls::kWatchTickMs));
    QObject::connect(&callWatchTimer_, &QTimer::timeout, starter_.get(), [this] {
        dispatcher_->OnAction(Source::System, system_events::kCallWatchTick);
        AfterInput();
        FollowKeepAwake();
    });
    constexpr int kLevelsTickMs = 40;
    levelsTimer_.setInterval(kLevelsTickMs);
    QObject::connect(&levelsTimer_, &QTimer::timeout, starter_.get(), [this] {
        if (route_ != nullptr) {
            window_->ShowPeaks(route_->Peaks());
        }
    });
    QApplication::setQuitOnLastWindowClosed(false);
    idle_ = std::make_unique<IdleTimer>(qapp_, [this] {
        dispatcher_->OnAction(Source::System, system_events::kIdleTimer);
        AfterInput();
    });
    system_ = SystemEvents::Start(qapp_, [this](std::string_view event) {
        dispatcher_->OnAction(Source::System, event);
        AfterInput();
    });
    panic_ = std::make_unique<PanicKeys>(qapp_, [this] {
        dispatcher_->OnAction(Source::System, system_events::kTripleEscape);
        AfterInput();
    });
    clipboard_ = std::make_unique<ClipboardOwner>(clipboard::kClearAfter, [this] {
        dispatcher_->OnAction(Source::System, system_events::kClipboardTimer);
        AfterInput();
    });
    StartRing();
}

void App::StartNotes() {
    BeginTabsRestore();
    dispatcher_->OnAction(Source::System, system_events::kNotesStart);
    notes_->SendTrashAge();
}

App::~App() {
    LeaveWorker(hashThread_, "binaries: hash");
    LeaveWorker(partsThread_, "missing parts:");
}

void App::SetBinaries(QList<binaries::File> files) { binaryFiles_ = std::move(files); }

void App::FollowBinaries() {
    if (!store_.status.binariesAsked || hashThread_ != nullptr || binaryFiles_.isEmpty()) {
        return;
    }
    auto result = std::make_shared<QJsonObject>();
    hashThread_.reset(
        QThread::create([files = binaryFiles_, result] { *result = binaries::HashFiles(files); }));
    QObject::connect(hashThread_.get(), &QThread::finished, hashThread_.get(), [this, result] {
        dispatcher_->OnAction(Source::System, system_events::kBinariesHashed, *result);
    });
    qCDebug(lcApp) << "binaries: hash worker started for" << binaryFiles_.size() << "files";
    hashThread_->start();
}

void App::StartPartsCheck() {
    if (partsThread_ != nullptr && !partsThread_->isFinished()) {
        qCDebug(lcApp) << "missing parts: the last check still runs; none started";
        return;
    }
    const bool emojiFont = missing_parts::HasEmojiFont(QFontDatabase::families());
    auto result = std::make_shared<QJsonObject>();
    partsThread_.reset(QThread::create(
        [emojiFont, result] { *result = missing_parts::Body(missing_parts::Check(emojiFont)); }));
    QObject::connect(partsThread_.get(), &QThread::finished, partsThread_.get(), [this, result] {
        dispatcher_->OnAction(Source::System, system_events::kMissingParts, *result);
    });
    qCDebug(lcApp) << "missing parts: check started";
    partsThread_->start();
}

bool App::StopNotes() {
    notes_->Stop();
    return !notes_->Parked();
}

void App::Start() {
    image_decode::Start();
    QJsonObject read = settings_.Read();
    writtenTheme_ = read.value(QLatin1StringView("theme")).toString(store_.settings.theme);
    writtenZoom_ = read.value(QLatin1StringView("zoom")).toDouble(store_.settings.zoom);
    writtenReveal_ = read.value(QLatin1StringView("reveal")).toBool(store_.settings.revealOpenNote);
    writtenRestoreTabs_ = read.value(QLatin1StringView("restore")).toBool(store_.settings.restoreTabs);
    writtenNoteMaxWidth_ = read.value(QLatin1StringView("width")).toInt(store_.settings.noteMaxWidth);
    writtenNoteFont_ = read.value(QLatin1StringView("font")).toString(store_.settings.noteFont);
    if (!stateDir_.isEmpty()) {
        read.insert(QStringLiteral("state_dir"), QDir(stateDir_).absolutePath());
    }
    dispatcher_->OnAction(Source::System, system_events::kLocalSettingsRead, read);
    FollowSettings();
    window_->show();
    notesStarted_ = true;
    StartNotes();
    keeper_->Start();
}

void App::CloseKeeper() { keeper_->CloseInput(); }

bool App::WaitKeeper() { return keeper_->WaitStopped(); }

App::Ended App::End() {
    if (zoomWrite_.isActive()) {
        WriteSettings();
    }
    haoma_->Close();
    CloseKeeper();
    Ended ended;
    ended.notesStopped = StopNotes();
    ended.keeperStopped = WaitKeeper();
    ended.keeperExitedCleanly = keeper_->ExitedCleanly();
    if (!ended.keeperStopped) {
        qCDebug(lcApp) << "the keeper was killed after its cap";
    }
    return ended;
}

void App::OnChange(PartSet parts, ViewSet  ) {
    if (parts.Has(Part::Settings)) {
        FollowSettings();
        FollowRestoreTabsSetting();
    }
    if (parts.Has(Part::Settings) || parts.Has(Part::Lock) || parts.Has(Part::Calls)) {
        FollowIdleTimer();
    }
    if (parts.Has(Part::Calls)) {
        FollowCallWatchTimer();
    }
    if (parts.Has(Part::Calls) || parts.Has(Part::Lock) || parts.Has(Part::Session)) {
        FollowKeepAwake();
    }
    if (parts.Has(Part::Calls) || parts.Has(Part::Lock)) {
        FollowAudioRoute();
        FollowRoute();
        FollowVolume();
        FollowLevels();
        FollowVideo();
    }
    if (parts.Has(Part::Calls) || parts.Has(Part::Lock) || parts.Has(Part::Settings) || parts.Has(Part::Chats) ||
        parts.Has(Part::Contacts)) {
        FollowRing();
    }
    if (parts.Has(Part::CoverNotes)) {
        window_->FollowNotes();
        FollowTabsRestore();
        FollowTabsWrite();
    }
    if (parts.Has(Part::Lock)) {
        window_->FollowLock();
        const bool unlocked = store_.lock.mode == ToQString(keeper::kModeUnlocked);
        if (wasUnlocked_ && !unlocked) {
            ClipboardOwner::ClearSelection();
        }
        if (!wasUnlocked_ && unlocked) {
            StartPartsCheck();
        }
        wasUnlocked_ = unlocked;
    }
    if (parts.Has(Part::Chats) || parts.Has(Part::Contacts) || parts.Has(Part::Calls)) {
        window_->FollowChats();
    }
    if (parts.Has(Part::Session) || parts.Has(Part::Settings)) {
        window_->FollowSelf();
    }
    if (parts.Has(Part::Timeline)) {
        window_->FollowTimeline();
    }
    if (parts.Has(Part::Drafts)) {
        window_->FollowDrafts();
    }
    if (parts.Has(Part::Status)) {
        window_->FollowStatus();
        FollowBinaries();
    }
    if (parts.Has(Part::LinkedDevices)) {
        window_->FollowLinkedDevices();
    }
    if (parts.Has(Part::Files)) {
        window_->FollowFiles();
    }
    if (parts.Has(Part::Invites)) {
        window_->FollowInvites();
    }
    if (parts.Has(Part::CoverNotes) || parts.Has(Part::Lock)) {
        notes_->Follow(store_.coverNotes);
        StartNotesAtTheCover();
    }
    if (parts.Has(Part::Clipboard)) {
        FollowClipboard();
    }
    if (parts.Has(Part::Links)) {
        window_->FollowLinks();
        FollowLinks();
    }
    if (parts.Has(Part::Erase)) {
        window_->FollowErase();
    }
    if (parts.Has(Part::Session)) {
        FollowSelfDestruct();
    }
}

void App::FollowSelfDestruct() {
    if (store_.session.selfDestructs == selfDestructsRun_) {
        return;
    }
    selfDestructsRun_ = store_.session.selfDestructs;
    const bool cleared = log::Clear();
#ifdef HAOMA_DEBUG_TRACE
    dev::TraceSelfDestruct(cleared);
#else
    static_cast<void>(cleared);
#endif
}

void App::FollowClipboard() {
    if (clipboard_ == nullptr) {
        return;
    }
    if (store_.clipboard.clears != clearsRun_) {
        clearsRun_ = store_.clipboard.clears;
        clipboard_->Clear();
    }
    if (store_.clipboard.copies != copiesPut_) {
        copiesPut_ = store_.clipboard.copies;
        clipboard_->Put(
            {.text = store_.clipboard.text, .html = store_.clipboard.html, .image = store_.clipboard.image});
    }
}

void App::FollowLinks() {
    if (store_.links.opens == linksOpened_) {
        return;
    }
    linksOpened_ = store_.links.opens;
    OpenLink(store_.links.opened, store_.links.browser);
}

void App::OverrideIdleTimeout(std::chrono::seconds timeout) {
    qCDebug(lcApp) << "idle timeout from the command line:" << timeout.count() << "s; the vault's is not used";
    idleOverride_ = timeout;
    idle_->SetTimeout(timeout);
}

void App::FollowIdleTimer() {
    const int seconds = store_.settings.vaultFields.value(QLatin1StringView("idle_timeout_seconds")).toInt();
    if (seconds > 0 && idleOverride_.count() == 0) {
        idle_->SetTimeout(std::chrono::seconds(seconds));
    }
    idle_->SetRunning(store_.lock.screen == screens::Screen::Messenger && !calls::AnyAccepted(store_));
}

void App::FollowSleep() {
    if (system_ != nullptr && store_.lock.locksOut == 0) {
        system_->SleepReady();
    }
}

void App::FollowQuit() {
    if (!store_.lock.quitting || quitDone_) {
        return;
    }
    if (!quitStarted_) {
        quitStarted_ = true;
        qCDebug(lcApp) << "quit: the window is hidden; waiting for the lock, at most" << kQuitCap.count() << "s";
        quitTimer_.start();
        if (quitHooks_.started) {
            quitHooks_.started();
        }
    }
    if (store_.session.keeperGone) {
        EndQuit("the keeper is gone");
        return;
    }
    if (store_.lock.locksOut > 0) {
        return;
    }
    const bool lower = store_.lock.mode != ToQString(keeper::kModeHardLock);
    const bool stopFailed = store_.lock.reason == ToQString(keeper::kReasonDaemonFailed);
    if ((lower || stopFailed) && !quitRetried_) {
        quitRetried_ = true;
        qCDebug(lcApp) << "quit: the lock left mode" << store_.lock.mode << "reason" << store_.lock.reason
                       << "; lock hard-lock once more";
        dispatcher_->OnAction(Source::Person, person_actions::kFileQuit);
        if (store_.lock.locksOut > 0) {
            return;
        }
    }
    qCDebug(lcApp) << "quit: the mode is" << store_.lock.mode << "reason" << store_.lock.reason;
    EndQuit("the lock was answered");
}

void App::EndQuit(const char* why) {
    if (quitDone_) {
        return;
    }
    quitDone_ = true;
    quitTimer_.stop();
    qCDebug(lcApp) << "quit: the app ends," << why;
    if (quitHooks_.done) {
        quitHooks_.done();
    }
}

void App::AfterInput() {
    FollowHaoma();
    FollowSleep();
    FollowQuit();
    FollowLinkTimer();
    FollowCallHoldTimer();
}

void App::FollowLinkTimer() {
    const bool wanted = devicelink::TimerWanted(store_) || wipe::TimerWanted(store_);
    if (wanted && !linkTimer_.isActive()) {
        linkTimer_.start();
    } else if (!wanted && linkTimer_.isActive()) {
        linkTimer_.stop();
    }
}

void App::FollowHaoma() {
    const SessionPart& session = store_.session;
    if (session.apiAddr.isEmpty()) {
        haoma_->Stop();
        return;
    }
    haoma_->Follow({.addr = session.apiAddr, .certPath = session.certPath, .tokenPath = session.tokenPath});
}

void App::SetQuitHooks(QuitHooks hooks) { quitHooks_ = std::move(hooks); }

void App::ShowAsked(const QByteArray& token) {
    qCDebug(lcApp) << "second launch:" << (token.isEmpty() ? "no activation token" : "with an activation token");
    dispatcher_->OnAction(Source::System, system_events::kSecondLaunch);
    AfterInput();
    RaiseWindow(token);
}

void App::RaiseWindow(const QByteArray& token) {
    if (!store_.lock.windowShown) {
        qCDebug(lcApp) << "the window stays hidden while the app quits";
        return;
    }
    if (!token.isEmpty()) {
        qputenv("XDG_ACTIVATION_TOKEN", token);
    }
    window_->Raise();
    qunsetenv("XDG_ACTIVATION_TOKEN");
}

void App::StartNotesAtTheCover() {
    if (!notesStarted_ || store_.coverNotes.running || store_.lock.screen == screens::Screen::Messenger) {
        return;
    }
    emit starter_->Due();
}

void App::FollowSettings() {
    const SettingsPart& s = store_.settings;
    const theme::Theme& chosen = theme::FindTheme(s.theme);
    const QString id = ToQString(chosen.id);
    if (!s.theme.isEmpty() && s.theme != id) {
        qCDebug(lcApp) << "theme id not known; the default is drawn";
    }
    if (id != drawnTheme_ || s.zoom != drawnZoom_) {
        theme::Apply(qapp_, chosen, s.zoom);
        drawnTheme_ = id;
        drawnZoom_ = s.zoom;
    }
    window_->Refresh();
    const bool othersWritten = s.theme == writtenTheme_ && s.revealOpenNote == writtenReveal_ &&
                               s.restoreTabs == writtenRestoreTabs_ && s.noteMaxWidth == writtenNoteMaxWidth_ &&
                               s.noteFont == writtenNoteFont_;
    if (othersWritten && s.zoom == writtenZoom_) {
        zoomWrite_.stop();
        return;
    }
    if (othersWritten) {
        zoomWrite_.start();
        return;
    }
    WriteSettings();
}

void App::WriteSettings() {
    zoomWrite_.stop();
    const SettingsPart& s = store_.settings;
    if (settings_.Write({s.theme, s.zoom, s.revealOpenNote, s.restoreTabs, s.noteMaxWidth, s.noteFont})) {
        writtenTheme_ = s.theme;
        writtenZoom_ = s.zoom;
        writtenReveal_ = s.revealOpenNote;
        writtenRestoreTabs_ = s.restoreTabs;
        writtenNoteMaxWidth_ = s.noteMaxWidth;
        writtenNoteFont_ = s.noteFont;
        qCDebug(lcApp) << "settings.ini written";
    } else {
        qCWarning(lcApp) << "settings.ini cannot be written; the View settings hold until the app ends";
    }
}

void App::FollowRestoreTabsSetting() {
    const bool on = store_.settings.restoreTabs;
    if (on == restoreTabsWasOn_) {
        return;
    }
    restoreTabsWasOn_ = on;
    if (!on) {
        openTabs_.Delete();
        return;
    }
    if (store_.coverNotes.running && writingAllowed_) {
        if (openTabs_.Write(store_.coverNotes.openOrder, store_.coverNotes.active)) {
            writtenKeys_ = store_.coverNotes.openOrder;
            writtenActive_ = store_.coverNotes.active;
            everWroteTabs_ = true;
        }
    }
}

void App::BeginTabsRestore() {
    restoreTimer_.stop();
    restoreQueued_ = false;
    pendingTabKeys_.clear();
    pendingActiveKey_.clear();
    if (bannerShown_) {
        window_->SetStorageSlow(false);
        bannerShown_ = false;
    }
    ++restoreGen_;
    writingAllowed_ = false;
    if (!store_.settings.restoreTabs) {
        awaitingRestore_ = false;
        writingAllowed_ = true;
        qCDebug(lcApp) << "tabs restore: restore_tabs is off; nothing read";
        return;
    }
    const OpenTabsRead read = openTabs_.Read();
    pendingTabKeys_ = read.keys;
    pendingActiveKey_ = read.active;
    awaitingRestore_ = true;
    window_->SetAwaitingRestore(true);
    restoreTimer_.start();
    qCDebug(lcApp) << "tabs restore: waiting for the first scan; keys read" << pendingTabKeys_.size();
}

void App::FollowTabsRestore() {
    const NotesPart& notes = store_.coverNotes;
    if (notesWereRunning_ && !notes.running) {
        StopTabsRestore();
    }
    notesWereRunning_ = notes.running;
    if (!notes.running) {
        return;
    }
    if (awaitingRestore_ && notes.scanned && !restoreQueued_) {
        restoreTimer_.stop();
        restoreQueued_ = true;
        const std::uint64_t gen = restoreGen_;
        QTimer::singleShot(0, starter_.get(), [this, gen] { FinishTabsRestore(gen); });
        return;
    }
    if (!awaitingRestore_ && bannerShown_ && notes.scanned) {
        qCDebug(lcApp) << "tabs restore: a scan answered after the wait gave up; the banner goes";
        window_->SetStorageSlow(false);
        bannerShown_ = false;
    }
}

void App::StopTabsRestore() {
    restoreTimer_.stop();
    restoreQueued_ = false;
    if (awaitingRestore_) {
        awaitingRestore_ = false;
        window_->SetAwaitingRestore(false);
    }
    pendingTabKeys_.clear();
    pendingActiveKey_.clear();
    if (bannerShown_) {
        window_->SetStorageSlow(false);
        bannerShown_ = false;
    }
    writingAllowed_ = false;
}

void App::FinishTabsRestore(std::uint64_t gen) {
    restoreQueued_ = false;
    if (gen != restoreGen_ || !awaitingRestore_ || ending_ || !store_.coverNotes.running) {
        qCDebug(lcApp) << "tabs restore: late; dropped";
        return;
    }
    awaitingRestore_ = false;
    window_->SetAwaitingRestore(false);
    const QString notesRoot = ToQString(disk::kNotesArea);
    QStringList keys;
    for (const QString& key : pendingTabKeys_) {
        if (IsRestorable(store_.coverNotes, key, notesRoot)) {
            keys.append(key);
        } else {
            qCDebug(lcApp).noquote() << "tabs restore: left out (no note under notes):" << key;
        }
    }
    qCDebug(lcApp) << "tabs restore: opening" << keys.size() << "of" << pendingTabKeys_.size() << "read";
    for (const QString& key : keys) {
        dispatcher_->OnAction(Source::Person, person_actions::kEditNote, QJsonObject{{kKeyArg, key}});
    }
    QString active = pendingActiveKey_;
    if (!keys.contains(active)) {
        active = keys.isEmpty() ? QString() : keys.first();
    }
    if (!active.isEmpty()) {
        dispatcher_->OnAction(Source::Person, person_actions::kEditNote, QJsonObject{{kKeyArg, active}});
    }
    pendingTabKeys_.clear();
    pendingActiveKey_.clear();
    writingAllowed_ = true;
}

void App::OnRestoreTimeout() {
    if (!awaitingRestore_ || ending_) {
        return;
    }
    qCDebug(lcApp) << "tabs restore: storage not responding; the wait gives up";
    awaitingRestore_ = false;
    restoreQueued_ = false;
    pendingTabKeys_.clear();
    pendingActiveKey_.clear();
    window_->SetAwaitingRestore(false);
    window_->SetStorageSlow(true);
    bannerShown_ = true;
    writtenKeys_ = store_.coverNotes.openOrder;
    writtenActive_ = store_.coverNotes.active;
    everWroteTabs_ = true;
    writingAllowed_ = true;
}

void App::FollowTabsWrite() {
    if (ending_ || !store_.coverNotes.running || !writingAllowed_ || !store_.settings.restoreTabs) {
        return;
    }
    const NotesPart& notes = store_.coverNotes;
    if (everWroteTabs_ && notes.openOrder == writtenKeys_ && notes.active == writtenActive_) {
        return;
    }
    if (openTabs_.Write(notes.openOrder, notes.active)) {
        writtenKeys_ = notes.openOrder;
        writtenActive_ = notes.active;
        everWroteTabs_ = true;
        qCDebug(lcApp) << "tabs: written" << writtenKeys_.size() << "keys";
    } else {
        qCWarning(lcApp) << "tabs: open-tabs cannot be written";
    }
}

void App::OnWindowClosing() {
    ending_ = true;
    restoreTimer_.stop();
}

bool App::FireRestoreTimeoutForTest() {
    if (!restoreTimer_.isActive()) {
        return false;
    }
    restoreTimer_.stop();
    OnRestoreTimeout();
    return true;
}

}  
