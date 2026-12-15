
#include "src/ui/messenger/chat_header.h"

#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QLabel>
#include <QTimer>
#include <QLoggingCategory>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QStringView>
#include <QToolButton>

#include <algorithm>

#include "src/core/calls.h"
#include "src/core/chat_list.h"
#include "src/core/contacts.h"
#include "src/core/store.h"
#include "src/ui/messenger/call_popups.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/messenger/chat_marks.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcHeader, "haoma.messenger.header")

using theme::Role;

constexpr int kPadX = 12;
constexpr int kPadY = 6;
constexpr int kMarkGap = 8;
constexpr double kSmallScale = 0.8;
constexpr double kNameScale = 1.15;
constexpr int kButton = 28;
constexpr int kCallGap = 16;
constexpr double kCallGlyphScale = 13.0 / theme::kBaseFontPt;
constexpr int kPillGap = 24;
constexpr int kPopupDrop = 4;
constexpr int kChipPadX = 10;
constexpr int kChipPadY = 3;
constexpr int kChipBorder = 1;

QFont Scaled(const QFont& base, double scale) {
    QFont font = base;
    if (base.pointSizeF() > 0) {
        font.setPointSizeF(base.pointSizeF() * scale);
    } else {
        font.setPixelSize(std::max(1, qRound(base.pixelSize() * scale)));
    }
    return font;
}

QFont Smaller(const QFont& base) { return Scaled(base, kSmallScale); }

QFont NameFont(const QFont& base, bool italic) { return chatmarks::NameFont(Scaled(base, kNameScale), italic); }

}  

ChatHeader::ChatHeader(const ChatsPart* chats, const ContactsPart* contacts, const CallsPart* calls,
                       QWidget* parent)
    : QWidget(parent),
      chats_(chats),
      contacts_(contacts),
      calls_(calls),
      theme_(&theme::DefaultTheme()),
      search_(new QToolButton(this)),
      call_(new GlyphButton({.codePoint = callwidgets::kPhone, .scale = kCallGlyphScale}, this)),
      elsewhere_(new QPushButton(this)),
      pill_(new CallPill(this)),
      words_(new QLabel(this)),
      wordsClear_(new QTimer(this)) {
    setObjectName(QStringLiteral("messengerChatHeader"));
    setAttribute(Qt::WA_StyledBackground);
    setMouseTracking(true);
    search_->setObjectName(QStringLiteral("messengerChatSearchButton"));
    search_->setToolTip(QStringLiteral("Search (%1)").arg(QKeySequence(QKeySequence::Find).toString(QKeySequence::NativeText)));
    search_->setAccessibleName(QStringLiteral("Search"));
    search_->setAutoRaise(true);
    search_->setFocusPolicy(Qt::NoFocus);
    search_->setFixedSize(kButton, kButton);
    search_->hide();
    connect(search_, &QToolButton::clicked, this, [this] {
        qCDebug(lcHeader) << "search asked on the header of chat" << chatId_;
        emit SearchWanted(chatId_);
    });
    call_->setObjectName(QStringLiteral("messengerChatCallButton"));
    call_->setFixedSize(kButton, kButton);
    call_->hide();
    connect(call_, &GlyphButton::clicked, this, &ChatHeader::CallClicked);
    elsewhere_->setObjectName(QStringLiteral("messengerCallElsewhere"));
    elsewhere_->setToolTip(QStringLiteral("Call in another chat"));
    elsewhere_->setAccessibleName(elsewhere_->toolTip());
    elsewhere_->setFocusPolicy(Qt::NoFocus);
    elsewhere_->setCursor(Qt::PointingHandCursor);
    elsewhere_->hide();
    connect(elsewhere_, &QPushButton::clicked, this, [this] {
        qCDebug(lcHeader) << "call elsewhere chip on the header of chat" << contacts::ShortId(chatId_) << "opens chat"
                          << contacts::ShortId(elsewhereChat_);
        const QString chat = elsewhereChat_;
        emit OpenChatWanted(chat);
    });
    connect(pill_, &CallPill::HangUpWanted, this, &ChatHeader::HangUpWanted);
    connect(pill_, &CallPill::MuteWanted, this, &ChatHeader::MuteWanted);
    connect(pill_, &CallPill::CameraWanted, this, &ChatHeader::CameraWanted);
    connect(pill_, &CallPill::AudioRouteWanted, this, &ChatHeader::AudioRouteWanted);
    connect(pill_, &CallPill::AnswerWanted, this, &ChatHeader::AnswerWanted);
    connect(pill_, &CallPill::AudioVolumeWanted, this, &ChatHeader::AudioVolumeWanted);
    connect(pill_, &CallPill::SoundLevelsWanted, this, &ChatHeader::SoundLevelsWanted);
    connect(pill_, &CallPill::VideoWanted, this, &ChatHeader::VideoWanted);
    pill_->SetCalls(calls_);
    connect(pill_, &CallPill::Resized, this, &ChatHeader::PlaceButtons);
    words_->setObjectName(QStringLiteral("messengerCallWords"));
    words_->setTextFormat(Qt::PlainText);
    words_->hide();
    wordsClear_->setSingleShot(true);
    wordsClear_->setInterval(callwidgets::kWordsFor);
    connect(wordsClear_, &QTimer::timeout, this, [this] {
        words_->clear();
        words_->hide();
        update();
    });
    SetTheme(*theme_);
}

