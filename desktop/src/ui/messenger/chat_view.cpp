
#include "src/ui/messenger/chat_view.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDialog>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QLoggingCategory>
#include <QMenu>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QSet>
#include <QStringList>
#include <QStyle>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <cmath>
#include <optional>
#include <utility>

#include "src/core/chat_search.h"
#include "src/core/clipboard.h"
#include "src/core/copy_text.h"
#include "src/core/events_map.h"
#include "src/core/files.h"
#include "src/core/store.h"
#include "src/core/timeline.h"
#include "src/ui/messenger/bubble_menu.h"
#include "src/ui/messenger/bubble_selector.h"
#include "src/ui/messenger/chat_header.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/messenger/in_window_popup.h"
#include "src/ui/messenger/search_bar.h"
#include "src/ui/messenger/timeline_list.h"
#include "src/ui/messenger/video_call_view.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcChatView, "haoma.messenger.timeline")

constexpr int kJumpSize = 40;
constexpr int kJumpMargin = 12;
constexpr int kJumpIcon = 24;
constexpr qreal kBlinkGone = 0.3;
constexpr qreal kBlinkBack = 0.45;

QLatin1StringView Name(std::string_view action) { return {action.data(), static_cast<qsizetype>(action.size())}; }

const TimelineRow* HeldRow(const TimelinePart& part, const ChatView::RowAt& at) {
    const auto chat = part.chats.constFind(at.chatId);
    if (chat == part.chats.cend() || at.msgId.isEmpty()) {
        return nullptr;
    }
    const auto row = std::ranges::find(chat->rows, at.msgId, &TimelineRow::msgId);
    return row == chat->rows.cend() ? nullptr : &*row;
}

}  

