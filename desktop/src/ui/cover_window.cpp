
#include "src/ui/cover_window.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontDialog>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QShortcut>
#include <QShowEvent>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/screens.h"
#include "src/core/wipe.h"
#include "src/ui/armed_search.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/security_dialogs.h"
#include "src/ui/notes/format_actions.h"
#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/notes/note_find_bar.h"
#include "src/ui/notes/notes_pane.h"
#include "src/ui/notes/notes_sort_model.h"
#include "src/ui/passphrase_page.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcCover, "haoma.notes.cover")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

double RoundZoom(double zoom) {
    constexpr double kTenths = 10.0;
    return std::clamp(std::round(zoom * kTenths) / kTenths, SettingsPart::kMinZoom, SettingsPart::kMaxZoom);
}

constexpr int kSideWidth = 240;
constexpr int kNoteWidth = 560;
constexpr int kSearchMargin = 8;

}  

CoverWindow::CoverWindow(const Store* store, Send send, SendRequest sendRequest, NotesRoots roots,
                          OnClosing onClosing, LockSends lock, QWidget* parent)
    : QMainWindow(parent),
      store_(store),
      send_(std::move(send)),
      sendRequest_(std::move(sendRequest)),
      lock_(std::move(lock)),
      onClosing_(std::move(onClosing)) {
    setWindowTitle(QStringLiteral("Notes"));
    notes_ = new NotesPane({&store_->coverNotes, send_, sendRequest_, std::move(roots), LumosNoteEditorFactory()}, this);
    BuildMenus();
    BuildLayout();
    QCoreApplication::instance()->installEventFilter(this);
    connect(notes_, &NotesPane::Changed, this, &CoverWindow::FollowNotesActions);
    connect(notes_, &NotesPane::Changed, this, &CoverWindow::FollowShownEditor);
    connect(notes_->Tabs(), &QTabWidget::currentChanged, this, &CoverWindow::FollowShownEditor);
    connect(notes_, &NotesPane::AttachAsked, this, &CoverWindow::AskAndAttach);
    Refresh();
    FollowNotesActions();
    FollowShownEditor();
}

void CoverWindow::FollowShownEditor() {
    formats_->SetEditor(qobject_cast<LumosNoteEditor*>(notes_->ShownEditor()));
    const bool attachable = notes_->CanAttach(notes_->ShownEditor());
    picture_->setEnabled(attachable);
    attachFile_->setEnabled(attachable);
    const bool findable = notes_->ShownFindBar() != nullptr;
    for (QAction* action : {find_, findNext_, findPrevious_, replace_}) {
        action->setEnabled(findable);
    }
}

void CoverWindow::FollowNotes() { notes_->Follow(); }

void CoverWindow::FollowLock() {
    if (destroyNotice_ != nullptr && destroyNotice_->isVisible() && !store_->lock.windowShown) {
        destroyTimer_->stop();
        destroyNotice_->hide();
        qCDebug(lcCover) << "destroy notice taken down by a lock";
    }
    const QKeySequence armKeys = ArmKeys(store_->lock.armKeys);
    if (armShortcut_->key() != armKeys) {
        armShortcut_->setKey(armKeys);
        qCDebug(lcCover) << "Advanced search keys follow the keeper's; set" << !store_->lock.armKeys.isEmpty();
    }
    const screens::Screen screen = store_->lock.screen;
    const bool armedScreen = screen == screens::Screen::Armed;
    if (armedScreen && !armed_->Armed()) {
        notes_->SendAllDrafts();
        armed_->Arm(theme::Color(theme::FindTheme(store_->settings.theme), theme::Role::CArmed));
    } else if (!armedScreen && armed_->Armed()) {
        armed_->Disarm();
    }
    if (screens::OnPassphrase(screen)) {
        ShowPage(passphrase_);
    } else if (screen == screens::Screen::Messenger) {
        ShowMessenger();
    } else {
        ShowPage(coverPage_);
    }
    if (screen != screens::Screen::Messenger) {
        DropMessenger();
    }
    passphrase_->Follow();
    FollowShown();
}