void ChatHeader::ShowPeaks(const AudioPeaks& peaks) { pill_->ShowPeaks(peaks); }

QWidget* ChatHeader::ScreenButton() const { return pill_->isHidden() ? nullptr : pill_->ScreenButton(); }

void ChatHeader::FlashScreen() { pill_->FlashScreen(); }

void ChatHeader::SetVideoShown(bool shown) { pill_->SetVideoShown(shown); }

bool ChatHeader::ShowCallWords(const CallError& error) {
    const QString& words = error.words;
    const bool forChat = !chatId_.isEmpty() && error.chatId == chatId_;
    if (!pill_->isHidden() && (pill_->CallId() == error.callId || forChat)) {
        pill_->ShowWords(words);
        return true;
    }
    if (!forChat) {
        return false;
    }
    qCDebug(lcHeader) << "call error words shown on the header of chat" << contacts::ShortId(chatId_);
    words_->setToolTip(words);
    words_->setText(words);
    words_->adjustSize();
    words_->show();
    wordsClear_->start();
    PlaceButtons();
    update();
    return true;
}

void ChatHeader::ClosePopup() {
    for (StartCallPopup* popup : findChildren<StartCallPopup*>()) {
        if (popup->isVisible()) {
            qCDebug(lcHeader) << "start popup of chat" << contacts::ShortId(chatId_) << "closed";
            popup->close();
        }
    }
}

void ChatHeader::Show(const QString& chatId) {
    if (chatId != chatId_) {
        ClosePopup();
        wordsClear_->stop();
        words_->clear();
        words_->hide();
    }
    chatId_ = chatId;
    search_->setVisible(!chatId.isEmpty());
    Follow();
}

void ChatHeader::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    PlaceButtons();
}

void ChatHeader::Follow() {
    const ChatEntry* chat = Held();
    setAccessibleName(chat == nullptr ? QString() : chatlist::Label(*chat));
    FollowCall();
    update();
}

void ChatHeader::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    search_->setIcon(ToolbarIcon(ToolIcon::Search, theme::Color(theme, Role::FgSecondary)));
    pill_->SetTheme(theme);
    FollowCall();
    update();
}

const CallEntry* ChatHeader::LiveCall() const {
    const CallEntry* newest = nullptr;
    if (chatId_.isEmpty()) {
        return nullptr;
    }
    for (const CallEntry& call : calls_->live) {
        if (call.chatId == chatId_ && (newest == nullptr || call.startedAt > newest->startedAt)) {
            newest = &call;
        }
    }
    return newest;
}