ChatView::ChatView(const ChatsPart* chats, const ContactsPart* contacts, const TimelinePart* timeline,
                   const DraftsPart* drafts, const CallsPart* calls, QWidget* parent)
    : QWidget(parent),
      timeline_(timeline),
      drafts_(drafts),
      calls_(calls),
      body_(new QStackedWidget),
      chatBody_(new QWidget),
      video_(new VideoCallView(calls)),
      header_(new ChatHeader(chats, contacts, calls)),
      search_(new SearchBar),
      model_(new TimelineModel(timeline, this)),
      list_(new QListView),
      bubbles_(new BubbleDelegate(model_, list_, list_)),
      jump_(new QToolButton(this)),
      compose_(new ComposeBar),
      theme_(&theme::DefaultTheme()),
      pulse_(new QVariantAnimation(this)),
      selector_(new BubbleSelector(list_->viewport())),
      inViewLater_(new QTimer(this)) {
    setObjectName(QStringLiteral("messengerChatView"));
    list_->setObjectName(QStringLiteral("messengerTimeline"));
    list_->setAccessibleName(QStringLiteral("Messages"));
    list_->setModel(model_);
    list_->setItemDelegate(bubbles_);
    list_->setSelectionMode(QAbstractItemView::NoSelection);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setWordWrap(true);
    list_->setResizeMode(QListView::Adjust);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(header_);
    layout->addWidget(body_, 1);
    auto* chatLayout = new QVBoxLayout(chatBody_);
    chatLayout->setContentsMargins(0, 0, 0, 0);
    chatLayout->setSpacing(0);
    chatLayout->addWidget(search_);
    chatLayout->addWidget(list_, 1);
    chatLayout->addWidget(compose_);
    jump_->setParent(chatBody_);
    body_->addWidget(chatBody_);
    body_->addWidget(video_);
    connect(header_, &ChatHeader::VideoWanted, this, &ChatView::ShowVideo);
    connect(video_, &VideoCallView::MinimizeWanted, this, &ChatView::Minimize);
    connect(header_, &ChatHeader::MenuWanted, this, &ChatView::MenuWanted);
    connect(header_, &ChatHeader::SearchWanted, this, &ChatView::SearchWanted);
    connect(header_, &ChatHeader::DetailsWanted, this, &ChatView::DetailsWanted);
    connect(header_, &ChatHeader::CallWanted, this, &ChatView::CallWanted);
    connect(header_, &ChatHeader::HangUpWanted, this, &ChatView::HangUpWanted);
    connect(header_, &ChatHeader::MuteWanted, this, &ChatView::MuteWanted);
    connect(header_, &ChatHeader::CameraWanted, this, &ChatView::CameraWanted);
    connect(header_, &ChatHeader::AudioRouteWanted, this, &ChatView::AudioRouteWanted);
    connect(header_, &ChatHeader::AnswerWanted, this, &ChatView::AnswerWanted);
    connect(header_, &ChatHeader::AudioVolumeWanted, this, &ChatView::AudioVolumeWanted);
    connect(header_, &ChatHeader::SoundLevelsWanted, this, &ChatView::SoundLevelsWanted);
    connect(header_, &ChatHeader::OpenChatWanted, this, &ChatView::OpenChatWanted);
    search_->hide();
    connect(search_, &SearchBar::Searched, this,
            [this](const QString& query, int delta) { emit Searched(ChatId(), query, delta); });
    connect(search_, &SearchBar::Closed, this, [this] { emit SearchClosed(ChatId()); });
    connect(compose_, &ComposeBar::Typed, this, [this](const QString& text) { emit Typed(ChatId(), text); });
    connect(compose_, &ComposeBar::SendWanted, this, [this](const QString& text) {
        JumpToLatest();
        emit SendWanted(ChatId(), text);
    });
    connect(compose_, &ComposeBar::AttachWanted, this, [this] { emit AttachWanted(ChatId()); });
    connect(compose_, &ComposeBar::FilePasted, this, [this](const QString& path) { emit FilePasted(ChatId(), path); });
    connect(compose_, &ComposeBar::ImagePasted, this,
            [this](const QImage& image) { emit ImagePasted(ChatId(), image); });
    connect(compose_, &ComposeBar::ReactPicked, this, &ChatView::React);
    connect(compose_, &ComposeBar::ReplyCancelWanted, this, [this] { emit ReplyCancelWanted(ChatId()); });
    connect(compose_, &ComposeBar::EditCancelWanted, this, [this] { emit EditCancelWanted(ChatId()); });
    connect(compose_, &ComposeBar::SaveWanted, this, [this](const QString& text) {
        if (drafts_->edit) {
            emit EditSaveWanted({.chatId = drafts_->edit->chatId, .msgId = drafts_->edit->msgId, .text = text});
        }
    });
    connect(compose_, &ComposeBar::LastEditWanted, this, [this] {
        const QString msgId = LastEditable();
        qCDebug(lcChatView) << "up in the empty box: last row to edit" << (msgId.isEmpty() ? QStringLiteral("none") : msgId);
        if (!msgId.isEmpty()) {
            emit EditWanted(ChatId(), msgId);
        }
    });

    pulse_->setKeyValueAt(0, 1.0);
    pulse_->setKeyValueAt(kBlinkGone, 0.0);
    pulse_->setKeyValueAt(kBlinkBack, 1.0);
    pulse_->setKeyValueAt(1, 0.0);
    pulse_->setDuration(static_cast<int>(kPulseTime.count()));
    connect(pulse_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        bubbles_->SetPulse(bubbles_->PulseKey(), value.toReal());
        list_->viewport()->update();
    });
    connect(pulse_, &QVariantAnimation::finished, this, [this] {
        bubbles_->SetPulse({}, 0);
        list_->viewport()->update();
    });

    jump_->setObjectName(QStringLiteral("messengerJumpToLatest"));
    jump_->setToolTip(QStringLiteral("Jump to latest"));
    jump_->setAccessibleName(QStringLiteral("Jump to latest"));
    jump_->setFixedSize(kJumpSize, kJumpSize);
    jump_->setIconSize(QSize(kJumpIcon, kJumpIcon));
    jump_->setFocusPolicy(Qt::NoFocus);
    jump_->hide();
    connect(jump_, &QToolButton::clicked, this, &ChatView::JumpToLatest);

    const QScrollBar* bar = list_->verticalScrollBar();
    connect(bar, &QScrollBar::valueChanged, this, &ChatView::FollowScroll);
    connect(bar, &QScrollBar::rangeChanged, this, &ChatView::FollowRange);
    inViewLater_->setSingleShot(true);
    inViewLater_->setInterval(0);
    connect(inViewLater_, &QTimer::timeout, this, &ChatView::ReportInView);
    list_->installEventFilter(this);
    list_->viewport()->installEventFilter(this);
    list_->viewport()->setMouseTracking(true);
    connect(selector_, &BubbleSelector::Selected, this, [this](const QString& key, int start, int end) {
        const qsizetype row = model_->Keys().indexOf(key);
        const QString text = row < 0 ? QString() : bubbles_->CopyText(static_cast<int>(row));
        SetSelected({.key = key, .start = start, .end = end, .text = text});
    });
    connect(selector_, &BubbleSelector::LinkClicked, this, &ChatView::LinkClicked);
    connect(selector_, &BubbleSelector::CopyWanted, this, &ChatView::CopySelected);
    connect(selector_, &BubbleSelector::MenuWanted, this, [this](const QPoint& pos, const QPoint& globalPos) {
        ShowBubbleMenu({.pos = selector_->mapToParent(pos), .globalPos = globalPos});
    });
    connect(selector_, &BubbleSelector::ScrollKey, this, &ChatView::ScrollByKey);
    focusFollow_ = connect(qApp, &QApplication::focusChanged, this, [this](QWidget*  , QWidget* now) {
        if (!selected_.key.isEmpty() && CopyRoute::Of(now) != nullptr) {
            qCDebug(lcChatView) << "a text field took the focus; the selected part cleared";
            selector_->Select(0, 0);
            SetSelected({});
        }
    });
    connect(compose_, &ComposeBar::CopyWanted, this, [this](const QString& text) { emit CopyWanted(text, {}); });
    connect(search_, &SearchBar::CopyWanted, this, [this](const QString& text) { emit CopyWanted(text, {}); });
    SetUnseen(false);
}

ChatView::~ChatView() { disconnect(focusFollow_); }

const QString& ChatView::ChatId() const { return model_->ChatId(); }

void ChatView::FollowChats() {
    header_->Follow();
    FollowVideo();
}

