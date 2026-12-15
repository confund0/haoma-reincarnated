
#pragma once

#include <QFontDialog>
#include <QJsonObject>
#include <QMainWindow>
#include <QPointer>

#include <chrono>
#include <functional>
#include <string_view>

#include "src/core/secret_text.h"
#include "src/core/store.h"
#include "src/core/video_frame.h"
#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/notes/notes_tree_model.h"

class QAction;
class QActionGroup;
class QCloseEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QShortcut;
class QStackedWidget;
class QTimer;
class QToolBar;

namespace haoma::desktop {

class ArmedSearch;
struct AudioPeaks;
class FormatActions;
class MessengerPage;
class NotesPane;
class PassphrasePage;

class CoverWindow : public QMainWindow {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;
    using SendRequest = std::function<QString(std::string_view name, const QJsonObject& args)>;
    using OnClosing = std::function<void()>;
    struct LockSends {
        std::function<void(std::string_view event)> system;
        std::function<QString(std::string_view verb, const SecretText& secret)> secret;
        std::function<QString(std::string_view verb, const SecretText& current, const SecretText& next)> change;
        std::function<QString(std::string_view verb, const QJsonObject& args)> keeper;
        std::function<QString(const SecretText& pin)> wipePin;
        std::function<QString(const SecretText& pin)> consentPin;
    };

    CoverWindow(const Store* store, Send send, SendRequest sendRequest, NotesRoots roots,
                OnClosing onClosing = {}, LockSends lock = {}, QWidget* parent = nullptr);

    void Refresh();
    void FollowNotes();
    void FollowLock();
    void Quit();
    void Raise();
    void FollowChats();
    void ShowPeaks(const AudioPeaks& peaks);
    void SetVideoFrames(const video::CallFrames* frames);
    void FollowDrafts();
    void FollowLinks();
    void FollowTimeline();
    void FollowStatus();
    void FollowLinkedDevices();
    void FollowFiles();
    void FollowInvites();
    void FollowSelf();
    void FollowErase();
    [[nodiscard]] QString DestroyNoticeText() const;
    void TakeOpened(const QJsonObject& note);
    void TakeSaved(const QJsonObject& saved);
    void TakeRefused(const QJsonObject& refused);
    void TakeReloadRefused(const QJsonObject& refused);
    void TakeDraft(const QJsonObject& draft);
    void TakeRead(const QJsonObject& read);
    void TakeRestored(const QJsonObject& restored);
    void TakeSearchReply(const QJsonObject& search);
    void TakeAttached(const QJsonObject& attached);
    void TakeFoundAttachment(const QJsonObject& found);

    using AskFiles = std::function<QStringList(QWidget* parent, AttachMode mode, const QString& folder)>;
    void SetAskFiles(AskFiles ask) { askFiles_ = std::move(ask); }

    [[nodiscard]] static double ZoomIn(double zoom);
    [[nodiscard]] static double ZoomOut(double zoom);
    static constexpr double kZoomStep = 0.1;
    static constexpr std::chrono::milliseconds kSearchDebounce{250};

    [[nodiscard]] QActionGroup* ThemeGroup() const { return themeGroup_; }
    [[nodiscard]] QActionGroup* NoteWidthGroup() const { return noteWidthGroup_; }
    [[nodiscard]] QAction* ZoomInAction() const { return zoomIn_; }
    [[nodiscard]] QAction* ZoomOutAction() const { return zoomOut_; }
    [[nodiscard]] QAction* ResetZoomAction() const { return resetZoom_; }
    [[nodiscard]] QAction* NoteFontAction() const { return noteFont_; }
    [[nodiscard]] QAction* DefaultNoteFontAction() const { return defaultNoteFont_; }
    [[nodiscard]] QFontDialog* NoteFontDialog() const { return fontDialog_; }
    [[nodiscard]] QAction* NextTabAction() const { return nextTab_; }
    [[nodiscard]] QAction* PreviousTabAction() const { return previousTab_; }
    [[nodiscard]] QAction* NewNoteAction() const { return newNote_; }
    [[nodiscard]] QAction* NewFolderAction() const { return newFolder_; }
    [[nodiscard]] QAction* TrashAction() const { return trash_; }
    [[nodiscard]] QAction* SaveAction() const { return save_; }
    [[nodiscard]] QAction* DiscardChangesAction() const { return discardChanges_; }
    [[nodiscard]] QAction* RevealOpenNoteAction() const { return revealOpenNote_; }
    [[nodiscard]] QAction* RestoreTabsAction() const { return restoreTabs_; }
    [[nodiscard]] QAction* FindAction() const { return find_; }
    [[nodiscard]] QAction* FindNextAction() const { return findNext_; }
    [[nodiscard]] QAction* FindPreviousAction() const { return findPrevious_; }
    [[nodiscard]] QAction* ReplaceAction() const { return replace_; }
    [[nodiscard]] QAction* PictureAction() const { return picture_; }
    [[nodiscard]] QAction* AttachFileAction() const { return attachFile_; }
    [[nodiscard]] NotesPane& Notes() const { return *notes_; }
    [[nodiscard]] FormatActions& Formats() const { return *formats_; }
    [[nodiscard]] QToolBar* FormatBar() const { return formatBar_; }
    void FireSearchTimerForTest();

