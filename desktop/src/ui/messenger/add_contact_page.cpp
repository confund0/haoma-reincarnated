
#include "src/ui/messenger/add_contact_page.h"

#include <QDateTime>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSet>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/invites.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/messenger/qr_overlay.h"
#include "src/ui/messenger/qr_words_field.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcAddContact, "haoma.messenger.invites")

constexpr int kPadX = 16;
constexpr int kPadY = 16;
constexpr int kGap = 10;
constexpr int kColumnWidth = 220;
constexpr int kItemGap = 6;
constexpr int kCardGap = 8;
constexpr int kGlyphWidth = 20;
constexpr int kCopyIcon = 22;
constexpr int kWaitTickMs = 1000;
constexpr int kIdleTickMs = 30000;

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setWordWrap(true);
    return label;
}

QLabel* Fixed(const char* objectName) {
    QLabel* label = Words(QString(), objectName);
    label->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return label;
}

QFrame* Divider() {
    auto* line = new QFrame;
    line->setObjectName(QStringLiteral("settingsDivider"));
    line->setFixedHeight(1);
    return line;
}

QPushButton* Button(const QString& text, const char* objectName) {
    auto* button = new QPushButton(text);
    button->setObjectName(QLatin1StringView(objectName));
    button->setProperty("role", QStringLiteral("outline"));
    return button;
}

QToolButton* GlyphButton(const char* objectName, const QString& tip) {
    auto* button = new QToolButton;
    button->setObjectName(QLatin1StringView(objectName));
    button->setAutoRaise(true);
    button->setToolTip(tip);
    button->setAccessibleName(tip);
    return button;
}

QWidget* Picker(const char* objectName) {
    auto* row = new QWidget;
    row->setObjectName(QLatin1StringView(objectName));
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* tor = new QRadioButton(QString::fromUtf8(invites::kTor));
    tor->setChecked(true);
    auto* dht = new QRadioButton(QString::fromUtf8(invites::kDht));
    dht->setEnabled(false);
    layout->addWidget(tor);
    layout->addWidget(dht);
    layout->addStretch(1);
    return row;
}

qint64 Now() { return QDateTime::currentSecsSinceEpoch(); }

template <typename W>
void Order(QVBoxLayout* layout, const QList<W*>& widgets) {
    for (W* widget : widgets) {
        layout->removeWidget(widget);
    }
    for (W* widget : widgets) {
        layout->addWidget(widget);
    }
}

}  

InviteCard::InviteCard(const QString& handleId, QWidget* parent)
    : QFrame(parent),
      handleId_(handleId),
      name_(new QLineEdit),
      pill_(new QLabel),
      cancel_(GlyphButton("inviteCancel", QStringLiteral("Cancel invite"))),
      publishing_(Words(QString::fromUtf8(invites::kPublishing), "invitePublishing")),
      wordsRow_(new QWidget),
      wordsLabel_(Fixed("inviteWords")),
      copy_(GlyphButton("inviteCopy", QString::fromUtf8(invites::kCopyWords))),
      qr_(new QPushButton(QString::fromUtf8(invites::kShowQr))),
      note_(Words(QString(), "inviteNote")),
      handle_(Fixed("inviteHandle")) {
    setObjectName(QStringLiteral("inviteCard"));
    setAttribute(Qt::WA_StyledBackground);
    name_->setObjectName(QStringLiteral("inviteName"));
    name_->setPlaceholderText(QString::fromUtf8(invites::kNameThisInvite));
    pill_->setObjectName(QStringLiteral("invitePill"));
    auto* top = new QHBoxLayout;
    top->addWidget(name_, 1);
    top->addWidget(pill_);
    top->addWidget(cancel_);
    wordsRow_->setObjectName(QStringLiteral("inviteWordsRow"));
    wordsRow_->setAttribute(Qt::WA_StyledBackground);
    auto* words = new QHBoxLayout(wordsRow_);
    words->setContentsMargins(0, 0, 0, 0);
    words->addWidget(wordsLabel_, 1);
    copy_->setIconSize(QSize(kCopyIcon, kCopyIcon));
    words->addWidget(copy_, 0, Qt::AlignVCenter);
    qr_->setObjectName(QStringLiteral("inviteQr"));
    qr_->setProperty("role", QStringLiteral("link"));
    words->addWidget(qr_, 0, Qt::AlignVCenter);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kGap, kCardGap, kCardGap, kGap);
    layout->addLayout(top);
    layout->addWidget(publishing_);
    layout->addWidget(wordsRow_);
    layout->addWidget(note_);
    layout->addWidget(handle_);
    connect(name_, &QLineEdit::editingFinished, this, &InviteCard::EndEdit);
    connect(CopyRoute::Install(name_), &CopyRoute::Wanted, this, &InviteCard::CopyWanted);
    connect(cancel_, &QToolButton::clicked, this, [this] { emit CancelWanted(handleId_); });
    connect(copy_, &QToolButton::clicked, this, [this] { emit CopyWanted(words_); });
    connect(qr_, &QPushButton::clicked, this, [this] { emit QrWanted(handleId_); });
}