void CoverWindow::SubmitPin(const SecretText& pin) {
    if (pin.IsEmpty()) {
        qCDebug(lcCover) << "armed field: Enter with no PIN; disarmed";
        if (lock_.system) {
            lock_.system(system_events::kArmTimeout);
        }
    } else {
        send_(person_actions::kSubmitUnlockPin, {});
        if (lock_.secret) {
            lock_.secret(keeper::kCheckPin, pin);
        }
    }
    search_->clear();
    notes_->ShowNoMatches();
    missShown_ = true;
}

void CoverWindow::TakeOpened(const QJsonObject& note) { notes_->TakeOpened(note); }
void CoverWindow::TakeSaved(const QJsonObject& saved) { notes_->TakeSaved(saved); }
void CoverWindow::TakeRefused(const QJsonObject& refused) { notes_->TakeRefused(refused); }
void CoverWindow::TakeReloadRefused(const QJsonObject& refused) { notes_->TakeReloadRefused(refused); }
void CoverWindow::TakeDraft(const QJsonObject& draft) { notes_->TakeDraft(draft); }
void CoverWindow::TakeRead(const QJsonObject& read) { notes_->TakeRead(read); }
void CoverWindow::TakeRestored(const QJsonObject& restored) { notes_->TakeRestored(restored); }
void CoverWindow::TakeSearchReply(const QJsonObject& search) { notes_->TakeSearchReply(search); }
void CoverWindow::TakeAttached(const QJsonObject& attached) { notes_->TakeAttached(attached); }
void CoverWindow::TakeFoundAttachment(const QJsonObject& found) { notes_->TakeFoundAttachment(found); }

void CoverWindow::AskAndAttach(LumosNoteEditor* editor, AttachMode mode) {
    if (!notes_->CanAttach(editor)) {
        qCDebug(lcCover) << "attach: the note shown takes no file; no dialog";
        return;
    }
    const QPointer<LumosNoteEditor> target = editor;
    const QStringList files = askFiles_(this, mode, attachFolder_);
    if (files.isEmpty()) {
        return;
    }
    attachFolder_ = QFileInfo(files.constLast()).absolutePath();
    notes_->Attach(target.data(), files, mode);
}

QStringList CoverWindow::DialogFiles(QWidget* parent, AttachMode mode, const QString& folder) {
    if (mode == AttachMode::Picture) {
        return QFileDialog::getOpenFileNames(
            parent, QStringLiteral("Picture"), folder,
            QStringLiteral("Images (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.tif *.tiff *.svg *.heic *.avif)"));
    }
    return QFileDialog::getOpenFileNames(parent, QStringLiteral("Attach file"), folder);
}

void CoverWindow::FireSearch() { notes_->SendSearch(search_->text()); }

void CoverWindow::FireSearchTimerForTest() {
    searchTimer_->stop();
    FireSearch();
}

void CoverWindow::FollowNotesActions() {
    if (!notes_->Running() && !search_->text().isEmpty()) {
        search_->clear();
    }
    if (!notes_->Running()) {
        missShown_ = false;
    }
    newNote_->setEnabled(notes_->Running());
    reopenClosedTab_->setEnabled(notes_->Running() && notes_->HasClosedTab());
    newFolder_->setEnabled(notes_->Running());
    trash_->setEnabled(notes_->Running() && notes_->CanTrashCurrent());
    save_->setEnabled(notes_->Running() && notes_->CanSaveActive());
    discardChanges_->setEnabled(notes_->Running() && notes_->CanDiscardChangesActive());
    const bool none = notes_->Proxy()->rowCount() == 0;
    empty_->setText(notes_->Proxy()->IsSearching() ? QStringLiteral("No matches") : QStringLiteral("No notes"));
    empty_->setVisible(none);
    notes_->Tree()->setVisible(!none);
}

double CoverWindow::ZoomIn(double zoom) { return RoundZoom(zoom + kZoomStep); }

double CoverWindow::ZoomOut(double zoom) { return RoundZoom(zoom - kZoomStep); }

void CoverWindow::ToFocused(const char* slot) {
    QWidget* focused = QApplication::focusWidget();
    if (focused != nullptr) {
        QMetaObject::invokeMethod(focused, slot);
    }
}

