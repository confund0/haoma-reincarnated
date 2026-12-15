
#pragma once

#include <lumos/qt/style_table.hpp>

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeView>
#include <QUrl>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "src/core/store.h"
#include "src/ui/notes/note_banner.h"
#include "src/ui/notes/note_editor.h"
#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/notes/notes_ask.h"
#include "src/ui/notes/notes_tree_model.h"

class QMenu;
class QTimer;
class QToolButton;

namespace haoma::desktop {

class NoteFindBar;
class VersionWindow;
struct VersionText;
struct ChangedText;

namespace theme {
struct Theme;
struct TreeHintLook;
}

class NotesSortModel;

struct MarkPaint {
    std::optional<QColor> fill;
    QColor text;
};

class NotesMarkDelegate : public QStyledItemDelegate {
    Q_OBJECT

   public:
    explicit NotesMarkDelegate(QObject* parent = nullptr);
    void SetTheme(const theme::Theme* theme);
    [[nodiscard]] static std::optional<MarkPaint> PaintFor(NotesMark mark, bool isContainer,
                                                           const theme::Theme& theme);
    [[nodiscard]] QStyleOptionViewItem OptionFor(const QModelIndex& index, QStyle::State state = {}) const;
    void SetHint(const QModelIndex& folder);
    [[nodiscard]] QModelIndex Hint() const { return hint_; }
    [[nodiscard]] theme::TreeHintLook HintLook() const;
    [[nodiscard]] QColor AttentionArrowColor() const;
    [[nodiscard]] QColor BranchBackground() const;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] const theme::Theme& Shown() const;

   protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override;

   private:
    void DrawSaveGlyph(QPainter* painter, const QStyleOptionViewItem& styled, const QRect& textRect, int size) const;

    const theme::Theme* theme_ = nullptr;
    QPersistentModelIndex hint_;
};

class NotesTreeView : public QTreeView {
    Q_OBJECT

   public:
    explicit NotesTreeView(QWidget* parent = nullptr);
    void SetModels(NotesTreeModel* model, NotesSortModel* proxy);
    [[nodiscard]] bool TakesDragFrom(const QObject* source) const { return source == this; }
    [[nodiscard]] DropTarget TargetAt(const QPoint& pos, const QMimeData* mime) const;
    void DropAt(const QPoint& pos, const QMimeData* mime);
    void MoveDrag(QDragMoveEvent* event);
    [[nodiscard]] bool MarksADrop() const { return showDropIndicator() && dropIndicatorPosition() != OnViewport; }
    [[nodiscard]] bool MarksADropOnTheRow() const { return showDropIndicator() && dropIndicatorPosition() == OnItem; }
    void Select(const QModelIndex& index);

   protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override;

   private:
    void KeepCurrentAfterCollapse(const QModelIndex& folder);
    void DrawBranchArrow(QPainter* painter, const QRect& rect, const QModelIndex& index, const QColor& color) const;

    NotesTreeModel* model_ = nullptr;
    NotesSortModel* proxy_ = nullptr;
    QPersistentModelIndex beforePress_;
    quint64 beforePressAt_ = 0;
    bool inDoubleClick_ = false;
    QPersistentModelIndex keptAfterCollapse_;
};

class NotesPane : public QObject {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;
    using SendRequest = std::function<QString(std::string_view name, const QJsonObject& args)>;

    struct Setup {
        const NotesPart* part = nullptr;
        Send send;
        SendRequest request;
        NotesRoots roots;
        NoteEditorFactory makeEditor;
    };

    explicit NotesPane(Setup setup, QObject* parent = nullptr);
    ~NotesPane() override;
    NotesPane(const NotesPane&) = delete;
    NotesPane& operator=(const NotesPane&) = delete;
    NotesPane(NotesPane&&) = delete;
    NotesPane& operator=(NotesPane&&) = delete;