    void SetAwaitingRestore(bool waiting);
    void SetStorageSlow(bool slow);

   protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void FollowWindowShown();
    void SendWindowShown();
    bool windowShownQueued_ = false;
    void FollowActive();
    void BuildMenus();
    void BuildLayout();
    void ShowPage(QWidget* page);
    void ToFocused(const char* slot);
    void FollowNotesActions();
    void FollowShownEditor();
    void FinishClosing();
    void FollowShown();
    void OpenNoteFontDialog();
    void SetInputEnabled(bool enabled);
    void ShowMessenger();
    void DropMessenger();
    void FireSearch();
    void SubmitPin(const SecretText& pin);
    void AskAndAttach(LumosNoteEditor* editor, AttachMode mode);
    [[nodiscard]] static QStringList DialogFiles(QWidget* parent, AttachMode mode, const QString& folder);

    const Store* store_;
    const video::CallFrames* videoFrames_ = nullptr;
    Send send_;
    SendRequest sendRequest_;
    NotesPane* notes_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    QWidget* coverPage_ = nullptr;
    PassphrasePage* passphrase_ = nullptr;
    MessengerPage* messenger_ = nullptr;
    QLabel* destroyNotice_ = nullptr;
    QTimer* destroyTimer_ = nullptr;
    bool destroyNoticed_ = false;
    QList<QMenu*> coverMenus_;
    FormatActions* formats_ = nullptr;
    QToolBar* formatBar_ = nullptr;
    QActionGroup* themeGroup_ = nullptr;
    QActionGroup* noteWidthGroup_ = nullptr;
    QAction* zoomIn_ = nullptr;
    QAction* zoomOut_ = nullptr;
    QAction* resetZoom_ = nullptr;
    QAction* noteFont_ = nullptr;
    QShortcut* armShortcut_ = nullptr;
    QAction* defaultNoteFont_ = nullptr;
    QPointer<QFontDialog> fontDialog_;
    int wheelDelta_ = 0;
    static constexpr int kWheelNotch = 120;
    QAction* nextTab_ = nullptr;
    QAction* previousTab_ = nullptr;
    QAction* newNote_ = nullptr;
    QAction* reopenClosedTab_ = nullptr;
    QAction* newFolder_ = nullptr;
    QAction* trash_ = nullptr;
    QAction* save_ = nullptr;
    QAction* discardChanges_ = nullptr;
    QAction* revealOpenNote_ = nullptr;
    QAction* restoreTabs_ = nullptr;
    QAction* find_ = nullptr;
    QAction* findNext_ = nullptr;
    QAction* findPrevious_ = nullptr;
    QAction* replace_ = nullptr;
    QAction* picture_ = nullptr;
    QAction* attachFile_ = nullptr;
    AskFiles askFiles_ = &CoverWindow::DialogFiles;
    QString attachFolder_;
    QLineEdit* search_ = nullptr;
    QTimer* searchTimer_ = nullptr;
    ArmedSearch* armed_ = nullptr;
    LockSends lock_;
    bool missShown_ = false;
    QLabel* empty_ = nullptr;
    QLabel* storageBanner_ = nullptr;
    OnClosing onClosing_;
};

}  