void CoverWindow::BuildMenus() {
    QMenu* file = menuBar()->addMenu(QStringLiteral("&File"));
    newNote_ = file->addAction(QStringLiteral("&New note"));
    newNote_->setShortcuts({QKeySequence::New, QKeySequence(Qt::CTRL | Qt::Key_T)});
    connect(newNote_, &QAction::triggered, notes_, &NotesPane::NewNoteAtRoot);
    reopenClosedTab_ = file->addAction(QStringLiteral("Reopen &closed tab"));
    reopenClosedTab_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T));
    connect(reopenClosedTab_, &QAction::triggered, notes_, &NotesPane::ReopenClosedTab);
    newFolder_ = file->addAction(QStringLiteral("New &folder"));
    connect(newFolder_, &QAction::triggered, notes_, &NotesPane::NewFolderAtRoot);
    trash_ = file->addAction(QStringLiteral("Move to &trash"));
    connect(trash_, &QAction::triggered, notes_, &NotesPane::TrashCurrent);
    save_ = file->addAction(QStringLiteral("&Save"));
    save_->setShortcut(QKeySequence::Save);
    connect(save_, &QAction::triggered, notes_, &NotesPane::SaveActive);
    discardChanges_ = file->addAction(QStringLiteral("&Discard changes"));
    connect(discardChanges_, &QAction::triggered, notes_, &NotesPane::DiscardChangesActive);
    file->addSeparator();
    QAction* close = file->addAction(QStringLiteral("&Close"));
    close->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    connect(close, &QAction::triggered, notes_, &NotesPane::CloseActiveTab);
    file->addSeparator();
    QAction* closeWindow = file->addAction(QStringLiteral("Close &window"));
    closeWindow->setShortcut(QKeySequence(Qt::ALT | Qt::Key_F4));
    connect(closeWindow, &QAction::triggered, this, &QWidget::close);
    QAction* quit = file->addAction(QStringLiteral("&Quit"));
    quit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
    connect(quit, &QAction::triggered, this, &CoverWindow::Quit);

    QMenu* edit = menuBar()->addMenu(QStringLiteral("&Edit"));
    const auto addEdit = [this, edit](const QString& text, const QList<QKeySequence>& keys, const char* slot) {
        QAction* action = edit->addAction(text);
        action->setShortcuts(keys);
        connect(action, &QAction::triggered, this, [this, slot] { ToFocused(slot); });
    };
    addEdit(QStringLiteral("&Undo"), {QKeySequence::Undo}, "undo");
    QList<QKeySequence> redoKeys = QKeySequence::keyBindings(QKeySequence::Redo);
    if (!redoKeys.contains(QKeySequence(Qt::CTRL | Qt::Key_Y))) {
        redoKeys.append(QKeySequence(Qt::CTRL | Qt::Key_Y));
    }
    addEdit(QStringLiteral("&Redo"), redoKeys, "redo");
    edit->addSeparator();
    addEdit(QStringLiteral("Cu&t"), {QKeySequence::Cut}, "cut");
    addEdit(QStringLiteral("&Copy"), {QKeySequence::Copy}, "copy");
    addEdit(QStringLiteral("&Paste"), {QKeySequence::Paste}, "paste");
    edit->addSeparator();
    const auto addFind = [this, edit](const QString& text, const QKeySequence& key, auto run) {
        QAction* action = edit->addAction(text);
        action->setShortcut(key);
        connect(action, &QAction::triggered, this, [this, run] {
            if (NoteFindBar* bar = notes_->ShownFindBar(); bar != nullptr) {
                run(bar);
            }
        });
        return action;
    };
    find_ = addFind(QStringLiteral("&Find"), QKeySequence::Find, [](NoteFindBar* bar) { bar->OpenFind(); });
    findNext_ =
        addFind(QStringLiteral("Find &next"), QKeySequence(Qt::Key_F3), [](NoteFindBar* bar) { bar->FindNext(true); });
    findPrevious_ = addFind(QStringLiteral("Find pre&vious"), QKeySequence(Qt::SHIFT | Qt::Key_F3),
                            [](NoteFindBar* bar) { bar->FindNext(false); });
    replace_ = addFind(QStringLiteral("R&eplace"), QKeySequence(Qt::CTRL | Qt::Key_H),
                       [](NoteFindBar* bar) { bar->OpenReplace(); });
    edit->addSeparator();
    QAction* searchAll = edit->addAction(QStringLiteral("&Search all notes"));
    searchAll->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
    connect(searchAll, &QAction::triggered, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });
    QAction* advanced = edit->addAction(QStringLiteral("&Advanced search"));
    const auto arm = [this] {
        if (lock_.system) {
            lock_.system(system_events::kArmKeys);
        }
    };
    connect(advanced, &QAction::triggered, this, arm);
    armShortcut_ = new QShortcut(ArmKeys(store_->lock.armKeys), this);
    armShortcut_->setObjectName(QStringLiteral("coverArmKeys"));
    connect(armShortcut_, &QShortcut::activated, this, arm);

    QMenu* view = menuBar()->addMenu(QStringLiteral("&View"));
    QMenu* themes = view->addMenu(QStringLiteral("&Theme"));
    themeGroup_ = new QActionGroup(this);
    themeGroup_->setExclusive(true);
    for (const theme::Theme& item : theme::Themes()) {
        QAction* action = themes->addAction(ToQString(item.name));
        action->setCheckable(true);
        action->setData(ToQString(item.id));
        themeGroup_->addAction(action);
        connect(action, &QAction::triggered, this, [this, id = ToQString(item.id)] {
            send_(person_actions::kChooseTheme, {{QStringLiteral("theme"), id}});
        });
    }
    QMenu* widths = view->addMenu(QStringLiteral("Note &width"));
    noteWidthGroup_ = new QActionGroup(this);
    noteWidthGroup_->setExclusive(true);
    for (const int chars : SettingsPart::kNoteWidths) {
        QAction* action = widths->addAction(chars == 0 ? QStringLiteral("Full") : QString::number(chars));
        action->setCheckable(true);
        action->setData(chars);
        noteWidthGroup_->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, chars] { send_(person_actions::kChangeNoteWidth, {{QStringLiteral("width"), chars}}); });
    }
    noteFont_ = view->addAction(QStringLiteral("Note &font..."));
    connect(noteFont_, &QAction::triggered, this, &CoverWindow::OpenNoteFontDialog);
    defaultNoteFont_ = view->addAction(QStringLiteral("Use &default note font"));
    connect(defaultNoteFont_, &QAction::triggered, this,
            [this] { send_(person_actions::kChangeNoteFont, {{QStringLiteral("font"), QString()}}); });
    view->addSeparator();
    zoomIn_ = view->addAction(QStringLiteral("Zoom &in"));
    zoomIn_->setShortcuts({QKeySequence::ZoomIn, QKeySequence(QStringLiteral("Ctrl+="))});
    connect(zoomIn_, &QAction::triggered, this, [this] {
        send_(person_actions::kChangeZoom, {{QStringLiteral("zoom"), ZoomIn(store_->settings.zoom)}});
    });
    zoomOut_ = view->addAction(QStringLiteral("Zoom &out"));
    zoomOut_->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOut_, &QAction::triggered, this, [this] {
        send_(person_actions::kChangeZoom, {{QStringLiteral("zoom"), ZoomOut(store_->settings.zoom)}});
    });
    resetZoom_ = view->addAction(QStringLiteral("&Reset zoom"));
    resetZoom_->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
    connect(resetZoom_, &QAction::triggered, this,
            [this] { send_(person_actions::kChangeZoom, {{QStringLiteral("zoom"), 1.0}}); });
    view->addSeparator();
    revealOpenNote_ = view->addAction(QStringLiteral("&Reveal the open note"));
    revealOpenNote_->setCheckable(true);
    connect(revealOpenNote_, &QAction::triggered, this, [this](bool checked) {
        send_(person_actions::kSetRevealOpenNote, {{QStringLiteral("reveal"), checked}});
    });
    restoreTabs_ = view->addAction(QStringLiteral("Open tabs at &start"));
    restoreTabs_->setCheckable(true);
    connect(restoreTabs_, &QAction::triggered, this,
            [this](bool checked) { send_(person_actions::kSetRestoreTabs, {{QStringLiteral("on"), checked}}); });
    view->addSeparator();
    nextTab_ = view->addAction(QStringLiteral("&Next tab"));
    nextTab_->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Tab")), QKeySequence(QStringLiteral("Ctrl+PgDown"))});
    connect(nextTab_, &QAction::triggered, this, [this] { notes_->ShowTabBy(1); });
    previousTab_ = view->addAction(QStringLiteral("&Previous tab"));
    previousTab_->setShortcuts(
        {QKeySequence(QStringLiteral("Ctrl+Shift+Tab")), QKeySequence(QStringLiteral("Ctrl+PgUp"))});
    connect(previousTab_, &QAction::triggered, this, [this] { notes_->ShowTabBy(-1); });

    QMenu* insert = menuBar()->addMenu(QStringLiteral("&Insert"));
    QMenu* format = menuBar()->addMenu(QStringLiteral("F&ormat"));
    QMenu* table = menuBar()->addMenu(QStringLiteral("T&able"));
    formatBar_ = addToolBar(QStringLiteral("Format"));
    formatBar_->setObjectName(QStringLiteral("formatBar"));
    formatBar_->setMovable(false);
    setContextMenuPolicy(Qt::NoContextMenu);
    formats_ = new FormatActions({.insert = insert,
                                  .format = format,
                                  .table = table,
                                  .bar = formatBar_,
                                  .dialogParent = this});
    insert->addSeparator();
    picture_ = insert->addAction(QStringLiteral("&Picture..."));
    attachFile_ = insert->addAction(ToolbarIcon(ToolIcon::Attach), QStringLiteral("Attach &file..."));
    attachFile_->setToolTip(QStringLiteral("Attach file"));
    const QList<QAction*> onBar = formatBar_->actions();
    const qsizetype link = onBar.indexOf(formats_->Action(FormatItem::Link));
    formatBar_->insertAction(link >= 0 && link + 1 < onBar.size() ? onBar.at(link + 1) : nullptr, attachFile_);
    connect(picture_, &QAction::triggered, this, [this] {
        AskAndAttach(qobject_cast<LumosNoteEditor*>(notes_->ShownEditor()), AttachMode::Picture);
    });
    connect(attachFile_, &QAction::triggered, this,
            [this] { AskAndAttach(qobject_cast<LumosNoteEditor*>(notes_->ShownEditor()), AttachMode::File); });

    QMenu* help = menuBar()->addMenu(QStringLiteral("&Help"));
    QAction* about = help->addAction(QStringLiteral("&About Notes"));
    connect(about, &QAction::triggered, this,
            [this] { QMessageBox::about(this, QStringLiteral("About Notes"), QStringLiteral("Notes 0.1")); });

    for (QAction* action : menuBar()->actions()) {
        if (action->menu() != nullptr) {
            coverMenus_.append(action->menu());
        }
    }
}