void ChatHeader::FollowCall() {
    const ChatEntry* chat = Held();
    const bool direct = chat != nullptr && chat->kind == ChatKind::Direct;
    const CallEntry* call = direct ? LiveCall() : nullptr;
    const QString callId = call == nullptr ? QString() : call->callId;
    if (callId != callId_ || direct == call_->isHidden()) {
        qCDebug(lcHeader) << "call button of chat" << contacts::ShortId(chatId_) << (direct ? "shown" : "hidden")
                          << "call" << (callId.isEmpty() ? QStringLiteral("none") : callId);
    }
    if (!callId.isEmpty() && callId != callId_) {
        ClosePopup();
    }
    callId_ = callId;
    call_->setVisible(direct);
    const bool inCall = !callId_.isEmpty();
    call_->SetLook(theme::Color(*theme_, inCall ? Role::CDanger : Role::FgAccent), QColor(),
                   theme::Color(*theme_, Role::BgHover));
    call_->setToolTip(inCall ? QStringLiteral("End call") : QStringLiteral("Call"));
    call_->setAccessibleName(call_->toolTip());
    if (call == nullptr) {
        pill_->Hide();
    } else {
        wordsClear_->stop();
        words_->hide();
        pill_->Show(*call);
    }
    FollowElsewhere();
    PlaceButtons();
    update();
}

void ChatHeader::FollowElsewhere() {
    const QString elsewhere = chatId_.isEmpty() ? QString() : calls::CallElsewhere(*calls_, chatId_);
    if (elsewhere != elsewhereChat_) {
        qCDebug(lcHeader) << "call elsewhere chip on the header of chat" << contacts::ShortId(chatId_)
                          << (elsewhere.isEmpty() ? QStringLiteral("hidden")
                                                  : QStringLiteral("for chat %1").arg(contacts::ShortId(elsewhere)));
    }
    elsewhereChat_ = elsewhere;
    elsewhere_->setVisible(!elsewhere.isEmpty());
    if (elsewhere.isEmpty()) {
        return;
    }
    const auto row = std::ranges::find(chats_->rows, elsewhere, &ChatEntry::chatId);
    const QString nick = row == chats_->rows.end() ? QString() : chatlist::Label(*row);
    elsewhere_->setText(nick.isEmpty() ? QStringLiteral("☎  Call in another chat")
                                       : QStringLiteral("☎  Call with %1").arg(nick));
    QFont chipFont = Smaller(font());
    chipFont.setBold(true);
    const QFontMetrics metrics(chipFont);
    const int height = metrics.height() + (2 * (kChipPadY + kChipBorder));
    const int width = metrics.horizontalAdvance(elsewhere_->text()) + (2 * (kChipPadX + kChipBorder));
    elsewhere_->setFixedSize(width, height);
    const QString style =
        QStringLiteral("#messengerCallElsewhere { background-color: %1; color: %2; border: %3px solid %4;"
                       " border-radius: %5px; padding: 0; font-weight: bold; font-size: %6pt; }")
            .arg(theme::Color(*theme_, Role::CWarnBg).name(), theme::Color(*theme_, Role::FgPrimary).name())
            .arg(kChipBorder)
            .arg(theme::Color(*theme_, Role::CWarn).name())
            .arg(height / 2)
            .arg(chipFont.pointSizeF(), 0, 'f', 1);
    if (elsewhere_->styleSheet() != style) {
        elsewhere_->setStyleSheet(style);
    }
}

void ChatHeader::PlaceButtons() {
    search_->move(width() - kPadX - kButton, (height() - kButton) / 2);
    call_->move(search_->x() - kCallGap - kButton, search_->y());
    const ChatEntry* chat = Held();
    if (chat == nullptr) {
        return;
    }
    const int marksEnd = MeasureName(*chat).end;
    if (QWidget* item = Beside(); item != nullptr) {
        const bool chipAfter = item != elsewhere_ && !elsewhere_->isHidden();
        const int chipRoom = chipAfter ? kMarkGap + elsewhere_->width() : 0;
        const int first = marksEnd + kPillGap;
        const int room = std::max(0, ButtonsLeft() - kMarkGap - first - chipRoom);
        if (item == words_) {
            words_->setText(words_->fontMetrics().elidedText(words_->toolTip(), Qt::ElideRight, room));
            words_->adjustSize();
        } else if (item == pill_ && pill_->sizeHint().width() > room && pill_->width() != room) {
            pill_->resize(room, pill_->height());
        }
        const int centred = ((marksEnd + (width() / 2)) / 2) - (item->width() / 2);
        const int last = ButtonsLeft() - kMarkGap - chipRoom - item->width();
        item->move(std::max(0, std::min(std::max(first, centred), last)), (height() - item->height()) / 2);
        if (chipAfter) {
            elsewhere_->move(item->x() + item->width() + kMarkGap, (height() - elsewhere_->height()) / 2);
        }
    }
}