void ChatView::SetFrom(const QString& text, const QString& state) { compose_->SetFrom(text, state); }

void ChatView::FocusMessageBox() {
    if (InWindowPopup::Covers(this)) {
        return;
    }
    if (VideoShown()) {
        video_->setFocus();
        return;
    }
    compose_->FocusText();
}

void ChatView::Show(const QString& chatId) {
    if (chatId != ChatId()) {
        compose_->ClosePicker();
        compose_->SetText(drafts_->messages.value(chatId));
        delete ghost_.data();
        ShowChat();
    }
    following_ = true;
    olderWantedAt_ = -1;
    shownInViewChat_.clear();
    shownInView_.clear();
    inViewLater_->start();
    header_->Show(chatId);
    model_->Show(chatId);
    FollowDrafts();
    list_->doItemsLayout();
    list_->scrollToBottom();
    following_ = false;
    stuck_ = true;
    SetUnseen(false);
    jump_->hide();
    qCDebug(lcChatView) << Name(person_actions::kSelectChat) << "rows" << model_->rowCount();
    FollowSelected();
    PlaceSelector();
    FollowSearch();
    FollowVideo();
    emit BottomSeen(ChatId(), stuck_ && !VideoShown());
}

void ChatView::Follow() {
    QScrollBar* bar = list_->verticalScrollBar();
    const bool stuck = stuck_ && !VideoShown();
    Before before{.keys = model_->Keys(), .textsOut = model_->TextsOut()};
    SaveAnchor();
    following_ = true;
    if (!model_->Follow()) {
        following_ = false;
        FollowSearch();
        emit BottomSeen(ChatId(), stuck_ && !VideoShown());
        return;
    }
    list_->doItemsLayout();
    const bool lost = !stuck && FindAnchor().first < 0;
    if (stuck || lost) {
        bar->setValue(bar->maximum());
    } else {
        RestoreAnchor();
    }
    following_ = false;
    const bool below = NewRowAfter(std::move(before));
    qCDebug(lcChatView) << "rows" << model_->rowCount() << "new below" << below << "near bottom" << stuck << "lost"
                        << lost;
    if (below && !stuck && !lost) {
        SetUnseen(true);
    }
    FollowSelected();
    FollowScroll();
    FollowSearch();
}

void ChatView::FollowReplyMiss() {
    if (original_ != nullptr && original_->ChatId() != ChatId()) {
        qCDebug(lcChatView) << "original message closed: chat" << original_->ChatId() << "no longer shown";
        original_->close();
    } else if (original_ != nullptr && original_->isVisible()) {
        const TimelineRow* reply =
            HeldRow(*timeline_, {.chatId = original_->ChatId(), .msgId = original_->ReplyMsgId()});
        if (reply == nullptr || reply->deletedAt > 0) {
            qCDebug(lcChatView) << "original message closed: reply row" << original_->ReplyMsgId() << "gone";
            disconnect(original_, &QDialog::finished, this, nullptr);
            original_->close();
        }
    }
    const ReplyMiss& miss = timeline_->replyMiss;
    if (miss.count == missCount_) {
        return;
    }
    missCount_ = miss.count;
    const std::optional<ChipClick> clicked = std::exchange(chipClicked_, std::nullopt);
    if (miss.count == 0 || ChatId().isEmpty() || miss.chatId != ChatId() || !clicked ||
        clicked->chatId != miss.chatId || clicked->msgId != miss.msgId) {
        qCDebug(lcChatView) << "reply miss" << miss.count << "in chat" << miss.chatId
                            << "not for a chip clicked in the shown chat; nothing shown";
        return;
    }
    if (original_ != nullptr) {
        original_->close();
    }
    original_ = new OriginalMessage({.chatId = miss.chatId, .replyMsgId = clicked->replyMsgId, .text = clicked->quote},
                                    this);
    connect(original_, &QDialog::finished, this, [this, chatId = miss.chatId] {
        if (chatId != ChatId()) {
            return;
        }
        window()->activateWindow();
        FocusMessageBox();
    });
    qCDebug(lcChatView) << "reply to" << miss.msgId << "not found; original message shows";
    original_->open();
}

void ChatView::FollowSearch() {
    FollowReplyMiss();
    FollowDeleting();
    FollowReacting();
    const std::optional<ChatSearch>& search = timeline_->search;
    const bool ours = search && !ChatId().isEmpty() && search->chatId == ChatId();
    const bool jump = ours && chat_search::Jump(*search);
    if (!ours) {
        landedCount_ = 0;
    }
    if (!ours || jump) {
        if (!search_->isHidden()) {
            const QWidget* focus = QApplication::focusWidget();
            const bool hadFocus = focus != nullptr && search_->isAncestorOf(focus);
            search_->hide();
            qCDebug(lcChatView) << "search bar hidden";
            if (hadFocus) {
                compose_->FocusText();
            }
        }
    }
    if (!ours) {
        return;
    }
    if (!jump && search_->isHidden()) {
        ShowChat();
        search_->Clear();
        landedCount_ = search->targetCount;
        search_->show();
        qCDebug(lcChatView) << "search bar shown";
    }
    if (!jump) {
        search_->Follow(*search);
    }
    if (search->target.isEmpty() || search->targetCount == landedCount_) {
        return;
    }
    const qsizetype row = model_->Keys().indexOf(TimelineModel::MsgKey(search->target));
    if (row < 0) {
        qCDebug(lcChatView) << "search match not in the view yet";
        return;
    }
    landedCount_ = search->targetCount;
    Land(row);
}