    void Follow();
    void TakeOpened(const QJsonObject& note);
    void TakeSaved(const QJsonObject& saved);
    void TakeRefused(const QJsonObject& refused);
    void TakeReloadRefused(const QJsonObject& refused);
    void TakeDraft(const QJsonObject& draft);
    void TakeRead(const QJsonObject& read);
    void TakeSearchReply(const QJsonObject& search);
    void TakeAttached(const QJsonObject& attached);
    void TakeFoundAttachment(const QJsonObject& found);
    void Attach(LumosNoteEditor* editor, const QStringList& files, AttachMode mode);
    [[nodiscard]] bool CanAttach(const NoteEditor* editor) const;
    void TakeRestored(const QJsonObject& restored);
    void NewNoteAtRoot();
    void NewFolderAtRoot();
    void TrashCurrent();
    void SaveActive();
    void DiscardChanges(const QString& key);
    void DiscardChangesActive();
    bool SaveChangedAsShown(const QString& key);
    [[nodiscard]] bool CanSaveChanged(const QString& key) const;
    void CloseActiveTab();
    void ReopenClosedTab();
    [[nodiscard]] bool HasClosedTab() const { return !closedTabs_.isEmpty(); }
    [[nodiscard]] QList<QString> AllModified() const;
    void SendAllDrafts();
    void CloseAllVersionWindows();
    void CloseFreshUnchangedNotes();
    [[nodiscard]] bool Running() const { return part_->running; }
    [[nodiscard]] bool CanTrashCurrent() const;
    [[nodiscard]] bool CanSaveActive() const;
    [[nodiscard]] bool CanSave(const QString& key) const;
    [[nodiscard]] bool CanDiscardChanges(const QString& key) const;
    [[nodiscard]] bool CanDiscardChangesActive() const;
    [[nodiscard]] bool CanShowChanges(const QString& key) const;
    void ShowChanges(const QString& key);
    void SendSearch(const QString& query);
    void ClearSearch();
    void ShowNoMatches();
    void SetTheme(const theme::Theme& theme);
    void SetMaxTextWidth(int chars);
    void SetNoteFont(const QString& family);
    void ShowTabBy(int step);
    void SetAsk(std::unique_ptr<NotesAsk> ask);
    using Opener = std::function<bool(const QUrl& url)>;
    void SetOpener(Opener opener) { opener_ = std::move(opener); }
    void OpenAttachment(LumosNoteEditor* editor, const QString& url, bool image);
    void OpenWebLink(LumosNoteEditor* editor, const QString& url);
    [[nodiscard]] std::unique_ptr<QMenu> MenuAt(const QModelIndex& proxyIndex);

    [[nodiscard]] NotesTreeView* Tree() const { return tree_; }
    [[nodiscard]] QTabWidget* Tabs() const { return tabs_; }
    [[nodiscard]] NotesTreeModel* Model() const { return model_; }
    [[nodiscard]] NotesSortModel* Proxy() const { return proxy_; }
    [[nodiscard]] NotesMarkDelegate* Delegate() const { return delegate_; }
    [[nodiscard]] NoteEditor* PageOf(const QString& key) const { return pages_.value(key).editor; }
    [[nodiscard]] NoteEditor* ShownEditor() const;
    [[nodiscard]] NoteFindBar* ShownFindBar() const { return pages_.value(KeyOfTab(tabs_->currentIndex())).find; }
    [[nodiscard]] NoteFindBar* FindBarOf(const QString& key) const { return pages_.value(key).find; }
    [[nodiscard]] QString LineOf(const QString& key) const;
    [[nodiscard]] bool Modified(const QString& key) const;
    [[nodiscard]] QString KeyOfTab(int index) const;
    [[nodiscard]] QModelIndex HintRow() const { return delegate_->Hint(); }
    [[nodiscard]] std::unique_ptr<QMenu> TabMenuAt(const QString& key);
    [[nodiscard]] QLabel* FlashOf(const QString& key) const;
    static constexpr std::chrono::milliseconds kFlash{2000};
    static constexpr int kClosedTabsCap = 10;
    static constexpr std::chrono::milliseconds kDraftDelay{3000};
    void SetDraftDelayForTest(std::chrono::milliseconds delay) { draftInterval_ = delay; }
    [[nodiscard]] int DraftTimerIdForTest(const QString& key) const;
    [[nodiscard]] int DraftTimerStartsForTest() const { return draftTimerStarts_; }
    [[nodiscard]] bool FireDraftTimerForTest(const QString& key);
    void SetRevealOpenNote(bool on);
    void UpdateHint();

