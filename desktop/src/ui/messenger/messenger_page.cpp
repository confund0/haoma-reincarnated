
#include "src/ui/messenger/messenger_page.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QHash>
#include <QKeyEvent>
#include <QKeySequence>
#include <QJsonArray>
#include <QLabel>

#include "src/ui/messenger/image_viewer.h"
#include <QLatin1StringView>
#include <QListView>
#include <QLoggingCategory>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <string_view>
#include <utility>

#include "src/app/browser.h"
#include "src/core/calls.h"
#include "src/core/chat_list.h"
#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/core/store.h"
#include "src/ui/cover_window.h"
#include "src/ui/messenger/file_dialogs.h"
#include "src/ui/landing_page.h"
#include "src/ui/messenger/call_popups.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/messenger/chat_details.h"
#include "src/ui/messenger/chat_list.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/add_contact_page.h"
#include "src/ui/messenger/contact_page.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/linked_device_part.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/messenger/link_dialog.h"
#include "src/ui/messenger/reset_tor_dialog.h"
#include "src/ui/messenger/section_tabs.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/messenger/status_light.h"
#include "src/ui/messenger/status_tab.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/roles.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcMessenger, "haoma.messenger")

using Section = MessengerPage::Section;

constexpr int kSideWidth = 260;
constexpr int kSideFloor = 200;
constexpr int kTitleEnd = 10;
constexpr int kTabsWidth = 764;
constexpr int kBarHeight = 40;
constexpr int kIconSize = 20;
constexpr int kStatusBarHeight = 28;
constexpr int kStatusPadX = 12;
constexpr std::chrono::milliseconds kStatusWordsFor{8000};

struct SectionInfo {
    Section section;
    const char* title;
    const char* goItem;
    std::string_view action;
    const char* objectName;
    std::string_view word;
    ToolIcon glyph;
};

constexpr auto kSections = std::to_array<SectionInfo>({
    {Section::Chat, "Chat", "&Chat", person_actions::kSwitchTab, "messengerChat", person_actions::kChatSection,
     ToolIcon::Pencil},
    {Section::Details, "Details", nullptr, person_actions::kOpenDetails, "messengerDetails", "details",
     ToolIcon::Info},
    {Section::Contacts, "Contacts", "C&ontacts", person_actions::kOpenContacts, "messengerContacts", "contacts",
     ToolIcon::Person},
    {Section::AddContact, "Add contact", "&Add contact", person_actions::kOpenAddContact, "messengerAddContact",
     "add_contact", ToolIcon::Plus},
    {Section::Settings, "Settings", "&Settings", person_actions::kOpenSettings, "messengerSettings", "settings",
     ToolIcon::Gear},
    {Section::Status, "Status", "S&tatus", person_actions::kOpenStatus, "messengerStatus", "status",
     ToolIcon::StatusLights},
});
static_assert(kSections.size() == MessengerPage::kSectionCount);

const SectionInfo& Info(Section section) { return kSections.at(static_cast<std::size_t>(section)); }

QLatin1StringView Name(std::string_view action) {
    return {action.data(), static_cast<qsizetype>(action.size())};
}

void RoundMenu(QMenu* menu) {
    menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    menu->setAttribute(Qt::WA_TranslucentBackground);
}

QString StateWord(const QString& state) {
    if (state == QLatin1StringView("away")) {
        return QStringLiteral("Away");
    }
    if (state == QLatin1StringView("busy")) {
        return QStringLiteral("Busy");
    }
    return QStringLiteral("Available");
}

QWidget* EmptySection(const SectionInfo& info) {
    auto* page = new QWidget;
    page->setObjectName(QLatin1StringView(info.objectName));
    auto* name = new QLabel(QString::fromUtf8(info.title));
    name->setObjectName(QStringLiteral("messengerSectionEmpty"));
    name->setAlignment(Qt::AlignCenter);
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(name);
    return page;
}

}  