bool ChatView::ShowCallWords(const CallError& error) {
    return header_->ShowCallWords(error);
}

void ChatView::ShowPeaks(const AudioPeaks& peaks) { header_->ShowPeaks(peaks); }

void ChatView::CloseDialogs() {
    header_->ClosePopup();
    if (deleting_ != nullptr) {
        disconnect(deleting_, nullptr, this, nullptr);
        deleting_->close();
        qCDebug(lcChatView) << "delete message closed for a lock; nothing sent";
    }
    if (original_ == nullptr) {
        return;
    }
    disconnect(original_, &QDialog::finished, this, nullptr);
    original_->close();
    qCDebug(lcChatView) << "original message closed for a lock";
}

void ChatView::FollowReacting() {
    const std::optional<send::ReactPick>& to = compose_->ReactingTo();
    if (!to) {
        return;
    }
    const TimelineRow* held = HeldRow(*timeline_, {.chatId = to->chatId, .msgId = to->msgId});
    if (to->chatId == ChatId() && held != nullptr && CanReact(*held)) {
        return;
    }
    qCDebug(lcChatView) << "emoji picker closed: row" << to->msgId << "can no longer take a reaction";
    compose_->ClosePicker();
}

void ChatView::FollowDeleting() {
    if (deleting_ == nullptr) {
        return;
    }
    if (deleting_->ChatId() == ChatId()) {
        const TimelineRow* held = HeldRow(*timeline_, {.chatId = deleting_->ChatId(), .msgId = deleting_->MsgId()});
        if (held != nullptr && held->deletedAt <= 0) {
            return;
        }
        qCDebug(lcChatView) << "delete message closed: row" << deleting_->MsgId() << "gone; nothing sent";
    } else {
        qCDebug(lcChatView) << "delete message closed: chat" << deleting_->ChatId() << "no longer shown; nothing sent";
    }
    disconnect(deleting_, nullptr, this, nullptr);
    deleting_->close();
}

void ChatView::AskDelete(const RowAt& at) {
    const TimelineRow* shown = HeldRow(*timeline_, at);
    if (at.chatId != ChatId() || shown == nullptr) {
        qCDebug(lcChatView) << "delete of" << at.msgId << ": row or chat no longer shown; no dialog";
        return;
    }
    if (deleting_ != nullptr) {
        disconnect(deleting_, nullptr, this, nullptr);
        deleting_->close();
    }
    std::optional<QString> fileName;
    if (shown->kind == kKindFile) {
        fileName = shown->body.value(QLatin1StringView("name")).toString();
    }
    deleting_ = new DeleteMessage({.chatId = at.chatId,
                                   .msgId = at.msgId,
                                   .text = shown->body.value(QLatin1StringView("text")).toString(),
                                   .fileName = fileName},
                                  this);
    connect(deleting_, &DeleteMessage::Confirmed, this,
            [this](const QString& chatId, const QString& msgId) { ConfirmDelete({.chatId = chatId, .msgId = msgId}); });
    connect(deleting_, &QDialog::finished, this, [this, chatId = at.chatId] {
        if (chatId != ChatId()) {
            return;
        }
        window()->activateWindow();
        FocusMessageBox();
    });
    qCDebug(lcChatView) << "delete message asks for" << at.msgId;
    deleting_->open();
}

void ChatView::ConfirmDelete(const RowAt& at) {
    const TimelineRow* held = HeldRow(*timeline_, at);
    if (at.chatId != ChatId() || held == nullptr || !CanDelete(*held, QDateTime::currentSecsSinceEpoch())) {
        qCDebug(lcChatView) << "delete of" << at.msgId << "refused here at confirm; nothing sent";
        return;
    }
    qCDebug(lcChatView) << "delete of" << at.msgId << "confirmed";
    emit DeleteWanted(at.chatId, at.msgId);
}

void ChatView::FollowDrafts() {
    const auto staged = drafts_->replies.constFind(ChatId());
    compose_->SetReply(ChatId().isEmpty() || staged == drafts_->replies.cend() ? std::nullopt
                                                                              : std::optional<QString>(staged->text));
    const std::optional<OpenEdit>& edit = drafts_->edit;
    std::optional<ComposeBar::EditShown> shown;
    QString key;
    QString msgId;
    QString text = drafts_->messages.value(ChatId());
    if (edit && !ChatId().isEmpty() && edit->chatId == ChatId()) {
        shown = ComposeBar::EditShown{.before = edit->before, .refused = edit->refused, .saving = edit->saving};
        key = edit->chatId + QLatin1Char('/') + edit->msgId;
        msgId = edit->msgId;
        text = edit->text;
    }
    compose_->SetEdit(shown);
    if (key == shownEdit_) {
        return;
    }
    shownEdit_ = key;
    qCDebug(lcChatView) << (key.isEmpty() ? "the box holds the draft again" : "the box edits row") << msgId;
    compose_->SetText(text);
}