   signals:
    void Changed();
    void RetryDue();
    void OpenedArrived(QJsonObject note);
    void SavedArrived(QJsonObject saved);
    void RefusedArrived(QJsonObject refused);
    void ReloadRefusedArrived(QJsonObject refused);
    void DraftArrived(QJsonObject draft);
    void ReadArrived(QJsonObject read);
    void SearchReplyArrived(QJsonObject search);
    void RestoredArrived(QJsonObject restored);
    void AttachedArrived(QJsonObject attached);
    void FoundAttachmentArrived(QJsonObject found);
    void AttachAsked(LumosNoteEditor* editor, AttachMode mode);
    void TrashDropDue();

   private slots:
    void RetryNewNotes();
    void HandleOpened(QJsonObject note);
    void HandleCheck(const QJsonObject& note, const QString& key, NoteEditor* editor);
    void HandleSaved(QJsonObject saved);
    void HandleRefused(QJsonObject refused);
    void HandleReloadRefused(QJsonObject refused);
    void HandleDraft(QJsonObject draft);
    void HandleRead(QJsonObject read);
    void HandleSearchReply(QJsonObject search);
    void HandleRestoreReply(QJsonObject restored);
    void HandleAttached(QJsonObject attached);
    void HandleFoundAttachment(QJsonObject found);
    void RunTrashDrop();

   private:
    struct Snapshot {
        QString key;
        QString id;
        NoteKind kind = NoteKind::Note;
        bool gone = false;
    };
    struct AskedNote {
        QString folder;
        bool retried = false;
    };
    struct NotePage {
        QWidget* container = nullptr;
        NoteBanner* banner = nullptr;
        NoteEditor* editor = nullptr;
        NoteFindBar* find = nullptr;
    };
    struct NoteSave {
        QString hash;
        QString diskText;
        QString diskHash;
        QString diskModified;
        QString saveId;            
        QString saveHash;
        QString saveText;
        std::uint64_t saveRevision = 0;  
        QString saveKeyAtSend;     
        bool saveAgain = false;
        bool writeBack = false;
        bool writeBackRefused = false;
        bool restorePending = false;
        QString restoreSaveHash;
        bool restoreRefused = false;
        QString refusedCode;       
        QString draftId;
        QTimer* draftTimer = nullptr;
        bool draftHeld = false;
        bool broughtBack = false;
        QString draftText;
        QString draftHash;
        bool liveDraft = false;
        QDateTime lastChange;
        QString draftSentence;
        bool draftHidden = false;
        bool draftDiscarded = false;
        bool draftCameBack = false;
        bool wasModified = false;
        bool draftRefusedShown = false;
        std::uint64_t seenDiskChanges = 0;
        bool checkOut = false;
        bool checkDue = false;
        bool checkRefusedShown = false;
        QString seenHash;
        QString seenModified;
        bool changedUp = false;
        QString seenText;
        bool seenReadOnly = false;
        QString seenReason;
        QString originalText;
        QString originalModified;
        bool originalKnown = false;
        bool changedHidden = false;
        std::uint64_t changedRaise = 0;
        bool reloadDue = false;
    };
    struct VersionWindowEntry {
        QPointer<NoteEditor> editor;
        NoteBanner::Kind kind = NoteBanner::Kind::Draft;
        QString text;
        QString editorText;
        QString originalText;
        QPointer<VersionWindow> window;
    };