void InviteCard::Show(const LiveInvite& invite, qint64 now) {
    alias_ = invite.alias;
    words_ = invite.words.join(QLatin1Char(' '));
    if (!name_->hasFocus() && name_->text() != invite.alias) {
        name_->setText(invite.alias);
    }
    const invites::Pill pill = invites::PillOf(invite);
    pill_->setText(invites::PillWords(pill));
    switch (pill) {
        case invites::Pill::Publishing:
            pill_->setProperty("pill", QStringLiteral("publishing"));
            break;
        case invites::Pill::ReadySlow:
            pill_->setProperty("pill", QStringLiteral("slow"));
            break;
        case invites::Pill::Ready:
            pill_->setProperty("pill", QStringLiteral("ready"));
            break;
    }
    publishing_->setVisible(!invite.ready);
    wordsRow_->setVisible(invite.ready);
    note_->setVisible(invite.ready);
    wordsLabel_->setText(invite.ready ? words_ : QString());
    const bool slow = !invite.probeNote.isEmpty();
    note_->setText(QString::fromUtf8(slow ? invites::kShareSlow : invites::kShareWords));
    note_->setProperty("slow", slow);
    handle_->setText(invites::HandleLine(invite, now));
    for (QWidget* widget : {static_cast<QWidget*>(pill_), static_cast<QWidget*>(note_)}) {
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    }
}

void InviteCard::SetIcons(const QIcon& close, const QIcon& copy) {
    cancel_->setIcon(close);
    copy_->setIcon(copy);
}

void InviteCard::Drop() {
    hide();
    deleteLater();
}

void InviteCard::EndEdit() {
    const QString typed = name_->text().trimmed();
    if (!isVisible() || typed == alias_) {
        return;
    }
    renamed_ = typed;
    QTimer::singleShot(0, this, &InviteCard::SendRename);
}

void InviteCard::SendRename() { emit RenameWanted(handleId_, renamed_); }

EndedRow::EndedRow(const QString& handleId, QWidget* parent)
    : QWidget(parent),
      handleId_(handleId),
      glyph_(Fixed("endedGlyph")),
      name_(Words(QString(), "endedName")),
      detail_(Words(QString(), "endedDetail")),
      ago_(Fixed("endedAgo")),
      remove_(GlyphButton("endedRemove", QStringLiteral("Remove"))) {
    setObjectName(QStringLiteral("endedRow"));
    glyph_->setFixedWidth(kGlyphWidth);
    glyph_->setWordWrap(false);
    ago_->setWordWrap(false);
    auto* words = new QVBoxLayout;
    words->setContentsMargins(0, 0, 0, 0);
    words->setSpacing(0);
    words->addWidget(name_);
    words->addWidget(detail_);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(glyph_, 0, Qt::AlignTop);
    layout->addLayout(words, 1);
    layout->addWidget(ago_);
    layout->addWidget(remove_);
    connect(remove_, &QToolButton::clicked, this, [this] { emit DismissWanted(handleId_); });
}

void EndedRow::Show(const EndedInvite& ended, qint64 now) {
    glyph_->setText(invites::EndedGlyph(ended.outcome));
    switch (ended.outcome) {
        case InviteOutcome::Paired:
            glyph_->setProperty("outcome", QStringLiteral("paired"));
            break;
        case InviteOutcome::Failed:
            glyph_->setProperty("outcome", QStringLiteral("failed"));
            break;
        case InviteOutcome::Cancelled:
            glyph_->setProperty("outcome", QStringLiteral("cancelled"));
            break;
    }
    glyph_->style()->unpolish(glyph_);
    glyph_->style()->polish(glyph_);
    name_->setText(invites::EndedName(ended));
    detail_->setText(invites::EndedDetail(ended));
    ago_->setText(invites::EndedAgo(now, ended.at));
}