QString ChatView::LastEditable() const {
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    for (int row = model_->rowCount() - 1; row >= 0; --row) {
        if (CanEdit(model_->At(row), now)) {
            return model_->At(row).msgId;
        }
    }
    return {};
}

void ChatView::Land(qsizetype row) {
    const QModelIndex index = model_->index(static_cast<int>(row), 0);
    list_->doItemsLayout();
    const bool tall = list_->visualRect(index).height() > list_->viewport()->height();
    list_->scrollTo(index, tall ? QAbstractItemView::PositionAtTop : QAbstractItemView::PositionAtCenter);
    qCDebug(lcChatView) << "search match landed, row" << row << "tall" << tall;
    pulse_->stop();
    bubbles_->SetPulse(model_->Keys().at(row), 1);
    pulse_->start();
    list_->viewport()->update();
}

void ChatView::FocusSearch() {
    ShowChat();
    if (!search_->isHidden()) {
        search_->FocusField();
    }
}

QString ChatView::PulseKey() const { return bubbles_->Pulse() > 0 ? bubbles_->PulseKey() : QString(); }

bool ChatView::NewRowAfter(Before before) const {
    const QStringList& keys = model_->Keys();
    const auto [row, anchor] = FindAnchor();
    const qsizetype top = anchor == 0 ? row : row - 1;
    QSet<QString> known;
    for (const QString& key : before.keys) {
        known.insert(model_->KeyNow(key));
    }
    for (qsizetype next = top + 1; next < keys.size(); ++next) {
        if (known.contains(keys.at(next))) {
            continue;
        }
        const TimelineRow& newRow = model_->At(static_cast<int>(next));
        const QString text = newRow.body.value(QLatin1StringView("text")).toString();
        if (newRow.direction == kDirectionOut && before.textsOut.removeOne(text)) {
            continue;
        }
        return true;
    }
    return false;
}

bool ChatView::NearBottom() const {
    const QScrollBar* bar = list_->verticalScrollBar();
    return bar->maximum() - bar->value() <= BubbleDelegate::OneLineHeight(list_->font()) / 2;
}

void ChatView::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    header_->SetTheme(theme);
    search_->SetTheme(theme);
    bubbles_->SetTheme(theme);
    compose_->SetTheme(theme);
    video_->SetTheme(theme);
    SetUnseen(unseen_);
    PlaceSelector();
}

void ChatView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    PlaceJump();
    inViewLater_->start();
}

void ChatView::SetImages(const QHash<QString, QImage>* images) { bubbles_->SetImages(images); }

void ChatView::FollowScroll() {
    PlaceSelector();
    if (following_) {
        return;
    }
    stuck_ = NearBottom();
    SaveAnchor();
    if (stuck_ && unseen_) {
        SetUnseen(false);
    }
    jump_->setVisible(!stuck_);
    FollowTop();
    inViewLater_->start();
    emit BottomSeen(ChatId(), stuck_ && !VideoShown());
}

void ChatView::FollowTop() {
    const int rows = model_->rowCount();
    if (rows == 0 || list_->verticalScrollBar()->value() >= list_->viewport()->height()) {
        olderWantedAt_ = -1;
        return;
    }
    if (olderWantedAt_ == rows) {
        return;
    }
    olderWantedAt_ = rows;
    qCDebug(lcChatView) << Name(person_actions::kLoadOlder) << "rows" << rows;
    emit OlderWanted(ChatId());
}

void ChatView::FollowRange() {
    PlaceJump();
    if (following_) {
        return;
    }
    if (stuck_) {
        list_->scrollToBottom();
    } else {
        following_ = true;
        RestoreAnchor();
        following_ = false;
    }
    FollowScroll();
}

void ChatView::SaveAnchor() {
    const QModelIndex top = list_->indexAt(QPoint(0, 0));
    for (std::size_t i = 0; i < anchors_.size(); ++i) {
        const QModelIndex index = top.isValid() ? model_->index(top.row() + static_cast<int>(i), 0) : QModelIndex();
        anchors_.at(i) = index.isValid() ? Anchor{model_->Keys().at(index.row()), list_->visualRect(index).top()}
                                         : Anchor{};
    }
}

std::pair<qsizetype, std::size_t> ChatView::FindAnchor() const {
    for (std::size_t i = 0; i < anchors_.size(); ++i) {
        const QString& key = anchors_.at(i).key;
        const qsizetype row = key.isEmpty() ? -1 : model_->Keys().indexOf(model_->KeyNow(key));
        if (row >= 0) {
            return {row, i};
        }
    }
    return {-1, 0};
}

void ChatView::RestoreAnchor() {
    const auto [row, anchor] = FindAnchor();
    if (row < 0) {
        return;
    }
    const QRect rect = list_->visualRect(model_->index(static_cast<int>(row), 0));
    QScrollBar* bar = list_->verticalScrollBar();
    bar->setValue(bar->value() + rect.top() - anchors_.at(anchor).top);
}