    [[nodiscard]] bool Shown(const QModelIndex& proxyIndex) const;
    void Reveal(const QModelIndex& proxyIndex);
    void SelectActive(const QModelIndex& proxyIndex);
    void FollowMovesInTabs(const QList<NoteMove>& moved);
    void SyncTabs();
    void DropPage(const QString& key);
    [[nodiscard]] QTabBar::ButtonPosition FlashSide() const;
    void Flash(const QString& key);
    void EndFlash(QWidget* container);
    void BuildTabCorner();
    void PushClosedTab(const QString& key);
    void BlinkUndoButton();
    void EndUndoBlink();
    void Duplicate(const Snapshot& item);
    void Copy(const QString& key);
    void WatchNewNotes();
    void NewNote(const QString& folder, bool retried);
    void AskNewFolder(const Snapshot& folder);
    bool Act(const Snapshot& item, std::string_view action, const QJsonObject& args);
    [[nodiscard]] bool SameItem(const Snapshot& item) const;
    [[nodiscard]] Snapshot SnapshotOf(const QModelIndex& source) const;
    [[nodiscard]] Snapshot RootSnapshot() const;
    [[nodiscard]] QString LabelOf(const QString& key) const;
    void AddSortMenu(QMenu& menu, const Snapshot& folder);
    void AddFolderMenu(QMenu& menu, const Snapshot& folder);
    void Clicked(const QModelIndex& proxyIndex);
    void Dropped(const DropTarget& target, const DragItem& item);
    bool SendSave(const QString& key, const std::optional<QString>& hash = std::nullopt);
    void ShowLine(const QString& key, NoteBanner::Kind kind, QStringView text);
    void ClearLine(const QString& key, NoteBanner::Kind kind);
    void UpdateTabTitle(const QString& key);
    void UpdateTabTitle(const QString& key, bool modified);
    [[nodiscard]] static QString SaveRefusedSentence(const QString& code);
    [[nodiscard]] static QString ReadOnlySentence(const QString& reason);
    [[nodiscard]] static QString DraftRefusedSentence(const QString& code);
    void SendCloseNote(const QString& key);
    [[nodiscard]] QString KeyOfEditor(const NoteEditor* editor) const;
    [[nodiscard]] QList<QString> ModifiedUnder(const QString& key) const;
    [[nodiscard]] bool IsGoneNote(const QString& key) const;
    [[nodiscard]] bool IsTrashedOpenNote(const QString& key) const;
    void WriteBackGoneUnder(const QString& key);
    void WriteBackGoneNote(const QString& key);
    bool SendWriteBack(const QString& key);
    void QueueWriteBackDraft(const QString& key);
    void QueueWriteBack(const QString& key);
    [[nodiscard]] QJsonArray FolderChainOf(const QString& key) const;
    void SyncGoneLines();
    [[nodiscard]] static QString WriteBackRefusedSentence(const QString& code);
    void SyncTrashedLines();
    bool SendRestore(const QString& key);
    [[nodiscard]] static QString RestoreRefusedSentence(const QString& code);
    [[nodiscard]] static QString AttachRefusedSentence(const QString& code);
    [[nodiscard]] static QString OpenRefusedSentence(const QString& code);
    void SendDraft(const QString& key);
    void SendDrafts(const QList<QString>& keys);
    void SendRead(const QString& key, NoteEditor* editor, bool resent);
    void SendCopyRead(const QString& key);
    void TrashItem(const Snapshot& item);
    void CloseTabByKey(const QString& key);
    void SendReloadNote(const QString& key);
    void SendCheck(const QString& key);
    void SendDueCheck(const QString& key);
    void CheckDiskChanges();
    void OnDiskChange(const QString& key);
    void StartDraftTimer(const QString& key);
    void StopDraftTimer(const QString& key);
    void MaybeStartDraftTimer(const QString& key);
    void MaybeStartDraftTimer(const QString& key, bool modified);
    void OnDraftTimerFired(QTimer* timer);
    [[nodiscard]] QString KeyOfDraftTimer(const QTimer* timer) const;
    void NoteModifiedMayHaveChanged(const QString& key);
    void NoteModifiedMayHaveChanged(const QString& key, bool modified);
    void OnTabActivated(const QString& key);
    void CheckActivation();
    [[nodiscard]] static QString DraftBroughtBackSentence(const QString& timeWord);
    [[nodiscard]] static QString ChangedSentence(const QString& timeWord);
    void RaiseChanged(const QString& key, const QJsonObject& reply, bool originalKnown);
    void EndChanged(const QString& key);
    struct UseChoice {
        QString text;
        QString externalHash;
        bool external = false;
        bool original = false;
    };
    void UseChanged(NoteEditor* editor, const UseChoice& choice);
    void DisableStaleUse(const QString& key);
    void DiscardDraftBanner(const QString& key);
    void HideDraftBanner(const QString& key);
    void ShowDraftBanner(const QString& key);
    void SaveAsShown(const QString& key);
    void ShowVersionWindow(NoteEditor* editor, NoteBanner::Kind kind, const VersionText& shown);
    void ShowChangedWindow(NoteEditor* editor, const ChangedText& changed);
    void CloseVersionWindows(const NoteEditor* editor, std::optional<NoteBanner::Kind> only = std::nullopt);

