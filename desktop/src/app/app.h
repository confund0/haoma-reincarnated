
#pragma once

#include <QByteArray>
#include <QLoggingCategory>
#include <QObject>
#include <QSet>
#include <QString>
#include <QList>
#include <QStringList>
#include <QThread>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>

#include "src/app/audio_route.h"
#include "src/app/binaries.h"
#include "src/app/clipboard_owner.h"
#include "src/app/haoma_link.h"
#include "src/app/idle_timer.h"
#include "src/app/keeper_link.h"
#include "src/app/local_settings.h"
#include "src/app/open_tabs.h"
#include "src/app/panic_keys.h"
#include "src/app/ring_out.h"
#include "src/app/system_events.h"
#include "src/app/video_reader.h"
#include "src/core/dispatcher.h"
#include "src/core/store.h"
#include "src/notes/notes_link.h"

class QApplication;

namespace haoma::desktop {

Q_DECLARE_LOGGING_CATEGORY(lcApp)

class CoverWindow;

class NotesStarter : public QObject {
    Q_OBJECT

   public:
    static constexpr std::chrono::milliseconds kRetryEvery{500};

    explicit NotesStarter(std::function<void()> start);
    void RetryLater();

   signals:
    void Due();

   private slots:
    void Start();

   private:
    std::function<void()> start_;
    QTimer retry_;
};

class App {
   public:
    static constexpr std::chrono::milliseconds kZoomWriteDelay{1000};

    App(QApplication& qapp, const Paths& paths, KeeperLink::Options keeper = {});
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;
    App(App&&) = delete;
    App& operator=(App&&) = delete;

    void Start();
    void OverrideIdleTimeout(std::chrono::seconds timeout);
    void SetBinaries(QList<binaries::File> files);
    bool StopNotes();
    void CloseKeeper();
    bool WaitKeeper();
    struct Ended {
        bool notesStopped = false;
        bool keeperStopped = false;
        bool keeperExitedCleanly = false;
    };
    Ended End();
    void OnWindowClosing();
    struct QuitHooks {
        std::function<void()> started;
        std::function<void()> done;
    };
    void SetQuitHooks(QuitHooks hooks);
    static constexpr std::chrono::seconds kQuitCap{200};
    static constexpr std::chrono::milliseconds kCallHoldWait{200};
    void ShowAsked(const QByteArray& token);

    [[nodiscard]] const Store& state() const { return store_; }
    [[nodiscard]] CoverWindow& window() const { return *window_; }
    [[nodiscard]] QString drawnTheme() const { return drawnTheme_; }
    [[nodiscard]] Dispatcher& dispatcher() const { return *dispatcher_; }
    [[nodiscard]] const IdleTimer& idleTimer() const { return *idle_; }
    [[nodiscard]] const QTimer& callWatchTimer() const { return callWatchTimer_; }
    bool FireRestoreTimeoutForTest();

   private:
    void OnChange(PartSet parts, ViewSet views);
    void StartNotes();
    void FollowSettings();
    void WriteSettings();
    void FollowRestoreTabsSetting();
    void StartNotesAtTheCover();

    void BeginTabsRestore();
    void FollowTabsRestore();
    void StopTabsRestore();
    void FinishTabsRestore(std::uint64_t gen);
    void OnRestoreTimeout();
    void FollowTabsWrite();
    void FollowIdleTimer();
    void FollowSleep();
    void FollowLinkTimer();
    void FollowCallHoldTimer();
    void FollowCallWatchTimer();
    void FollowKeepAwake();
    void FollowAudioRoute();
    void FollowRoute();
    void FollowVolume();
    void FollowLevels();
    void FollowVideo();
    void StartRing();
    void RaiseWindow(const QByteArray& token);
    void FollowRing();
    void FollowQuit();
    void EndQuit(const char* why);
    void FollowHaoma();
    void AfterInput();
    void FollowClipboard();
    void FollowLinks();
    void FollowSelfDestruct();
    void FollowBinaries();
    void StartPartsCheck();

    QApplication& qapp_;
    LocalSettings settings_;
    Store store_;
    std::unique_ptr<Outbox> outbox_;
    std::unique_ptr<Dispatcher> dispatcher_;
    std::unique_ptr<KeeperLink> keeper_;
    std::unique_ptr<HaomaLink> haoma_;
    std::unique_ptr<notes::NotesLink> notes_;
    std::unique_ptr<CoverWindow> window_;
    std::unique_ptr<NotesStarter> starter_;
    std::unique_ptr<IdleTimer> idle_;
    std::unique_ptr<SystemEvents> system_;
    std::unique_ptr<AudioRoute> route_;
    std::uint64_t routeMoves_ = 0;
    std::uint64_t routeVolumes_ = 0;
    QTimer levelsTimer_;
    struct VideoReaders {
        std::map<QString, std::unique_ptr<VideoReader>> running;
        QSet<QString> tried;
    };
    void FollowVideoSide(const QHash<QString, QString>& names, VideoSide side, video::Frames& frames,
                         VideoReaders& readers);
    video::CallFrames videoFrames_;
    VideoReaders peerReaders_;
    VideoReaders ownReaders_;
    std::unique_ptr<RingOut> ringOut_;
    QString ringLogged_;
    const char* ringSkip_ = nullptr;
    std::unique_ptr<PanicKeys> panic_;
    std::unique_ptr<ClipboardOwner> clipboard_;
    std::uint64_t copiesPut_ = 0;
    std::uint64_t clearsRun_ = 0;
    std::uint64_t linksOpened_ = 0;
    std::uint64_t selfDestructsRun_ = 0;
    QList<binaries::File> binaryFiles_;
    std::unique_ptr<QThread> hashThread_;
    std::unique_ptr<QThread> partsThread_;
    bool wasUnlocked_ = false;
    std::chrono::seconds idleOverride_{0};
    bool notesStarted_ = false;
    bool parkedWait_ = false;
    QString drawnTheme_;
    double drawnZoom_ = 0.0;
    QString writtenTheme_;
    double writtenZoom_ = 0.0;
    bool writtenReveal_ = false;
    bool writtenRestoreTabs_ = true;
    int writtenNoteMaxWidth_ = 0;
    QString writtenNoteFont_;
    QTimer zoomWrite_;

    OpenTabs openTabs_;
    QString stateDir_;
    QTimer restoreTimer_;
    QTimer quitTimer_;
    QTimer pairingTimer_;
    QTimer linkTimer_;
    QTimer callHoldTimer_;
    std::uint64_t callHoldSerial_ = 0;
    QTimer callWatchTimer_;
    bool keepAwake_ = false;
    QuitHooks quitHooks_;
    bool quitStarted_ = false;
    bool quitRetried_ = false;
    bool quitDone_ = false;
    QStringList pendingTabKeys_;
    QString pendingActiveKey_;
    std::uint64_t restoreGen_ = 0;
    bool awaitingRestore_ = false;
    bool restoreQueued_ = false;
    bool bannerShown_ = false;
    bool writingAllowed_ = false;
    bool ending_ = false;
    bool notesWereRunning_ = false;
    bool restoreTabsWasOn_ = true;
    QStringList writtenKeys_;
    QString writtenActive_;
    bool everWroteTabs_ = false;
};

}  