void CoverWindow::BuildLayout() {
    auto* side = new QWidget;
    side->setObjectName(QStringLiteral("coverSide"));
    auto* sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->setSpacing(0);
    storageBanner_ = new QLabel;
    storageBanner_->setObjectName(QStringLiteral("coverStorageBanner"));
    storageBanner_->hide();
    search_ = new QLineEdit;
    search_->setObjectName(QStringLiteral("coverSearch"));
    search_->setPlaceholderText(QStringLiteral("Search notes"));
    searchTimer_ = new QTimer(this);
    searchTimer_->setSingleShot(true);
    searchTimer_->setInterval(kSearchDebounce);
    connect(searchTimer_, &QTimer::timeout, this, &CoverWindow::FireSearch);
    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        missShown_ = false;
        if (text.isEmpty()) {
            searchTimer_->stop();
            notes_->ClearSearch();
            return;
        }
        searchTimer_->start();
    });
    armed_ = new ArmedSearch(search_,
                             {.leave =
                                  [this] {
                                      if (lock_.system) {
                                          lock_.system(system_events::kArmTimeout);
                                      }
                                  },
                              .submit = [this](const SecretText& pin) { SubmitPin(pin); }},
                             this);
    empty_ = new QLabel(QStringLiteral("No notes"));
    empty_->setObjectName(QStringLiteral("coverEmpty"));
    empty_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    sideLayout->addWidget(storageBanner_);
    auto* searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(kSearchMargin, kSearchMargin, kSearchMargin, kSearchMargin);
    searchRow->addWidget(search_);
    sideLayout->addLayout(searchRow);
    sideLayout->addWidget(empty_);
    sideLayout->addWidget(notes_->Tree(), 1);

    auto* split = new QSplitter;
    split->setObjectName(QStringLiteral("coverPage"));
    split->addWidget(side);
    split->addWidget(notes_->Tabs());
    split->setStretchFactor(1, 1);
    split->setSizes({kSideWidth, kNoteWidth});
    coverPage_ = split;

    passphrase_ = new PassphrasePage(
        store_, {.person = [this](std::string_view action) { send_(action, {}); },
                 .system = lock_.system,
                 .secret = lock_.secret});
    stack_ = new QStackedWidget;
    stack_->addWidget(coverPage_);
    stack_->addWidget(passphrase_);
    setCentralWidget(stack_);
    ShowPage(coverPage_);
    resize(kSideWidth + kNoteWidth, kNoteWidth);

    destroyNotice_ = new QLabel(this);
    destroyNotice_->setObjectName(QStringLiteral("destroyNotice"));
    destroyNotice_->setWordWrap(true);
    destroyNotice_->setAlignment(Qt::AlignCenter);
    destroyNotice_->setAttribute(Qt::WA_StyledBackground);
    destroyNotice_->hide();
    destroyTimer_ = new QTimer(this);
    destroyTimer_->setObjectName(QStringLiteral("destroyNoticeTimer"));
    destroyTimer_->setSingleShot(true);
    destroyTimer_->setInterval(wipe::kDestroyNoticeMs);
    connect(destroyTimer_, &QTimer::timeout, destroyNotice_, &QLabel::hide);
}