MessengerPage::MessengerPage(const Store* store, const ViewActions& view, Send send, SecuritySends security,
                             QWidget* parent)
    : QWidget(parent),
      tabs_(new SectionTabs),
      store_(store),
      chats_(&store->chats),
      timeline_(&store->timeline),
      status_(&store->status),
      theme_(&theme::DefaultTheme()),
      send_(std::move(send)),
      security_(std::move(security)),
      chatTab_(new QStackedWidget),
      landing_(new LandingPage),
      chatView_(new ChatView(&store->chats, &store->contacts, &store->timeline, &store->drafts, &store->calls)),
      chatModel_(new ChatListModel(&store->chats, &store->drafts, this)),
      statusWords_(new QLabel),
      shownWords_(store->linkedDevices.syncWordsCount),
      statusClear_(new QTimer(this)),
      shownFileWords_(store->files.wordsCount),
      shownOpenReady_(store->files.ready.count),
      shownImages_(store->files.imagesCount),
      shownExportWords_(store->status.exportWordsCount),
      ring_(new RingPopup(this)),
      shownCallError_(store->calls.error.count),
      shownCallStatus_(store->calls.statusCount) {
    setObjectName(QStringLiteral("messengerPage"));
    BuildMenus(view);

    tabs_->setObjectName(QStringLiteral("messengerTabs"));
    tabs_->setDocumentMode(true);
    chatTab_->setObjectName(QLatin1StringView(Info(Section::Chat).objectName));
    chatTab_->addWidget(landing_);
    chatTab_->addWidget(chatView_);
    pages_.at(static_cast<std::size_t>(Section::Chat)) = chatTab_;
    tabs_->InsertSection(0, chatTab_, Info(Section::Chat).glyph, QString::fromUtf8(Info(Section::Chat).title),
                         false);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, &MessengerPage::Close);
    connect(tabs_, &QTabWidget::currentChanged, this, &MessengerPage::FollowShownTab);

    auto* split = new QSplitter;
    split->setObjectName(QStringLiteral("messengerSplit"));
    split->setChildrenCollapsible(false);
    split->addWidget(BuildSide());
    split->addWidget(tabs_);
    split->setStretchFactor(1, 1);
    split->setSizes({kSideWidth, kTabsWidth});

    auto* statusBar = new QWidget;
    statusBar->setObjectName(QStringLiteral("messengerStatusBar"));
    statusBar->setFixedHeight(kStatusBarHeight);
    statusWords_->setObjectName(QStringLiteral("messengerStatusWords"));
    statusWords_->setTextFormat(Qt::PlainText);
    auto* statusLayout = new QHBoxLayout(statusBar);
    statusLayout->setContentsMargins(kStatusPadX, 0, kStatusPadX, 0);
    statusLayout->addWidget(statusWords_, 1);
    statusClear_->setObjectName(QStringLiteral("messengerStatusClear"));
    statusClear_->setSingleShot(true);
    statusClear_->setInterval(kStatusWordsFor);
    connect(statusClear_, &QTimer::timeout, statusWords_, &QLabel::clear);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(split, 1);
    layout->addWidget(statusBar);
    connect(
        chatView_, &ChatView::OlderWanted, this,
        [this](const QString& chatId) { send_(person_actions::kLoadOlder, {{QStringLiteral("chat_id"), chatId}}); },
        Qt::QueuedConnection);
    connect(chatView_, &ChatView::BottomSeen, this, &MessengerPage::SendBottom, Qt::QueuedConnection);
    connect(chatView_, &ChatView::MenuWanted, this, &MessengerPage::ShowChatMenu);
    connect(chatView_, &ChatView::DetailsWanted, this, &MessengerPage::OpenDetails);
    WireCalls();
    connect(chatView_, &ChatView::SearchWanted, this, &MessengerPage::OpenSearch);
    connect(chatView_, &ChatView::Searched, this, [this](const QString& chatId, const QString& query, int delta) {
        send_(person_actions::kSearchChat,
              {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("query"), query}, {QStringLiteral("delta"), delta}});
    });
    connect(chatView_, &ChatView::SearchClosed, this, [this](const QString& chatId) {
        send_(person_actions::kCloseChatSearch, {{QStringLiteral("chat_id"), chatId}});
    });
    connect(chatView_, &ChatView::Typed, this, [this](const QString& chatId, const QString& text) {
        send_(person_actions::kTypeMessage, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("text"), text}});
    });
    connect(chatView_, &ChatView::SendWanted, this, [this](const QString& chatId, const QString& text) {
        send_(person_actions::kSend, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("text"), text}});
    });
    connect(chatView_, &ChatView::ReplyWanted, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kStartReply, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::ReplyCancelWanted, this, [this](const QString& chatId) {
        send_(person_actions::kCancelReply, {{QStringLiteral("chat_id"), chatId}});
    });
    connect(chatView_, &ChatView::ReplyChipClicked, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kOpenReply, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::EditWanted, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kStartEdit, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::DeleteWanted, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kDeleteMessage,
              {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::RetryWanted, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kRetryDownload,
              {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::OpenWanted, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kOpenFile, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::SaveAsWanted, this, &MessengerPage::AskSaveAs);
    connect(chatView_, &ChatView::CopyImageWanted, this, [this](const QString& chatId, const QString& msgId) {
        send_(person_actions::kCopyImage, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(chatView_, &ChatView::AttachWanted, this, &MessengerPage::AskAttach);
    connect(chatView_, &ChatView::FilePasted, this, &MessengerPage::ShowAttach);
    connect(chatView_, &ChatView::ImagePasted, this, &MessengerPage::AttachPastedImage);
    chatView_->SetImages(&store_->files.images);
    connect(chatView_, &ChatView::InViewChanged, this, [this](const QString& chatId, const QStringList& msgIds) {
        send_(person_actions::kTimelineInView,
              {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("msg_ids"), QJsonArray::fromStringList(msgIds)}});
    });
    connect(chatView_, &ChatView::ImageClicked, this, &MessengerPage::OpenViewer);
    connect(chatView_, &ChatView::ReactWanted, this, [this](const send::ReactPick& pick) {
        send_(person_actions::kReact, {{QStringLiteral("chat_id"), pick.chatId},
                                       {QStringLiteral("msg_id"), pick.msgId},
                                       {QStringLiteral("emoji"), pick.emoji}});
    });
    connect(chatView_, &ChatView::EditCancelWanted, this, [this](const QString& chatId) {
        send_(person_actions::kCancelEdit, {{QStringLiteral("chat_id"), chatId}});
    });
    connect(chatView_, &ChatView::EditSaveWanted, this, [this](const send::EditSave& save) {
        send_(person_actions::kEditMessage, {{QStringLiteral("chat_id"), save.chatId},
                                             {QStringLiteral("msg_id"), save.msgId},
                                             {QStringLiteral("text"), save.text}});
    });
    connect(chatView_, &ChatView::LinkClicked, this,
            [this](const QString& url) { send_(person_actions::kClickLink, {{QStringLiteral("url"), url}}); });
    connect(chatView_, &ChatView::CopyWanted, this, [this](const QString& text, const QString& html) {
        send_(person_actions::kCopy, {{QStringLiteral("text"), text}, {QStringLiteral("html"), html}});
    });
    FollowShownTab();
    FollowChats();
    FollowTimeline();

    auto* clock = new QTimer(this);
    clock->setObjectName(QStringLiteral("messengerClock"));
    clock->setInterval(kClockTick);
    connect(clock, &QTimer::timeout, chatList_->viewport(), qOverload<>(&QWidget::update));
    clock->start();
}

void MessengerPage::BuildMenus(const ViewActions& view) {
    auto* file = new QMenu(QStringLiteral("&File"), this);
    closeTab_ = file->addAction(QStringLiteral("&Close tab"));
    closeTab_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    connect(closeTab_, &QAction::triggered, this, [this] {
        if (!InWindowPopup::Covers(this)) {
            CloseShownTab();
        }
    });
    file->addSeparator();
    QAction* closeWindow = file->addAction(QStringLiteral("Close &window"));
    closeWindow->setShortcut(QKeySequence(Qt::ALT | Qt::Key_F4));
    connect(closeWindow, &QAction::triggered, this, [this] { window()->close(); });
    QAction* quit = file->addAction(QStringLiteral("&Quit"));
    quit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
    connect(quit, &QAction::triggered, this, [this] {
        if (auto* cover = qobject_cast<CoverWindow*>(window())) {
            cover->Quit();
        }
    });

    auto* edit = new QMenu(QStringLiteral("&Edit"), this);
    const auto addEdit = [this, edit](const QString& text, const QList<QKeySequence>& keys, auto run) {
        QAction* action = edit->addAction(text);
        action->setShortcuts(keys);
        connect(action, &QAction::triggered, this, [this, run] {
            QWidget* focused = QApplication::focusWidget();
            run(isAncestorOf(focused) ? focused : nullptr);
        });
        return action;
    };
    const auto toFocused = [](const char* slot, const char* signature) {
        return [slot, signature](QWidget* focused) {
            if (focused != nullptr && focused->metaObject()->indexOfSlot(signature) >= 0) {
                QMetaObject::invokeMethod(focused, slot);
            }
        };
    };
    const auto keys = [](QKeySequence::StandardKey key) { return QKeySequence::keyBindings(key); };
    addEdit(QStringLiteral("&Undo"), keys(QKeySequence::Undo), toFocused("undo", "undo()"));
    QList<QKeySequence> redoKeys = keys(QKeySequence::Redo);
    if (!redoKeys.contains(QKeySequence(Qt::CTRL | Qt::Key_Y))) {
        redoKeys.append(QKeySequence(Qt::CTRL | Qt::Key_Y));
    }
    addEdit(QStringLiteral("&Redo"), redoKeys, toFocused("redo", "redo()"));
    edit->addSeparator();
    addEdit(QStringLiteral("Cu&t"), keys(QKeySequence::Cut), [](QWidget* focused) {
        if (CopyRoute* route = CopyRoute::Of(focused)) {
            route->Cut();
        }
    })->setObjectName(QStringLiteral("messengerCutAction"));
    addEdit(QStringLiteral("&Copy"), keys(QKeySequence::Copy), [this](QWidget* focused) {
        if (CopyRoute* route = CopyRoute::Of(focused)) {
            route->Copy();
            return;
        }
        if (!InWindowPopup::Covers(this)) {
            chatView_->CopySelected();
        }
    })->setObjectName(QStringLiteral("messengerCopyAction"));
    addEdit(QStringLiteral("&Paste"), keys(QKeySequence::Paste), toFocused("paste", "paste()"));
    edit->addSeparator();
    QAction* search = edit->addAction(QStringLiteral("&Search…"));
    search->setObjectName(QStringLiteral("messengerSearchAction"));
    search->setShortcut(QKeySequence::Find);
    connect(search, &QAction::triggered, this, [this] {
        if (!timeline_->openChat.isEmpty() && !InWindowPopup::Covers(this)) {
            OpenSearch(timeline_->openChat);
        }
    });

    auto* viewMenu = new QMenu(QStringLiteral("&View"), this);
    QMenu* themes = viewMenu->addMenu(QStringLiteral("&Theme"));
    themes->addActions(view.themes);
    viewMenu->addSeparator();
    viewMenu->addActions({view.zoomIn, view.zoomOut, view.resetZoom});

    auto* go = new QMenu(QStringLiteral("&Go"), this);
    int key = Qt::Key_1;
    for (const SectionInfo& info : kSections) {
        if (info.goItem == nullptr) {
            continue;
        }
        QAction* item = go->addAction(QString::fromUtf8(info.goItem));
        item->setShortcut(QKeySequence(Qt::CTRL | key++));
        connect(item, &QAction::triggered, this, [this, section = info.section] {
            if (!InWindowPopup::Covers(this)) {
                Open(section);
            }
        });
    }
    menus_ = {file, edit, viewMenu, go};
}

QWidget* MessengerPage::BuildSide() {
    auto* side = new QWidget;
    side->setObjectName(QStringLiteral("messengerSide"));
    side->setMinimumWidth(kSideFloor);

    auto* title = new QLabel(QStringLiteral("Conversations"));
    title->setObjectName(QStringLiteral("messengerChatsTitle"));
    title->setIndent(0);

    ownState_ = new QToolButton;
    ownState_->setObjectName(QStringLiteral("messengerOwnState"));
    ownState_->setFocusPolicy(Qt::NoFocus);
    auto* states = new QMenu(ownState_);
    states->setObjectName(QStringLiteral("messengerOwnStateMenu"));
    RoundMenu(states);
    auto* group = new QActionGroup(states);
    for (const QString& state : {QStringLiteral("available"), QStringLiteral("away"), QStringLiteral("busy")}) {
        QAction* item = states->addAction(StateWord(state));
        item->setCheckable(true);
        item->setData(state);
        group->addAction(item);
        connect(item, &QAction::triggered, this,
                [this, state] { send_(person_actions::kSetPresence, {{QStringLiteral("state"), state}}); });
    }
    connect(ownState_, &QToolButton::clicked, states,
            [this, states] { states->popup(ownState_->mapToGlobal(QPoint(0, ownState_->height()))); });
    connect(states, &QMenu::aboutToShow, this, [this, states] {
        const QString& set = store_->session.selfPresence;
        const QString state = set.isEmpty() ? QStringLiteral("available") : set;
        for (QAction* item : states->actions()) {
            item->setChecked(item->data().toString() == state);
        }
    });
    auto* titleRow = new QWidget;
    titleRow->setObjectName(QStringLiteral("messengerChatsTitleRow"));
    titleRow->setAttribute(Qt::WA_StyledBackground);
    auto* titleLayout = new QHBoxLayout(titleRow);
    titleLayout->setContentsMargins(0, 0, kTitleEnd, 0);
    titleLayout->setSpacing(0);
    titleLayout->addWidget(title, 1);
    titleLayout->addWidget(ownState_);

    noChats_ = new QLabel(QStringLiteral("No chats yet"));
    noChats_->setObjectName(QStringLiteral("messengerEmpty"));
    noChats_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);

    chatList_ = new QListView;
    chatList_->setObjectName(QStringLiteral("messengerChats"));
    chatList_->setAccessibleName(QStringLiteral("Conversations"));
    chatList_->setModel(chatModel_);
    chatRows_ = new ChatRowDelegate(chatModel_, chatList_);
    chatList_->setItemDelegate(chatRows_);
    chatList_->setSelectionMode(QAbstractItemView::NoSelection);
    chatList_->setFocusPolicy(Qt::TabFocus);
    chatList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    chatList_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    chatList_->setUniformItemSizes(true);
    connect(chatList_, &QListView::clicked, this, [this](const QModelIndex& index) {
        const ChatEntry chat = chatModel_->At(index.row());
        const QRect phone = ChatRowDelegate::PhoneBox(chatList_->visualRect(index), chatList_->font(), chat);
        OpenChatToType(chat.chatId);
        if (phone.contains(chatPressAt_) && phone.contains(chatReleaseAt_)) {
            PhoneClicked(chat, chatList_->viewport()->mapToGlobal(phone.bottomLeft()));
        }
    });
    chatList_->installEventFilter(this);
    chatList_->viewport()->installEventFilter(this);

    auto* bar = new QWidget;
    bar->setObjectName(QStringLiteral("messengerSectionBar"));
    bar->setFixedHeight(kBarHeight);
    auto* barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(0, 0, 0, 0);
    barLayout->setSpacing(0);
    const auto addButton = [this, barLayout](Section section, ToolIcon icon) {
        const SectionInfo& info = Info(section);
        auto* button = new QToolButton;
        button->setObjectName(QLatin1StringView(info.objectName) + QStringLiteral("Button"));
        button->setIcon(ToolbarIcon(icon));
        button->setIconSize(QSize(kIconSize, kIconSize));
        button->setToolTip(QString::fromUtf8(info.title));
        button->setAccessibleName(QString::fromUtf8(info.title));
        button->setAutoRaise(true);
        barLayout->addWidget(button, 1);
        sectionButtons_.at(static_cast<std::size_t>(section)) = button;
    };
    addButton(Section::Contacts, ToolIcon::Person);
    addButton(Section::AddContact, ToolIcon::Plus);
    addButton(Section::Settings, ToolIcon::Gear);
    light_ = new StatusLight(status_);
    light_->SetShownPeer([this] { return ShownPeer(); });
    connect(light_, &StatusLight::ResetTorWanted, this, &MessengerPage::AskResetTor);
    barLayout->addWidget(light_, 1);
    sectionButtons_.at(static_cast<std::size_t>(Section::Status)) = light_;
    for (const SectionInfo& info : kSections) {
        QToolButton* button = sectionButtons_.at(static_cast<std::size_t>(info.section));
        if (button == nullptr) {
            continue;
        }
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(button, &QToolButton::clicked, this, [this, section = info.section] {
            Open(section);
            FollowShownTab();
        });
    }

    auto* layout = new QVBoxLayout(side);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(titleRow);
    layout->addWidget(noChats_, 1);
    layout->addWidget(chatList_, 1);
    layout->addWidget(bar);
    return side;
}

void MessengerPage::FollowDrafts() {
    chatModel_->FollowDrafts();
    chatView_->FollowDrafts();
    if (SettingsPage* settings = Settings()) {
        settings->Follow();
    }
}

void MessengerPage::FollowChats() {
    chatModel_->Follow();
    chatView_->FollowChats();
    FollowStatusTab();
    MarkOpenChat();
    const int rows = chatModel_->rowCount();
    noChats_->setVisible(rows == 0);
    chatList_->setVisible(rows != 0);
    qCDebug(lcMessenger) << "chat list rows" << rows;
    FollowSelf();
    if (ContactsTab* contactsTab = Contacts()) {
        contactsTab->Follow();
    }
    FollowFresh();
    FollowShownPeer();
    FollowCalls();
}

void MessengerPage::FollowTimeline() {
    FollowShownPeer();
    const QString& open = timeline_->openChat;
    if (open.isEmpty()) {
        if (chatTab_->currentWidget() == chatView_) {
            qCDebug(lcMessenger) << "the open chat closed";
            CloseChat();
        }
        return;
    }
    if (!chatAskedFor_.isEmpty() && ContactChatOpen(chatAskedFor_)) {
        chatAskedFor_.clear();
        tabs_->setCurrentWidget(chatTab_);
    }
    if (chatTab_->currentWidget() == chatView_ && chatView_->ChatId() == open) {
        chatView_->Follow();
        return;
    }
    chatView_->Show(open);
    chatTab_->setCurrentWidget(chatView_);
    MarkOpenChat();
    FollowSelf();
}

void MessengerPage::FollowStatus() {
    light_->Follow();
    FollowStatusTab();
    const StatusPart& status = store_->status;
    if (status.exportWordsCount != shownExportWords_) {
        shownExportWords_ = status.exportWordsCount;
        statusWords_->setText(status.exportWords);
        statusClear_->start();
        qCDebug(lcMessenger) << "export words shown:" << shownExportWords_;
    }
}

void MessengerPage::FollowStatusTab() {
    if (auto* statusTab = qobject_cast<StatusTab*>(pages_.at(static_cast<std::size_t>(Section::Status)).data())) {
        statusTab->Follow();
    }
}

void MessengerPage::FollowErase() {
    if (SettingsPage* settings = Settings()) {
        settings->FollowErase();
    }
}

void MessengerPage::FollowLinkedDevices() {
    if (ContactsTab* contactsTab = Contacts()) {
        contactsTab->Follow();
    }
    if (SettingsPage* settings = Settings()) {
        settings->FollowLinked();
    }
    const LinkedDevicesPart& devices = store_->linkedDevices;
    if (devices.syncWordsCount == shownWords_) {
        return;
    }
    shownWords_ = devices.syncWordsCount;
    statusWords_->setText(devices.syncWords);
    statusClear_->start();
    qCDebug(lcMessenger) << "sync words shown:" << shownWords_;
}

QString MessengerPage::StatusWords() const { return statusWords_->text(); }

void MessengerPage::FollowLinks() {
    const QString& asked = store_->links.asked;
    if (linkDialog_ != nullptr && linkDialog_->Url() == asked) {
        return;
    }
    CloseLinkDialog();
    if (asked.isEmpty()) {
        return;
    }
    const bool torBrowser = !FindTorBrowser().program.isEmpty();
    linkDialog_ = new LinkDialog(asked, torBrowser, this);
    connect(linkDialog_, &LinkDialog::OpenWanted, this, [this](const QString& url, const QString& browser) {
        send_(person_actions::kOpenLink, {{QStringLiteral("url"), url}, {QStringLiteral("browser"), browser}});
    });
    connect(linkDialog_, &LinkDialog::CopyWanted, this, [this](const QString& url) {
        send_(person_actions::kCopy, {{QStringLiteral("text"), url}});
        send_(person_actions::kCloseLinkDialog, {{QStringLiteral("url"), url}});
    });
    connect(linkDialog_, &LinkDialog::CloseWanted, this, [this](const QString& url) {
        send_(person_actions::kCloseLinkDialog, {{QStringLiteral("url"), url}});
    });
    qCDebug(lcMessenger) << "the link dialog shows; Tor Browser" << (torBrowser ? "installed" : "not installed");
    linkDialog_->open();
}

void MessengerPage::FollowSelf() {
    FollowStatusTab();
    const QString& set = store_->session.selfPresence;
    const QString state = set.isEmpty() ? QStringLiteral("available") : set;
    if (ownState_->property("state").toString() != state) {
        const QString said = QStringLiteral("My status: ") + StateWord(state);
        ownState_->setToolTip(said);
        ownState_->setAccessibleName(said);
        ownState_->setProperty("state", state);
        ownState_->style()->unpolish(ownState_);
        ownState_->style()->polish(ownState_);
    }
    QString nick = store_->settings.selfNick;
    const QString& open = timeline_->openChat;
    const auto chat = std::ranges::find(chats_->rows, open, &ChatEntry::chatId);
    if (!open.isEmpty() && chat != chats_->rows.end()) {
        nick = chatlist::OwnNick(*chat, nick);
    }
    chatView_->SetFrom(nick, state);
    if (ChatDetails* details = Details()) {
        details->Follow();
    }
    if (SettingsPage* settings = Settings()) {
        settings->Follow();
    }
    if (AddContactPage* addContact = AddContact()) {
        addContact->Follow();
    }
}

void MessengerPage::OpenChatToType(const QString& chatId) {
    OpenChat(chatId);
    if (chatTab_->currentWidget() == chatView_) {
        chatView_->FocusMessageBox();
    }
}

void MessengerPage::OpenChat(const QString& chatId) {
    chatAskedFor_.clear();
    send_(person_actions::kSelectChat, {{QStringLiteral("chat_id"), chatId}});
    if (timeline_->openChat == chatId) {
        tabs_->setCurrentWidget(chatTab_);
    }
}

void MessengerPage::OpenSearch(const QString& chatId) {
    if (chatId != timeline_->openChat) {
        OpenChat(chatId);
    }
    send_(person_actions::kOpenChatSearch, {{QStringLiteral("chat_id"), chatId}});
    if (timeline_->search && timeline_->search->chatId == chatId) {
        tabs_->setCurrentWidget(chatTab_);
        chatView_->FocusSearch();
    }
}

bool MessengerPage::eventFilter(QObject* watched, QEvent* event) {
    const bool ours = watched == chatList_ || watched == chatList_->viewport();
    const auto* key = watched == chatList_ ? dynamic_cast<const QKeyEvent*>(event) : nullptr;
    if (key != nullptr && event->type() == QEvent::KeyPress &&
        (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && chatList_->currentIndex().isValid()) {
        OpenChat(chatModel_->At(chatList_->currentIndex().row()).chatId);
        return true;
    }
    const auto* mouse = watched == chatList_->viewport() ? dynamic_cast<const QMouseEvent*>(event) : nullptr;
    if (mouse != nullptr) {
        if (mouse->button() == Qt::LeftButton && event->type() == QEvent::MouseButtonPress) {
            chatPressAt_ = mouse->position().toPoint();
        } else if (mouse->button() == Qt::LeftButton && event->type() == QEvent::MouseButtonRelease) {
            chatReleaseAt_ = mouse->position().toPoint();
        }
        return QWidget::eventFilter(watched, event);
    }
    const auto* menuEvent = ours ? dynamic_cast<const QContextMenuEvent*>(event) : nullptr;
    if (menuEvent == nullptr) {
        return QWidget::eventFilter(watched, event);
    }
    const bool keyboard = menuEvent->reason() == QContextMenuEvent::Keyboard;
    const QModelIndex index = keyboard ? chatList_->currentIndex() : chatList_->indexAt(menuEvent->pos());
    if (!index.isValid()) {
        return true;
    }
    const ChatEntry& chat = chatModel_->At(index.row());
    if (!keyboard && ChatRowDelegate::PhoneBox(chatList_->visualRect(index), chatList_->font(), chat)
                         .contains(menuEvent->pos())) {
        ShowPhoneMenu(chat, menuEvent->globalPos());
        return true;
    }
    const QPoint at = keyboard ? chatList_->viewport()->mapToGlobal(chatList_->visualRect(index).bottomLeft())
                               : menuEvent->globalPos();
    ShowChatMenu(chat.chatId, at);
    return true;
}

void MessengerPage::ShowPhoneMenu(const ChatEntry& chat, const QPoint& globalPos) {
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("messengerPhoneMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    RoundMenu(menu);
    const calls::PeerCall shown = calls::PeerCalls(store_->calls).value(chat.peerId);
    const QString shownCall = shown.callId;
    struct Item {
        QString words;
        std::string_view action;
    };
    QList<Item> items{{QStringLiteral("Start call"), {}}};
    if (!shownCall.isEmpty() && shown.mark == calls::CallMark::RingingIn) {
        items = {{QStringLiteral("Answer"), person_actions::kAnswer},
                 {QStringLiteral("Decline"), person_actions::kDecline}};
        if (!store_->calls.silenced.contains(shownCall)) {
            items.append({QStringLiteral("Silence"), person_actions::kSilence});
        }
    } else if (!shownCall.isEmpty()) {
        items = {{QStringLiteral("End call"), person_actions::kHangUp}};
    }
    for (const Item& entry : std::as_const(items)) {
        QAction* item = menu->addAction(entry.words);
        connect(item, &QAction::triggered, this,
                [this, chatId = chat.chatId, peerId = chat.peerId, shown, globalPos, action = entry.action] {
                    const auto held = std::ranges::find(chats_->rows, chatId, &ChatEntry::chatId);
                    const calls::PeerCall now = calls::PeerCalls(store_->calls).value(peerId);
                    const bool ringGone = (action == person_actions::kAnswer || action == person_actions::kDecline ||
                                           action == person_actions::kSilence) &&
                                          now.mark != shown.mark;
                    if (held == chats_->rows.end() || now.callId != shown.callId || ringGone) {
                        qCDebug(lcMessenger) << "phone menu pick for chat" << contacts::ShortId(chatId)
                                             << "dropped: the chat or its call changed since the menu showed";
                        return;
                    }
                    if (!action.empty()) {
                        qCDebug(lcMessenger).noquote() << QLatin1StringView(action) << "asked on the phone menu of chat"
                                                       << contacts::ShortId(chatId) << "call" << shown.callId;
                        send_(action, {{QStringLiteral("call_id"), shown.callId}});
                        return;
                    }
                    const ChatEntry target = *held;
                    OpenChatToType(chatId);
                    PhoneClicked(target, globalPos);
                });
    }
    qCDebug(lcMessenger) << "phone menu of chat" << contacts::ShortId(chat.chatId) << "shown";
    menu->popup(globalPos);
}

void MessengerPage::ShowChatMenu(const QString& chatId, const QPoint& globalPos) {
    const auto chat = std::ranges::find(chats_->rows, chatId, &ChatEntry::chatId);
    if (chat == chats_->rows.end()) {
        qCDebug(lcMessenger) << "menu of chat" << chatId << ": not held; not shown";
        return;
    }
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("messengerChatMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    RoundMenu(menu);
    const bool muted = chat->notificationsMuted;
    QAction* mute = menu->addAction(ToolbarIcon(ToolIcon::BellOff, theme::Color(*theme_, theme::Role::FgPrimary)),
                                    muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
    connect(mute, &QAction::triggered, this, [this, chatId, want = !muted] {
        send_(person_actions::kMuteChat,
              {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("notifications_muted"), want}});
    });
    QAction* search = menu->addAction(ToolbarIcon(ToolIcon::Search, theme::Color(*theme_, theme::Role::FgPrimary)),
                                      QStringLiteral("Search…"));
    connect(search, &QAction::triggered, this, [this, chatId] { OpenSearch(chatId); });
    QAction* files = menu->addAction(QStringLiteral("View files…"));
    files->setObjectName(QStringLiteral("messengerViewFiles"));
    connect(files, &QAction::triggered, this, [this, chatId] { OpenFileList(chatId); });
    QAction* details = menu->addAction(ToolbarIcon(ToolIcon::Info, theme::Color(*theme_, theme::Role::FgPrimary)),
                                       QStringLiteral("Details…"));
    connect(details, &QAction::triggered, this, [this, chatId] { OpenDetails(chatId); });
    if (chat->kind == ChatKind::Direct) {
        QAction* circuit = menu->addAction(QStringLiteral("New Tor circuit"));
        connect(circuit, &QAction::triggered, this,
                [this, chatId] { send_(person_actions::kNewTorCircuit, {{QStringLiteral("chat_id"), chatId}}); });
    }
    qCDebug(lcMessenger) << "menu of chat" << chatId << "shown";
    menu->popup(globalPos);
}

void MessengerPage::CloseChat() {
    chatTab_->setCurrentWidget(landing_);
    chatView_->Show({});
    MarkOpenChat();
}

void MessengerPage::MarkOpenChat() {
    const QString open = chatTab_->currentWidget() == chatView_ ? chatView_->ChatId() : QString();
    for (int row = 0; !open.isEmpty() && row < chatModel_->rowCount(); ++row) {
        if (chatModel_->At(row).chatId == open) {
            chatList_->selectionModel()->select(chatModel_->index(row), QItemSelectionModel::ClearAndSelect);
            return;
        }
    }
    chatList_->clearSelection();
}

void MessengerPage::Open(Section section) {
    const SectionInfo& info = Info(section);
    QPointer<QWidget>& page = pages_.at(static_cast<std::size_t>(section));
    if (page.isNull()) {
        int index = 0;
        for (std::size_t before = 0; before < static_cast<std::size_t>(section); ++before) {
            index += pages_.at(before).isNull() ? 0 : 1;
        }
        page = MakePage(section);
        tabs_->InsertSection(index, page, info.glyph, QString::fromUtf8(info.title), true);
        if (section == Section::Settings) {
            tabs_->SetMarked(page, Settings()->Changed());
        }
        qCDebug(lcMessenger) << Name(info.action) << "opened at" << index;
    }
    if (section == Section::Status) {
        send_(person_actions::kOpenStatus, {});
    }
    tabs_->setCurrentWidget(page);
}

void MessengerPage::CloseShownTab() { Close(tabs_->currentIndex()); }

void MessengerPage::OpenPopup(InWindowPopup* popup, QWidget* focus) {
    popup->Open(focus);
    if (ring_->isVisible()) {
        ring_->raise();
    }
}

void MessengerPage::Close(int index) {
    const Section section = SectionAt(index);
    if (section == Section::Chat) {
        return;
    }
    if (section == Section::Details) {
        AskBeforeLeaving([this] { Drop(Section::Details); });
        return;
    }
    if (section == Section::Settings) {
        AskBeforeClosingSettings();
        return;
    }
    Drop(section);
}

void MessengerPage::Drop(Section section) {
    QPointer<QWidget>& slot = pages_.at(static_cast<std::size_t>(section));
    QWidget* page = slot;
    if (page == nullptr) {
        return;
    }
    slot = nullptr;
    tabs_->removeTab(tabs_->indexOf(page));
    page->deleteLater();
    qCDebug(lcMessenger) << Name(person_actions::kCloseTab) << Info(section).objectName;
}

QWidget* MessengerPage::MakePage(Section section) {
    if (section == Section::Settings) {
        send_(person_actions::kOpenSettings, {});
        auto* settings = new SettingsPage(store_, send_, security_);
        settings->SetTheme(*theme_);
        connect(settings, &SettingsPage::ChangedNow, this,
                [this, settings](bool changed) { tabs_->SetMarked(settings, changed); });
        connect(settings, &SettingsPage::CloseWanted, this, [this] { Drop(Section::Settings); });
        connect(settings, &SettingsPage::CopyWanted, this,
                [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
        return settings;
    }
    if (section == Section::Contacts) {
        auto* contactsTab = new ContactsTab(store_, send_);
        contactsTab->SetTheme(*theme_);
        connect(contactsTab, &ContactsTab::ChatWanted, this, &MessengerPage::OpenContactChat);
        connect(contactsTab, &ContactsTab::ShownChanged, this, &MessengerPage::FollowShownPeer);
        return contactsTab;
    }
    if (section == Section::AddContact) {
        auto* addContact = new AddContactPage(store_, send_);
        addContact->SetTheme(*theme_);
        return addContact;
    }
    if (section == Section::Status) {
        auto* statusTab = new StatusTab(store_);
        connect(statusTab, &StatusTab::ResetTorWanted, this, &MessengerPage::AskResetTor);
        connect(statusTab, &StatusTab::ExportLogsWanted, this, &MessengerPage::AskExportLogs);
        connect(statusTab, &StatusTab::SnoozeWanted, this, [this] { send_(person_actions::kSnoozeNotices, {}); });
        return statusTab;
    }
    if (section != Section::Details) {
        return EmptySection(Info(section));
    }
    auto* details = new ChatDetails(&store_->chats, &store_->settings);
    connect(details, &ChatDetails::SaveWanted, this,
            [this](const QJsonObject& args) { send_(person_actions::kSaveChatSettings, args); });
    connect(details, &ChatDetails::ClearWanted, this, [this](const QString& chatId) {
        send_(person_actions::kClearChat, {{QStringLiteral("chat_id"), chatId}});
        Drop(Section::Details);
        if (chatId == timeline_->openChat) {
            tabs_->setCurrentWidget(chatTab_);
        } else {
            OpenChat(chatId);
        }
    });
    connect(details, &ChatDetails::DeleteWanted, this, [this](const QString& chatId) {
        send_(person_actions::kDeleteChat, {{QStringLiteral("chat_id"), chatId}});
        Drop(Section::Details);
        tabs_->setCurrentWidget(chatTab_);
    });
    connect(details, &ChatDetails::Gone, this, [this] { Drop(Section::Details); });
    connect(details, &ChatDetails::CopyWanted, this,
            [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
    connect(details, &ChatDetails::ChangedNow, this, [this, details](bool changed) {
        tabs_->SetMarked(details, changed);
    });
    return details;
}

ChatDetails* MessengerPage::Details() const {
    return qobject_cast<ChatDetails*>(pages_.at(static_cast<std::size_t>(Section::Details)).data());
}

SettingsPage* MessengerPage::Settings() const {
    return qobject_cast<SettingsPage*>(pages_.at(static_cast<std::size_t>(Section::Settings)).data());
}

ContactsTab* MessengerPage::Contacts() const {
    return qobject_cast<ContactsTab*>(pages_.at(static_cast<std::size_t>(Section::Contacts)).data());
}

bool MessengerPage::ContactChatOpen(const QString& peerId) const {
    const ChatEntry* chat = contacts::ChatOf(*store_, peerId);
    return chat != nullptr && !timeline_->openChat.isEmpty() && chat->chatId == timeline_->openChat;
}

void MessengerPage::OpenContactChat(const QString& peerId) {
    chatAskedFor_.clear();
    if (ContactChatOpen(peerId)) {
        tabs_->setCurrentWidget(chatTab_);
        return;
    }
    if (!peerId.isEmpty() && store_->contacts.opening == peerId) {
        chatAskedFor_ = peerId;
    }
}

void MessengerPage::OpenDetails(const QString& chatId) {
    if (std::ranges::find(chats_->rows, chatId, &ChatEntry::chatId) == chats_->rows.end()) {
        qCDebug(lcMessenger) << "details of chat" << chatId << ": not held; not shown";
        return;
    }
    const ChatDetails* shown = Details();
    const auto show = [this, chatId] {
        Open(Section::Details);
        if (ChatDetails* details = Details()) {
            details->Show(chatId);
        }
        FollowShownPeer();
    };
    if (shown != nullptr && shown->ChatId() != chatId) {
        AskBeforeLeaving(show);
        return;
    }
    show();
}

MessengerPage::Section MessengerPage::SectionAt(int index) const {
    const QWidget* page = tabs_->widget(index);
    if (page == nullptr) {
        return Section::Chat;
    }
    for (const SectionInfo& info : kSections) {
        if (pages_.at(static_cast<std::size_t>(info.section)) == page) {
            return info.section;
        }
    }
    return Section::Chat;
}

void MessengerPage::FollowShownTab() {
    const Section shown = SectionAt(tabs_->currentIndex());
    closeTab_->setEnabled(shown != Section::Chat);
    for (const SectionInfo& info : kSections) {
        QToolButton* button = sectionButtons_.at(static_cast<std::size_t>(info.section));
        if (button != nullptr) {
            button->setChecked(info.section == shown);
        }
    }
    FollowFresh();
    qCDebug(lcMessenger) << Name(person_actions::kSwitchTab) << Info(shown).objectName;
    QTimer::singleShot(0, this, &MessengerPage::SendShownTab);
    if (lastSection_ != shown) {
        lastSection_ = shown;
        shownPeerDue_ = true;
    }
    FollowShownPeer();
}

QString MessengerPage::ShownPeer() const {
    const Section shown = SectionAt(tabs_->currentIndex());
    const ChatDetails* details = shown == Section::Details ? Details() : nullptr;
    if ((shown == Section::Chat && chatTab_->currentWidget() == chatView_) || details != nullptr) {
        const QString& chatId = details != nullptr ? details->ChatId() : chatView_->ChatId();
        const auto found = std::ranges::find_if(
            store_->chats.rows, [&chatId](const ChatEntry& chat) { return chat.chatId == chatId; });
        return chatId.isEmpty() || found == store_->chats.rows.end() ? QString() : found->peerId;
    }
    if (shown == Section::Contacts) {
        const ContactsTab* contactsTab = Contacts();
        const ContactPage* page = contactsTab != nullptr ? contactsTab->ShownPage() : nullptr;
        return page != nullptr ? page->PeerId() : QString();
    }
    return {};
}

void MessengerPage::FollowShownPeer() {
    light_->update();
    QTimer::singleShot(0, this, &MessengerPage::SendShownPeer);
}

void MessengerPage::SendShownPeer() {
    const QString peerId = ShownPeer();
    if (!shownPeerDue_ && peerId == store_->status.shownPeer) {
        return;
    }
    qCDebug(lcMessenger) << "shown_peer" << (shownPeerDue_ ? "due" : "changed");
    shownPeerDue_ = false;
    send_(person_actions::kShownPeer, {{QStringLiteral("peer_id"), peerId}});
}

void MessengerPage::SendBottom(const QString& chatId, bool atBottom) {
    if (chatId.isEmpty() || chatId != timeline_->openChat || atBottom == timeline_->gate.atBottom) {
        return;
    }
    send_(atBottom ? person_actions::kScrollToBottom : person_actions::kScrollUp,
          {{QStringLiteral("chat_id"), chatId}});
}

void MessengerPage::SendShownTab() {
    const Section shown = SectionAt(tabs_->currentIndex());
    if ((shown == Section::Chat) == timeline_->gate.chatTabShown) {
        return;
    }
    const std::string_view word = Info(shown).word;
    send_(person_actions::kSwitchTab, {{QStringLiteral("section"), QLatin1StringView(word.data(), static_cast<qsizetype>(word.size()))}});
}

void MessengerPage::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    tabs_->SetTheme(theme);
    light_->SetTheme(theme);
    chatRows_->SetTheme(theme);
    ring_->SetTheme(theme);
    chatView_->SetTheme(theme);
    for (InWindowPopup* popup : findChildren<InWindowPopup*>()) {
        popup->SetTheme(theme);
    }
    if (ContactsTab* contactsTab = Contacts()) {
        contactsTab->SetTheme(theme);
    }
    if (AddContactPage* addContact = AddContact()) {
        addContact->SetTheme(theme);
    }
    if (SettingsPage* settings = Settings()) {
        settings->SetTheme(theme);
    }
    if (QToolButton* contacts = sectionButtons_.at(static_cast<std::size_t>(Section::Contacts))) {
        contacts->setProperty("fresh", false);
    }
    FollowFresh();
}

void MessengerPage::FollowInvites() {
    if (AddContactPage* addContact = AddContact()) {
        addContact->Follow();
    }
    if (ContactsTab* contactsTab = Contacts()) {
        contactsTab->Follow();
    }
}

AddContactPage* MessengerPage::AddContact() const {
    return qobject_cast<AddContactPage*>(pages_.at(static_cast<std::size_t>(Section::AddContact)).data());
}

void MessengerPage::FollowFresh() {
    QToolButton* button = sectionButtons_.at(static_cast<std::size_t>(Section::Contacts));
    if (button == nullptr) {
        return;
    }
    const ContactsPart& contacts = store_->contacts;
    const bool held = std::ranges::any_of(contacts.rows,
                                          [&contacts](const PeerEntry& peer) { return contacts.fresh.contains(peer.id); });
    const bool green = held && SectionAt(tabs_->currentIndex()) != Section::Contacts;
    if (button->property("fresh").toBool() == green) {
        return;
    }
    button->setProperty("fresh", green);
    button->setIcon(green ? ToolbarIcon(ToolIcon::Person, theme::Color(*theme_, theme::Role::FgFresh))
                          : ToolbarIcon(ToolIcon::Person));
    qCDebug(lcMessenger) << "the Contacts icon fresh:" << green;
}

}  