    const NotesPart* part_;
    Send send_;
    SendRequest request_;
    NotesRoots roots_;
    NoteEditorFactory makeEditor_;
    std::unique_ptr<NotesAsk> ask_;
    NotesTreeView* tree_;
    QTabWidget* tabs_;
    NotesTreeModel* model_;
    NotesSortModel* proxy_;
    NotesMarkDelegate* delegate_;
    QPointer<NotesTreeView> treeGuard_;
    QPointer<QTabWidget> tabsGuard_;
    QHash<QString, NotePage> pages_;
    QHash<QString, NoteSave> saves_;
    std::vector<VersionWindowEntry> versionWindows_;
    QList<QPointer<NoteEditor>> showChangesDue_;
    QList<Snapshot> pendingTrashDrops_;
    std::uint64_t tabsRev_ = 0;
    std::uint64_t refusedSeen_ = 0;
    std::chrono::milliseconds draftInterval_ = kDraftDelay;
    int draftTimerStarts_ = 0;
    QString activeSeen_;
    QSet<QString> madeHere_;
    QString activeShown_;
    bool revealDue_ = false;
    bool selectDue_ = false;
    bool revealOpenNote_ = false;
    int noteMaxWidth_ = 0;
    QString noteFont_;
    lumos::qt::StyleTable lumosStyle_;
    QColor listMarkColour_;
    QHash<QWidget*, QPointer<QLabel>> flashes_;
    QPointer<QWidget> shownPage_;
    QToolButton* newTabButton_ = nullptr;
    QToolButton* undoCloseButton_ = nullptr;
    QTimer* undoBlinkTimer_ = nullptr;
    QList<QString> closedTabs_;
    QHash<QString, AskedNote> newNotes_;
    QList<QString> retryFolders_;
    struct PendingArrival {
        QJsonObject note;
        QPointer<NoteEditor> editor;
        std::uint64_t diskChanges = 0;
    };
    QList<PendingArrival> pendingOpened_;
    QList<PendingArrival> pendingReloadRefused_;
    struct PendingRead {
        QPointer<NoteEditor> editor;
        QString keyAtSend;
        bool resent = false;
        std::uint64_t raise = 0;
    };
    QHash<QString, PendingRead> pendingReads_;
    QHash<QString, QString> pendingCopyReads_;
    struct PendingAttach {
        QPointer<LumosNoteEditor> editor;
        std::uint64_t batch = 0;
    };
    QHash<QString, PendingAttach> pendingAttaches_;
    std::uint64_t attachBatches_ = 0;
    QSet<std::uint64_t> insertedBatches_;
    QHash<QString, QPointer<LumosNoteEditor>> pendingOpenings_;
    Opener opener_;
    QString pendingSearchId_;
    QString searchQuery_;
};

}  