QWidget* ChatHeader::Beside() const {
    if (!pill_->isHidden()) {
        return pill_;
    }
    if (!words_->isHidden()) {
        return words_;
    }
    return elsewhere_->isHidden() ? nullptr : elsewhere_;
}

int ChatHeader::ButtonsLeft() const {
    return width() - kPadX - kButton - (call_->isHidden() ? 0 : kCallGap + kButton);
}

void ChatHeader::CallClicked() {
    if (!callId_.isEmpty()) {
        qCDebug(lcHeader) << "hang up asked on the header of chat" << contacts::ShortId(chatId_) << "call" << callId_;
        emit HangUpWanted(callId_);
        return;
    }
    qCDebug(lcHeader) << "start popup opened on the header of chat" << contacts::ShortId(chatId_);
    auto* popup = new StartCallPopup(chatId_, *theme_, this);
    connect(popup, &StartCallPopup::Picked, this, [this](const QString& chatId, bool video) {
        if (chatId != chatId_ || !callId_.isEmpty()) {
            qCDebug(lcHeader) << "start popup pick for chat" << contacts::ShortId(chatId)
                              << "dropped: the header shows chat" << contacts::ShortId(chatId_) << "call" << callId_;
            return;
        }
        qCDebug(lcHeader) << "call asked on the header of chat" << contacts::ShortId(chatId)
                          << (video ? "video" : "voice");
        emit CallWanted(chatId, video);
    });
    popup->adjustSize();
    popup->move(call_->mapToGlobal(QPoint(call_->width() - popup->width(), call_->height() + kPopupDrop)));
    popup->show();
}

const ChatEntry* ChatHeader::Held() const {
    const auto found = std::ranges::find(chats_->rows, chatId_, &ChatEntry::chatId);
    return chatId_.isEmpty() || found == chats_->rows.end() ? nullptr : &*found;
}

QString ChatHeader::RenamedFrom() const {
    const ChatEntry* chat = Held();
    if (chat == nullptr || chat->kind != ChatKind::Direct || chat->peerId.isEmpty()) {
        return {};
    }
    const auto peer = std::ranges::find(contacts_->rows, chat->peerId, &PeerEntry::id);
    return peer == contacts_->rows.end() ? QString() : chatlist::RenamedFrom(*peer);
}

bool ChatHeader::ShowsMuted() const {
    const ChatEntry* chat = Held();
    return chat != nullptr && chat->notificationsMuted;
}

QString ChatHeader::RetentionShown() const {
    const ChatEntry* chat = Held();
    return chat == nullptr ? QString() : chatlist::RetentionWord(chat->retentionTtl);
}

QSize ChatHeader::sizeHint() const {
    const int name = QFontMetrics(NameFont(font(), false)).height();
    const int under = QFontMetrics(Smaller(font())).height();
    return {QWidget::sizeHint().width(), name + under + (2 * kPadY)};
}

QString ChatHeader::NameShown() const {
    const ChatEntry* chat = Held();
    return chat == nullptr ? QString() : MeasureName(*chat).name;
}