void CoverWindow::ShowPage(QWidget* page) {
    if (stack_->currentWidget() != page) {
        qCDebug(lcCover) << "page" << page->objectName();
        for (QWidget* popup = QApplication::activePopupWidget(); popup != nullptr;) {
            popup->close();
            QWidget* next = QApplication::activePopupWidget();
            popup = next != popup ? next : nullptr;
        }
    }
    stack_->setCurrentWidget(page);
    armShortcut_->setEnabled(page == coverPage_);
    const QList<QMenu*>& menus = page == coverPage_    ? coverMenus_
                                 : page == passphrase_ ? passphrase_->Menus()
                                                       : messenger_->Menus();
    QList<QAction*> wanted;
    for (QMenu* menu : menus) {
        wanted.append(menu->menuAction());
    }
    if (menuBar()->actions() != wanted) {
        menuBar()->clear();
        menuBar()->addActions(wanted);
    }
    formatBar_->setVisible(page == coverPage_);
}

void CoverWindow::ShowMessenger() {
    if (messenger_ == nullptr) {
        messenger_ = new MessengerPage(store_,
                                       {.themes = themeGroup_->actions(),
                                        .zoomIn = zoomIn_,
                                        .zoomOut = zoomOut_,
                                        .resetZoom = resetZoom_},
                                       send_,
                                       {.action = send_,
                                        .change = lock_.change,
                                        .keeper = lock_.keeper,
                                        .secret = lock_.secret,
                                        .wipePin = lock_.wipePin,
                                        .consentPin = lock_.consentPin});
        messenger_->SetTheme(theme::FindTheme(store_->settings.theme));
        messenger_->SetVideoFrames(videoFrames_);
        stack_->addWidget(messenger_);
        qCDebug(lcCover) << "messenger page made";
    }
    ShowPage(messenger_);
}