void EndedRow::SetIcon(const QIcon& close) { remove_->setIcon(close); }

AddContactPage::AddContactPage(const Store* store, Send send, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      theme_(&theme::DefaultTheme()),
      banner_(Words(QString(), "addContactBanner")),
      stack_(new QStackedWidget),
      activeTitle_(Words(QString(), "settingsGroup")),
      cards_(new QVBoxLayout),
      recentTitle_(Words(QString::fromUtf8(invites::kRecentTitle), "settingsGroup")),
      ended_(new QVBoxLayout),
      words_(new QrWordsField(QLatin1StringView("join"), QString::fromUtf8(invites::kWordsPlaceholder))),
      accept_(Button(QString::fromUtf8(invites::kAcceptAction), "addContactAccept")),
      wait_(Words(QString(), "joinWait")),
      error_(Words(QString(), "joinError")),
      qrOverlay_(new QrOverlay(this)) {
    setObjectName(QStringLiteral("addContactPage"));
    auto* column = new QWidget;
    column->setObjectName(QStringLiteral("settingsColumn"));
    column->setFixedWidth(kColumnWidth);
    auto* columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(0, kItemGap, 0, kItemGap);
    columnLayout->setSpacing(0);
    for (const char* words : {invites::kInviteForm, invites::kAcceptForm}) {
        auto* item = new QPushButton(QString::fromUtf8(words));
        item->setObjectName(QStringLiteral("settingsSectionItem"));
        item->setCheckable(true);
        item->setAutoExclusive(true);
        item->setFocusPolicy(Qt::TabFocus);
        const auto form = forms_.isEmpty() ? Form::Invite : Form::Accept;
        connect(item, &QPushButton::clicked, this, [this, form] { Show(form); });
        columnLayout->addWidget(item);
        forms_.append(item);
    }
    columnLayout->addStretch(1);
    for (QWidget* form : {BuildInvite(), BuildAccept()}) {
        auto* body = new QWidget;
        body->setObjectName(QStringLiteral("settingsBody"));
        auto* half = new QHBoxLayout(body);
        half->setContentsMargins(0, 0, 0, 0);
        half->setSpacing(0);
        half->addWidget(form, 1);
        half->addStretch(1);
        auto* scroll = new QScrollArea;
        scroll->setObjectName(QStringLiteral("settingsScroll"));
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setWidget(body);
        stack_->addWidget(scroll);
    }
    auto* columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(0);
    columns->addWidget(column);
    columns->addWidget(stack_, 1);
    auto* title = new QLabel(QStringLiteral("Add contact"));
    title->setObjectName(QStringLiteral("settingsTitle"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(title);
    layout->addWidget(banner_);
    layout->addLayout(columns, 1);
    connect(&clock_, &QTimer::timeout, this, &AddContactPage::Follow);
    Show(Form::Invite);
    Follow();
}

AddContactPage::Form AddContactPage::Shown() const {
    return stack_->currentIndex() == 0 ? Form::Invite : Form::Accept;
}

void AddContactPage::Show(Form form) {
    const int index = form == Form::Invite ? 0 : 1;
    stack_->setCurrentIndex(index);
    forms_.at(index)->setChecked(true);
}

QWidget* AddContactPage::BuildInvite() {
    auto* half = new QWidget;
    half->setObjectName(QStringLiteral("addContactInvite"));
    auto* layout = new QVBoxLayout(half);
    layout->setContentsMargins(kPadX, kPadY, kPadX, kPadY);
    layout->setSpacing(kGap);
    layout->addWidget(Words(QString::fromUtf8(invites::kInviteTitle), "settingsGroup"));
    layout->addWidget(Picker("invitePicker"));
    QPushButton* invite = Button(QString::fromUtf8(invites::kInviteAction), "addContactInviteButton");
    connect(invite, &QPushButton::clicked, this, [this] { send_(person_actions::kInvite, {}); });
    layout->addWidget(invite, 0, Qt::AlignLeft);
    layout->addWidget(Words(QString::fromUtf8(invites::kInviteText), "settingsHint"));
    layout->addWidget(Divider());
    layout->addWidget(activeTitle_);
    cards_->setContentsMargins(0, 0, 0, 0);
    cards_->setSpacing(kGap);
    layout->addLayout(cards_);
    layout->addWidget(recentTitle_);
    ended_->setContentsMargins(0, 0, 0, 0);
    ended_->setSpacing(kCardGap);
    layout->addLayout(ended_);
    layout->addStretch(1);
    return half;
}

QWidget* AddContactPage::BuildAccept() {
    auto* half = new QWidget;
    half->setObjectName(QStringLiteral("addContactAcceptHalf"));
    auto* layout = new QVBoxLayout(half);
    layout->setContentsMargins(kPadX, kPadY, kPadX, kPadY);
    layout->setSpacing(kGap);
    layout->addWidget(Words(QString::fromUtf8(invites::kAcceptTitle), "settingsGroup"));
    connect(words_, &QrWordsField::Edited, this, &AddContactPage::SendWords);
    connect(words_, &QrWordsField::CopyWanted, this,
            [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
    connect(words_, &QrWordsField::Submitted, this, [this] {
        if (accept_->isEnabled()) {
            send_(person_actions::kAccept, {});
        }
    });
    layout->addWidget(words_);
    layout->addWidget(Picker("acceptPicker"));
    connect(accept_, &QPushButton::clicked, this, [this] { send_(person_actions::kAccept, {}); });
    layout->addWidget(accept_, 0, Qt::AlignLeft);
    layout->addWidget(wait_);
    layout->addWidget(error_);
    layout->addWidget(Words(QString::fromUtf8(invites::kAcceptText), "settingsHint"));
    layout->addStretch(1);
    return half;
}

void AddContactPage::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    qrOverlay_->SetTheme(theme);
    words_->SetTheme(theme);
    const QIcon close = CloseIcon();
    const QIcon copy = CopyIcon();
    for (const QPointer<InviteCard>& card : std::as_const(cardsByHandle_)) {
        if (card) {
            card->SetIcons(close, copy);
        }
    }
    for (const QPointer<EndedRow>& row : std::as_const(endedByHandle_)) {
        if (row) {
            row->SetIcon(close);
        }
    }
}

QIcon AddContactPage::CloseIcon() const {
    return ToolbarIcon(ToolIcon::Close, theme::Color(*theme_, theme::Role::FgDim));
}

QIcon AddContactPage::CopyIcon() const {
    return ToolbarIcon(ToolIcon::Copy, theme::Color(*theme_, theme::Role::FgLink));
}

void AddContactPage::SendWords(const QString& text) {
    send_(person_actions::kEditJoinWords, {{QStringLiteral("text"), text}});
}

void AddContactPage::Follow() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 now = Now();
    banner_->setVisible(store_->settings.selfNickIsDefault);
    banner_->setText(invites::DefaultNickBanner(store_->settings.selfNick));
    FollowCards(now);
    FollowEnded(now);
    FollowJoin(nowMs);
    const int tick = store_->invites.join.waitingSinceMs != 0 ? kWaitTickMs : kIdleTickMs;
    if (!clock_.isActive() || clock_.interval() != tick) {
        clock_.start(tick);
    }
}

void AddContactPage::FollowCards(qint64 now) {
    const QList<LiveInvite>& live = store_->invites.live;
    QSet<QString> wanted;
    QList<InviteCard*> order;
    for (const LiveInvite& invite : live) {
        wanted.insert(invite.handleId);
        QPointer<InviteCard>& card = cardsByHandle_[invite.handleId];
        if (!card) {
            qCDebug(lcAddContact) << "a card added;" << live.size() << "live";
            card = new InviteCard(invite.handleId);
            card->SetIcons(CloseIcon(), CopyIcon());
            connect(card, &InviteCard::RenameWanted, this, [this](const QString& handleId, const QString& alias) {
                send_(person_actions::kRenameInvite,
                      {{QStringLiteral("handle_id"), handleId}, {QStringLiteral("alias"), alias}});
            });
            connect(card, &InviteCard::CancelWanted, this, [this](const QString& handleId) {
                send_(person_actions::kRemoveInvite, {{QStringLiteral("handle_id"), handleId}});
            });
            connect(card, &InviteCard::CopyWanted, this,
                    [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
            connect(card, &InviteCard::QrWanted, this, &AddContactPage::ShowQr);
        }
        card->Show(invite, now);
        order.append(card);
        if (invite.handleId == qrOverlay_->HandleId() && !invite.ready) {
            qCDebug(lcAddContact) << "the qr code's invite is not ready; closed";
            qrOverlay_->close();
        }
    }
    if (!qrOverlay_->HandleId().isEmpty() && !wanted.contains(qrOverlay_->HandleId())) {
        qCDebug(lcAddContact) << "the qr code's invite ended; closed";
        qrOverlay_->close();
    }
    for (auto it = cardsByHandle_.begin(); it != cardsByHandle_.end();) {
        if (!wanted.contains(it.key())) {
            if (it.value()) {
                it.value()->Drop();
            }
            it = cardsByHandle_.erase(it);
        } else {
            ++it;
        }
    }
    Order(cards_, order);
    activeTitle_->setText(invites::ActiveTitle(static_cast<int>(live.size())));
    activeTitle_->setVisible(!live.isEmpty());
}

void AddContactPage::FollowEnded(qint64 now) {
    const QList<EndedInvite>& ended = store_->invites.ended;
    QSet<QString> wanted;
    QList<EndedRow*> order;
    for (const EndedInvite& entry : ended) {
        wanted.insert(entry.handleId);
        QPointer<EndedRow>& row = endedByHandle_[entry.handleId];
        if (!row) {
            row = new EndedRow(entry.handleId);
            row->SetIcon(CloseIcon());
            connect(row, &EndedRow::DismissWanted, this, [this](const QString& handleId) {
                send_(person_actions::kDismissInvite, {{QStringLiteral("handle_id"), handleId}});
            });
        }
        row->Show(entry, now);
        order.append(row);
    }
    for (auto it = endedByHandle_.begin(); it != endedByHandle_.end();) {
        if (!wanted.contains(it.key())) {
            if (it.value()) {
                it.value()->hide();
                it.value()->deleteLater();
            }
            it = endedByHandle_.erase(it);
        } else {
            ++it;
        }
    }
    Order(ended_, order);
    recentTitle_->setVisible(!ended.isEmpty());
}

void AddContactPage::FollowJoin(qint64 nowMs) {
    const PairJoin& join = store_->invites.join;
    const bool waiting = join.waitingSinceMs != 0;
    words_->SetText(join.words);
    words_->SetOpen(!waiting);
    accept_->setEnabled(!waiting);
    accept_->setText(QString::fromUtf8(waiting ? invites::kAccepting : invites::kAcceptAction));
    const bool dim = !invites::LooksValid(invites::SplitWords(join.words));
    if (accept_->property("dim").toBool() != dim) {
        accept_->setProperty("dim", dim);
        accept_->style()->unpolish(accept_);
        accept_->style()->polish(accept_);
    }
    wait_->setVisible(waiting);
    if (waiting) {
        wait_->setText(invites::JoinWaitLine(join.waitingSinceMs, nowMs));
    }
    error_->setVisible(!join.error.isEmpty());
    error_->setText(join.error);
    const bool torSlow = invites::TorSlow(join.error);
    if (error_->property("torSlow").toBool() != torSlow) {
        error_->setProperty("torSlow", torSlow);
        error_->style()->unpolish(error_);
        error_->style()->polish(error_);
    }
}

void AddContactPage::ShowQr(const QString& handleId) {
    const QPointer<InviteCard> card = cardsByHandle_.value(handleId);
    const auto& live = store_->invites.live;
    const auto invite =
        std::find_if(live.cbegin(), live.cend(), [&handleId](const LiveInvite& one) { return one.handleId == handleId; });
    if (!card || invite == live.cend() || !invite->ready) {
        qCDebug(lcAddContact) << "qr code asked for an invite not ready; nothing shown";
        return;
    }
    const QPoint topLeft = card->mapToGlobal(QPoint(card->width() + kPadX, 0));
    qrOverlay_->Open({.handleId = handleId, .words = invite->words.join(QLatin1Char(' ')), .topLeft = topLeft});
}

void AddContactPage::CloseForLock() {
    qrOverlay_->close();
    words_->CloseForLock();
}

}  