bool ChatView::eventFilter(QObject* watched, QEvent* event) {
    if (watched == list_->viewport() && event->type() == QEvent::Resize) {
        PlaceJump();
        PlaceSelector();
    }
    if (watched == list_ && event->type() == QEvent::FontChange) {
        PlaceSelector();
    }
    if (watched == list_->viewport() && FollowSelectorMouse(event)) {
        return true;
    }
    if (watched == list_->viewport() && FollowLinkMouse(event)) {
        return true;
    }
    const auto* key = watched == list_ ? dynamic_cast<const QKeyEvent*>(event) : nullptr;
    if (key != nullptr && event->type() == QEvent::KeyPress && ScrollByKey(key->key())) {
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

bool ChatView::ScrollByKey(int key) {
    QScrollBar* bar = list_->verticalScrollBar();
    switch (key) {
        case Qt::Key_Up:
            bar->triggerAction(QAbstractSlider::SliderSingleStepSub);
            return true;
        case Qt::Key_Down:
            bar->triggerAction(QAbstractSlider::SliderSingleStepAdd);
            return true;
        case Qt::Key_PageUp:
            bar->triggerAction(QAbstractSlider::SliderPageStepSub);
            return true;
        case Qt::Key_PageDown:
            bar->triggerAction(QAbstractSlider::SliderPageStepAdd);
            return true;
        case Qt::Key_Home:
            bar->triggerAction(QAbstractSlider::SliderToMinimum);
            return true;
        case Qt::Key_End:
            bar->triggerAction(QAbstractSlider::SliderToMaximum);
            return true;
        default:
            return false;
    }
}

void ChatView::SetUnseen(bool unseen) {
    if (unseen && !unseen_) {
        qCDebug(lcChatView) << "a row came below the view";
    }
    unseen_ = unseen;
    jump_->setProperty("unseen", unseen);
    jump_->style()->unpolish(jump_);
    jump_->style()->polish(jump_);
    jump_->setIcon(ToolbarIcon(ToolIcon::ArrowDown,
                               theme::Color(*theme_, unseen ? theme::Role::FgOnStatus : theme::Role::FgPrimary)));
}

void ChatView::PlaceJump() {
    const QWidget* viewport = list_->viewport();
    const QPoint corner = viewport->mapTo(chatBody_, QPoint(viewport->width(), viewport->height()));
    jump_->move(corner.x() - kJumpSize - kJumpMargin, corner.y() - kJumpSize - kJumpMargin);
    jump_->raise();
}

void ChatView::JumpToLatest() {
    qCDebug(lcChatView) << "jump to latest";
    list_->scrollToBottom();
}

QString ChatView::LinkAt(const QPoint& pos) const {
    const QModelIndex index = list_->indexAt(pos);
    if (!index.isValid()) {
        return {};
    }
    const QRect rect = list_->visualRect(index);
    return bubbles_->LinkAt(list_->font(), index.row(), pos - rect.topLeft());
}

QString ChatView::ChipAt(const QPoint& pos) const {
    const QModelIndex index = list_->indexAt(pos);
    if (!index.isValid()) {
        return {};
    }
    const QRect rect = list_->visualRect(index);
    return bubbles_->ChipAt(list_->font(), index.row(), pos - rect.topLeft());
}

std::optional<send::ReactPick> ChatView::PillAt(const QPoint& pos) const {
    const QModelIndex index = list_->indexAt(pos);
    if (!index.isValid()) {
        return std::nullopt;
    }
    const QRect rect = list_->visualRect(index);
    const QString emoji = bubbles_->PillAt(list_->font(), index.row(), pos - rect.topLeft());
    if (emoji.isEmpty()) {
        return std::nullopt;
    }
    return send::ReactPick{.chatId = ChatId(), .msgId = model_->At(index.row()).msgId, .emoji = emoji};
}

void ChatView::React(const send::ReactPick& pick) {
    const TimelineRow* held = HeldRow(*timeline_, {.chatId = pick.chatId, .msgId = pick.msgId});
    if (pick.chatId != ChatId() || held == nullptr || !CanReact(*held)) {
        qCDebug(lcChatView) << "reaction on" << pick.msgId << "refused here; nothing sent";
        return;
    }
    qCDebug(lcChatView) << "reaction on" << pick.msgId;
    emit ReactWanted(pick);
}

bool ChatView::FollowLinkMouse(QEvent* event) {
    if (event->type() == QEvent::Leave) {
        list_->viewport()->unsetCursor();
        return false;
    }
    const auto* mouse = dynamic_cast<const QMouseEvent*>(event);
    if (mouse == nullptr) {
        return false;
    }
    const QPoint pos = mouse->position().toPoint();
    switch (event->type()) {
        case QEvent::MouseMove:
            if (LinkAt(pos).isEmpty() && ChipAt(pos).isEmpty() && !PillAt(pos) && ImageAt(pos).isEmpty()) {
                list_->viewport()->unsetCursor();
            } else {
                list_->viewport()->setCursor(Qt::PointingHandCursor);
            }
            return false;
        case QEvent::MouseButtonPress:
            pressedLink_ = mouse->button() == Qt::LeftButton ? LinkAt(pos) : QString();
            pressedChip_ = mouse->button() == Qt::LeftButton ? ChipAt(pos) : QString();
            pressedPill_ = mouse->button() == Qt::LeftButton ? PillAt(pos) : std::nullopt;
            pressedImage_ = mouse->button() == Qt::LeftButton ? ImageAt(pos) : QString();
            return false;
        case QEvent::MouseButtonRelease: {
            const QString pressed = std::exchange(pressedLink_, QString());
            const QString chip = std::exchange(pressedChip_, QString());
            const std::optional<send::ReactPick> pill = std::exchange(pressedPill_, std::nullopt);
            if (const QString image = std::exchange(pressedImage_, QString());
                mouse->button() == Qt::LeftButton && !image.isEmpty() && ImageAt(pos) == image) {
                qCDebug(lcChatView) << "picture clicked on" << image;
                emit ImageClicked(ChatId(), image);
                return true;
            }
            if (const std::optional<send::ReactPick> released = PillAt(pos);
                mouse->button() == Qt::LeftButton && pill && released && released->msgId == pill->msgId &&
                released->emoji == pill->emoji) {
                qCDebug(lcChatView) << "reaction pill clicked on" << pill->msgId;
                React(*pill);
                return true;
            }
            if (mouse->button() == Qt::LeftButton && !chip.isEmpty() && ChipAt(pos) == chip) {
                qCDebug(lcChatView) << "reply chip clicked; open reply to" << chip;
                const TimelineRow& row = model_->At(list_->indexAt(pos).row());
                const QJsonObject reply = row.body.value(QLatin1StringView("reply_to")).toObject();
                chipClicked_ = ChipClick{.chatId = ChatId(),
                                         .msgId = chip,
                                         .replyMsgId = row.msgId,
                                         .quote = reply.value(QLatin1StringView("text")).toString()};
                emit ReplyChipClicked(ChatId(), chip);
                return true;
            }
            if (mouse->button() != Qt::LeftButton || pressed.isEmpty() || LinkAt(pos) != pressed) {
                return false;
            }
            qCDebug(lcChatView) << "a link clicked";
            emit LinkClicked(pressed);
            return true;
        }
        default:
            return false;
    }
}

void ChatView::ShowLinkMenu(const QString& url, const QPoint& globalPos) {
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("messengerLinkMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(QStringLiteral("Copy link address"), this, [this, url] { emit CopyWanted(url, {}); });
    menu->addAction(QStringLiteral("Open link"), this, [this, url] { emit LinkClicked(url); });
    qCDebug(lcChatView) << "a link's menu shows";
    menu->popup(globalPos);
}

bool ChatView::FollowSelectorMouse(QEvent* event) {
    if (const auto* menu = dynamic_cast<const QContextMenuEvent*>(event)) {
        return ShowBubbleMenu({.pos = menu->pos(), .globalPos = menu->globalPos()});
    }
    const auto* mouse = dynamic_cast<const QMouseEvent*>(event);
    if (mouse == nullptr) {
        return false;
    }
    if (event->type() == QEvent::MouseMove && mouse->buttons() == Qt::NoButton) {
        HoverSelector(mouse->position().toPoint());
    } else if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton &&
               !selected_.key.isEmpty()) {
        qCDebug(lcChatView) << "a click off the selected part clears it";
        SetSelected({});
        selector_->Select(0, 0);
    }
    return false;
}

void ChatView::HoverSelector(const QPoint& pos) {
    const QModelIndex index = list_->indexAt(pos);
    if (!index.isValid()) {
        return;
    }
    const int row = index.row();
    const QString& key = model_->Keys().at(row);
    if (key == selector_->Key() && !selector_->isHidden()) {
        return;
    }
    const QString text = bubbles_->CopyText(row);
    const QTextDocument* document = bubbles_->TextDocument(list_->font(), row);
    const QRect place = bubbles_->TextPlace(list_->font(), row).translated(list_->visualRect(index).topLeft());
    if (text.isEmpty() || document == nullptr || !place.contains(pos)) {
        return;
    }
    qCDebug(lcChatView) << "the selector onto a bubble, row" << row;
    selector_->Take(key, *document);
    takenText_ = text;
    if (selected_.key == key) {
        selector_->Select(selected_.start, selected_.end);
    }
    selector_->setGeometry(place);
    selector_->show();
}

void ChatView::PlaceSelector() {
    const QString& key = selector_->Key();
    if (key.isEmpty() || selector_->isHidden()) {
        return;
    }
    const qsizetype row = model_->Keys().indexOf(key);
    const QTextDocument* document =
        row < 0 ? nullptr : bubbles_->TextDocument(list_->font(), static_cast<int>(row));
    if (document == nullptr) {
        qCDebug(lcChatView) << "the selector's row went; hidden";
        if (selector_->hasFocus()) {
            list_->setFocus();
        }
        selector_->hide();
        selector_->clear();
        takenText_.clear();
        return;
    }
    const QString text = bubbles_->CopyText(static_cast<int>(row));
    const bool sameWidth = selector_->lineWrapColumnOrWidth() == static_cast<int>(std::ceil(document->textWidth()));
    const bool sameFont = selector_->document()->defaultFont() == document->defaultFont();
    if (text != takenText_ || !sameWidth || !sameFont) {
        selector_->Take(key, *document);
        takenText_ = text;
        if (selected_.key == key) {
            selector_->Select(selected_.start, selected_.end);
        }
    }
    const QModelIndex index = model_->index(static_cast<int>(row), 0);
    selector_->setGeometry(
        bubbles_->TextPlace(list_->font(), static_cast<int>(row)).translated(list_->visualRect(index).topLeft()));
}

void ChatView::SetSelected(Selected selected) {
    if (selected.key.isEmpty() || selected.start >= selected.end) {
        selected = {};
    }
    if (selected.key.isEmpty() && selected_.key.isEmpty()) {
        return;
    }
    qCDebug(lcChatView) << (selected.key.isEmpty() ? "the selected part cleared" : "a part of a bubble selected");
    selected_ = std::move(selected);
    bubbles_->SetSelected(selected_.key, selected_.start, selected_.end);
    list_->viewport()->update();
}

void ChatView::FollowSelected() {
    if (selected_.key.isEmpty()) {
        return;
    }
    const qsizetype row = model_->Keys().indexOf(selected_.key);
    if (row >= 0 && bubbles_->CopyText(static_cast<int>(row)) == selected_.text) {
        return;
    }
    qCDebug(lcChatView) << "decided: the selected part's row went or its text changed; cleared";
    if (selector_->Key() == selected_.key) {
        selector_->Select(0, 0);
    }
    SetSelected({});
}

bool ChatView::CopySelected() {
    if (selected_.key.isEmpty()) {
        qCDebug(lcChatView) << "decided: copy with no part selected; nothing sent";
        return false;
    }
    const clipboard::Copy copy = copy_text::OfPart(
        selected_.text, {.start = selected_.start, .end = selected_.end}, copy_text::Form::Markers);
    emit CopyWanted(copy.text, copy.html);
    return true;
}

bool ChatView::ShowBubbleMenu(const MenuAt& at) {
    const QPoint& pos = at.pos;
    if (const QString url = LinkAt(pos); !url.isEmpty()) {
        ShowLinkMenu(url, at.globalPos);
        return true;
    }
    const QModelIndex index = list_->indexAt(pos);
    if (!index.isValid()) {
        return false;
    }
    const int row = index.row();
    const TimelineRow& shown = model_->At(row);
    const QRect bubble = bubbles_->BubblePlace(list_->font(), row).translated(list_->visualRect(index).topLeft());
    const bool file = shown.kind == kKindFile;
    if ((shown.kind != kKindText && !file) || (file && shown.msgId.isEmpty()) || shown.decryptFailed ||
        !bubble.contains(pos)) {
        return false;
    }
    const QString text = bubbles_->CopyText(row);
    const bool part = selected_.key == model_->Keys().at(row);
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    auto* menu = new BubbleMenu(
        {.chatId = ChatId(),
         .msgId = shown.msgId,
         .canReact = CanReact(shown),
         .canReply = CanReply(shown),
         .canEdit = CanEdit(shown, now),
         .canDelete = CanDelete(shown, now),
         .canCopy = !text.isEmpty(),
         .file = file,
         .canRetry = files::CanRetry(shown),
         .canOpen = files::CanOpen(shown),
         .canSaveAs = files::CanSaveAs(shown),
         .image = files::IsImage(shown),
         .canCopyImage = files::CanCopyImage(shown)},
        {.text = part ? selected_.text : text,
         .part = part,
         .range = {.start = selected_.start, .end = selected_.end}},
        this);
    connect(menu, &BubbleMenu::CopyWanted, this, &ChatView::CopyWanted);
    const QRect shownPart = bubble.intersected(list_->viewport()->rect());
    connect(menu, &BubbleMenu::ReactWanted, this,
            [this, anchor = QRect(list_->viewport()->mapToGlobal(shownPart.topLeft()), shownPart.size())](
                const QString& chatId, const QString& msgId) {
                compose_->OpenReact({.chatId = chatId, .msgId = msgId, .anchor = anchor});
            });
    connect(menu, &BubbleMenu::ReplyWanted, this, [this](const QString& chatId, const QString& msgId) {
        emit ReplyWanted(chatId, msgId);
        FocusMessageBox();
    });
    connect(menu, &BubbleMenu::EditWanted, this, [this](const QString& chatId, const QString& msgId) {
        emit EditWanted(chatId, msgId);
        FocusMessageBox();
    });
    connect(menu, &BubbleMenu::DeleteWanted, this, [this](const QString& chatId, const QString& msgId) {
        AskDelete({.chatId = chatId, .msgId = msgId});
    });
    connect(menu, &BubbleMenu::RetryWanted, this, &ChatView::RetryWanted);
    connect(menu, &BubbleMenu::OpenWanted, this, &ChatView::OpenWanted);
    connect(menu, &BubbleMenu::SaveAsWanted, this, &ChatView::SaveAsWanted);
    connect(menu, &BubbleMenu::CopyImageWanted, this, &ChatView::CopyImageWanted);
    qCDebug(lcChatView) << "a bubble's menu shows, row" << shown.msgId << "copy of"
                        << (part ? "the selected part" : "the whole message");
    menu->popup(at.globalPos);
    return true;
}

}  