void CoverWindow::FollowChats() {
    if (messenger_ != nullptr) {
        messenger_->FollowChats();
    }
}

void CoverWindow::ShowPeaks(const AudioPeaks& peaks) {
    if (messenger_ != nullptr) {
        messenger_->ShowPeaks(peaks);
    }
}

void CoverWindow::SetVideoFrames(const video::CallFrames* frames) {
    videoFrames_ = frames;
    if (messenger_ != nullptr) {
        messenger_->SetVideoFrames(frames);
    }
}

void CoverWindow::FollowDrafts() {
    if (messenger_ != nullptr) {
        messenger_->FollowDrafts();
    }
}

void CoverWindow::FollowLinks() {
    if (messenger_ != nullptr) {
        messenger_->FollowLinks();
    }
}

void CoverWindow::FollowTimeline() {
    if (messenger_ != nullptr) {
        messenger_->FollowTimeline();
    }
}

void CoverWindow::FollowStatus() {
    if (messenger_ != nullptr) {
        messenger_->FollowStatus();
    }
}

void CoverWindow::FollowLinkedDevices() {
    if (messenger_ != nullptr) {
        messenger_->FollowLinkedDevices();
    }
}

void CoverWindow::FollowFiles() {
    if (messenger_ != nullptr) {
        messenger_->FollowFiles();
    }
}

void CoverWindow::FollowInvites() {
    if (messenger_ != nullptr) {
        messenger_->FollowInvites();
    }
}