ChatHeader::NameLine ChatHeader::MeasureName(const ChatEntry& chat) const {
    const QRect room = rect().adjusted(kPadX, kPadY, ButtonsLeft() - width() - kMarkGap, -kPadY);
    const QFontMetrics nameMetrics(NameFont(font(), chatlist::LabelIsAnId(chat)));
    const QFontMetrics smallMetrics(Smaller(font()));
    const int nameTop = RenamedFrom().isEmpty() ? room.center().y() - (nameMetrics.height() / 2) : room.top();
    NameLine out;
    out.line = QRect(room.left(), nameTop, room.width(), nameMetrics.height());
    const QString retention = RetentionShown();
    const int iconSize = smallMetrics.ascent();
    if (ShowsMuted()) {
        out.marks += kMarkGap + iconSize;
    }
    if (!retention.isEmpty()) {
        out.marks += kMarkGap + iconSize + (kMarkGap / 2) + smallMetrics.horizontalAdvance(retention);
    }
    const QWidget* item = Beside();
    const int chip = item == nullptr || item == elsewhere_ || elsewhere_->isHidden() ? 0 : kMarkGap + elsewhere_->width();
    const int beside = item == nullptr ? 0 : kPillGap + item->width() + chip;
    out.name = nameMetrics.elidedText(chatlist::Label(chat), Qt::ElideRight,
                                      std::max(0, room.width() - out.marks - beside));
    out.end = room.left() + nameMetrics.horizontalAdvance(out.name) + out.marks;
    return out;
}

void ChatHeader::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);
    const ChatEntry* chat = Held();
    nickRect_ = {};
    if (chat == nullptr) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const NameLine measured = MeasureName(*chat);
    const QRect& room = measured.line;
    const QFont nameFont = NameFont(font(), chatlist::LabelIsAnId(*chat));
    const QFont small = Smaller(font());
    const QFontMetrics nameMetrics(nameFont);
    const QFontMetrics smallMetrics(small);
    const QString under = RenamedFrom();
    const QRect& nameLine = measured.line;
    const QString retention = RetentionShown();
    const bool muted = ShowsMuted();
    const int iconSize = smallMetrics.ascent();
    const QString& name = measured.name;
    painter.setFont(nameFont);
    painter.setPen(theme::Color(*theme_, callId_.isEmpty() ? Role::FgPrimary : Role::FgCallPeer));
    painter.drawText(nameLine, Qt::AlignLeft | Qt::AlignVCenter, name);
    nickRect_ = QRect(nameLine.left(), nameLine.top(), nameMetrics.horizontalAdvance(name), nameLine.height());

    const QColor dim = theme::Color(*theme_, Role::FgSecondary);
    int left = room.left() + nameMetrics.horizontalAdvance(name);
    const int middle = nameLine.center().y();
    if (muted) {
        left += kMarkGap;
        ToolbarIcon(ToolIcon::BellOff, dim).paint(&painter, QRect(left, middle - (iconSize / 2), iconSize, iconSize));
        left += iconSize;
    }
    if (!retention.isEmpty()) {
        left += kMarkGap;
        ToolbarIcon(ToolIcon::Timer, dim).paint(&painter, QRect(left, middle - (iconSize / 2), iconSize, iconSize));
        left += iconSize + (kMarkGap / 2);
        painter.setFont(small);
        painter.setPen(dim);
        painter.drawText(QRect(left, nameLine.top(), room.right() - left, nameLine.height()),
                         Qt::AlignLeft | Qt::AlignVCenter, retention);
    }

    if (!under.isEmpty()) {
        painter.setFont(small);
        painter.setPen(dim);
        painter.drawText(QRect(room.left(), nameLine.bottom() + 1, room.width(), smallMetrics.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         smallMetrics.elidedText(under, Qt::ElideRight, room.width()));
    }
}

void ChatHeader::contextMenuEvent(QContextMenuEvent* event) {
    if (chatId_.isEmpty()) {
        return;
    }
    qCDebug(lcHeader) << "menu asked on the header of chat" << chatId_;
    emit MenuWanted(chatId_, event->globalPos());
}

void ChatHeader::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || chatId_.isEmpty() || !nickRect_.contains(event->position().toPoint())) {
        QWidget::mousePressEvent(event);
        return;
    }
    qCDebug(lcHeader) << "details asked on the header of chat" << chatId_;
    emit DetailsWanted(chatId_);
}

void ChatHeader::mouseMoveEvent(QMouseEvent* event) {
    const bool onNick = !chatId_.isEmpty() && nickRect_.contains(event->position().toPoint());
    if (onNick) {
        setCursor(Qt::PointingHandCursor);
    } else {
        unsetCursor();
    }
    QWidget::mouseMoveEvent(event);
}

}  