void CoverWindow::FollowErase() {
    if (messenger_ != nullptr) {
        messenger_->FollowErase();
    }
    const SessionPart& session = store_->session;
    if (!session.beingDestroyed) {
        destroyNoticed_ = false;
        return;
    }
    if (destroyNoticed_) {
        return;
    }
    destroyNoticed_ = true;
    if (store_->lock.screen != screens::Screen::Messenger || !isVisible()) {
        qCDebug(lcCover) << "destroy notice not drawn: the messenger does not show";
        return;
    }
    constexpr int kNoticeWidth = 420;
    constexpr int kNoticePad = 24;
    destroyNotice_->setText(session.destroySentence);
    const int width = std::min(kNoticeWidth, std::max(1, this->width() - (2 * kNoticePad)));
    destroyNotice_->setFixedWidth(width);
    destroyNotice_->adjustSize();
    destroyNotice_->move((this->width() - destroyNotice_->width()) / 2,
                         (this->height() - destroyNotice_->height()) / 2);
    destroyNotice_->raise();
    destroyNotice_->show();
    destroyTimer_->start();
    qCDebug(lcCover) << "destroy notice drawn";
}

QString CoverWindow::DestroyNoticeText() const {
    return destroyNotice_->isVisible() ? destroyNotice_->text() : QString();
}

void CoverWindow::FollowSelf() {
    if (messenger_ != nullptr) {
        messenger_->FollowSelf();
    }
}

void CoverWindow::DropMessenger() {
    if (messenger_ == nullptr) {
        return;
    }
    stack_->removeWidget(messenger_);
    messenger_->CloseLinkDialog();
    messenger_->CloseSecurityDialog();
    messenger_->CloseLinkedQuestions();
    messenger_->CloseDialogs();
    messenger_->deleteLater();
    messenger_ = nullptr;
    qCDebug(lcCover) << "messenger page dropped";
}

void CoverWindow::SetInputEnabled(bool enabled) {
    centralWidget()->setEnabled(enabled);
    menuBar()->setEnabled(enabled);
    formatBar_->setEnabled(enabled);
}

void CoverWindow::SetAwaitingRestore(bool waiting) { SetInputEnabled(!waiting); }

void CoverWindow::SetStorageSlow(bool slow) {
    storageBanner_->setVisible(slow);
    if (slow) {
        storageBanner_->setText(QStringLiteral("Storage is not responding."));
    }
}

bool CoverWindow::eventFilter(QObject* watched, QEvent* event) {
    if (missShown_ && watched == search_ && event->type() == QEvent::KeyPress && !armed_->Armed()) {
        const auto* key = dynamic_cast<const QKeyEvent*>(event);
        const bool modifierOnly = key != nullptr && (key->key() == Qt::Key_Control || key->key() == Qt::Key_Shift ||
                                                     key->key() == Qt::Key_Alt || key->key() == Qt::Key_Meta ||
                                                     key->key() == Qt::Key_AltGr);
        if (key != nullptr && !modifierOnly && !key->isAutoRepeat()) {
            missShown_ = false;
            notes_->ClearSearch();
        }
    }
    if (event->type() != QEvent::Wheel) {
        return QMainWindow::eventFilter(watched, event);
    }
    const auto* widget = qobject_cast<QWidget*>(watched);
    const auto* wheel = dynamic_cast<const QWheelEvent*>(event);
    if (widget == nullptr || wheel == nullptr || widget->window() != this || stack_->currentWidget() == passphrase_) {
        return QMainWindow::eventFilter(watched, event);
    }
    if (!wheel->modifiers().testFlag(Qt::ControlModifier)) {
        wheelDelta_ = 0;
        return QMainWindow::eventFilter(watched, event);
    }
    if (!menuBar()->isEnabled()) {
        return true;
    }
    wheelDelta_ += wheel->angleDelta().y();
    for (; wheelDelta_ >= kWheelNotch; wheelDelta_ -= kWheelNotch) {
        zoomIn_->trigger();
    }
    for (; wheelDelta_ <= -kWheelNotch; wheelDelta_ += kWheelNotch) {
        zoomOut_->trigger();
    }
    return true;
}

void CoverWindow::closeEvent(QCloseEvent* event) {
    event->ignore();
    if (store_->lock.quitting) {
        return;
    }
    notes_->CloseAllVersionWindows();
    notes_->SendAllDrafts();
    if (lock_.system) {
        lock_.system(system_events::kCloseWindow);
    }
    FollowShown();
}

void CoverWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange) {
        QTimer::singleShot(0, this, &CoverWindow::FollowActive);
    } else if (event->type() == QEvent::WindowStateChange) {
        const auto* change = dynamic_cast<const QWindowStateChangeEvent*>(event);
        if (change != nullptr && change->oldState().testFlag(Qt::WindowMinimized) && !isMinimized()) {
            FollowWindowShown();
        }
    }
}

void CoverWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    FollowWindowShown();
}

void CoverWindow::FollowWindowShown() {
    if (windowShownQueued_ || messenger_ == nullptr || stack_->currentWidget() != messenger_ || !lock_.system) {
        return;
    }
    windowShownQueued_ = true;
    QTimer::singleShot(0, this, &CoverWindow::SendWindowShown);
}

void CoverWindow::SendWindowShown() {
    windowShownQueued_ = false;
    qCDebug(lcCover) << "window shown over the messenger";
    lock_.system(system_events::kWindowShown);
}

void CoverWindow::FollowActive() {
    const bool active = isActiveWindow();
    if (active == store_->lock.windowActive || !lock_.system) {
        return;
    }
    lock_.system(active ? system_events::kWindowActive : system_events::kWindowInactive);
}

void CoverWindow::Quit() {
    if (store_->lock.quitting) {
        return;
    }
    if (onClosing_) {
        onClosing_();
    }
    notes_->CloseAllVersionWindows();
    SetInputEnabled(false);
    notes_->SendAllDrafts();
    FinishClosing();
    send_(person_actions::kFileQuit, {});
    FollowShown();
}

void CoverWindow::FollowShown() {
    if (!store_->lock.windowShown && isVisible()) {
        qCDebug(lcCover) << "window hidden";
        hide();
    }
}

void CoverWindow::Raise() {
    qCDebug(lcCover) << "window shown and raised (a second launch, the ring's banner)";
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void CoverWindow::FinishClosing() { notes_->CloseFreshUnchangedNotes(); }

void CoverWindow::OpenNoteFontDialog() {
    if (!fontDialog_.isNull() && fontDialog_->isVisible()) {
        fontDialog_->raise();
        fontDialog_->activateWindow();
        return;
    }
    auto* dialog = new QFontDialog(NoteFont(store_->settings.noteFont), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QStringLiteral("Note font"));
    connect(dialog, &QFontDialog::fontSelected, this, [this](const QFont& font) {
        QString family = font.family();
        if (family.compare(QFontDatabase::systemFont(QFontDatabase::FixedFont).family(), Qt::CaseInsensitive) == 0) {
            family.clear();
        }
        if (family.compare(store_->settings.noteFont, Qt::CaseInsensitive) == 0) {
            return;
        }
        send_(person_actions::kChangeNoteFont, {{QStringLiteral("font"), family}});
    });
    fontDialog_ = dialog;
    dialog->open();
}

void CoverWindow::Refresh() {
    const QString shown = ToQString(theme::FindTheme(store_->settings.theme).id);
    for (QAction* action : themeGroup_->actions()) {
        action->setChecked(action->data().toString() == shown);
    }
    const double zoom = store_->settings.zoom;
    zoomIn_->setEnabled(ZoomIn(zoom) > zoom);
    zoomOut_->setEnabled(ZoomOut(zoom) < zoom);
    resetZoom_->setEnabled(zoom != 1.0);
    for (QAction* action : noteWidthGroup_->actions()) {
        action->setChecked(action->data().toInt() == store_->settings.noteMaxWidth);
    }
    notes_->SetMaxTextWidth(store_->settings.noteMaxWidth);
    notes_->SetNoteFont(store_->settings.noteFont);
    defaultNoteFont_->setEnabled(!store_->settings.noteFont.isEmpty());
    notes_->SetTheme(theme::FindTheme(store_->settings.theme));
    if (messenger_ != nullptr) {
        messenger_->SetTheme(theme::FindTheme(store_->settings.theme));
    }
    revealOpenNote_->setChecked(store_->settings.revealOpenNote);
    notes_->SetRevealOpenNote(store_->settings.revealOpenNote);
    restoreTabs_->setChecked(store_->settings.restoreTabs);
}

}  
