
#include "src/ui/messenger/contact_page.h"

#include <QCheckBox>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/core/peers.h"
#include "src/core/store.h"
#include "src/ui/messenger/copy_route.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcContactPage, "haoma.messenger.contact")

namespace wire = haoma::wire;

constexpr int kPad = 16;
constexpr int kGap = 6;
constexpr int kBodyWidth = 560;
constexpr int kToggleIndent = 26;

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QFrame* Divider() {
    auto* line = new QFrame;
    line->setObjectName(QStringLiteral("contactDivider"));
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    line->setAttribute(Qt::WA_StyledBackground);
    return line;
}

QVBoxLayout* Section(QVBoxLayout* body, const QString& title) {
    auto* section = new QVBoxLayout;
    section->setContentsMargins(kPad, kPad, kPad, kPad);
    section->setSpacing(kGap);
    section->addWidget(Words(title.toUpper(), "contactGroup"));
    body->addLayout(section);
    return section;
}

QPushButton* LinkButton(const QString& text, const char* objectName) {
    auto* button = new QPushButton(text);
    button->setObjectName(QLatin1StringView(objectName));
    button->setProperty("role", QStringLiteral("link"));
    button->setFlat(true);
    return button;
}

QLabel* Fixed(const char* objectName) {
    QLabel* label = Words(QString(), objectName);
    label->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return label;
}

QJsonObject PeerArgs(const QString& peerId) { return {{QStringLiteral("peer_id"), peerId}}; }

}  

ContactPage::ContactPage(const Store* store, Send send, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      back_(new QToolButton),
      title_(Words(QString(), "contactTitle")),
      warning_(Words(QString::fromUtf8(contacts::kUnreachableWarning), "contactWarning")),
      nickSection_(new QWidget),
      nick_(Words(QString(), "contactNick")),
      aliasHint_(Words(QString(), "contactHint")),
      alias_(new QLineEdit),
      saveAlias_(new QPushButton(QStringLiteral("Save alias"))),
      resetAlias_(LinkButton(QStringLiteral("Reset"), "contactAliasReset")),
      aliasReason_(Words(QString(), "contactReason")),
      peerIdText_(Fixed("contactPeerId")),
      copyPeerId_(LinkButton(QStringLiteral("Copy peer ID"), "contactCopyPeerId")),
      fingerprint_(Fixed("contactFingerprint")),
      copyFingerprint_(LinkButton(QStringLiteral("Copy fingerprint"), "contactCopyFingerprint")),
      verified_(new QCheckBox(QStringLiteral("Verified"))),
      verifiedReason_(Words(QString(), "contactReason")),
      risks_(new QCheckBox(QStringLiteral("I understand risks"))),
      unpair_(new QPushButton(QStringLiteral("Unpair"))),
      delete_(new QPushButton(QStringLiteral("Delete peer"))) {
    setObjectName(QStringLiteral("messengerContactPage"));
    back_->setObjectName(QStringLiteral("contactBack"));
    back_->setText(QStringLiteral("‹"));
    back_->setToolTip(QStringLiteral("Back to the contacts"));
    back_->setAccessibleName(QStringLiteral("Back"));
    nickSection_->setObjectName(QStringLiteral("contactNickSection"));
    alias_->setObjectName(QStringLiteral("contactAlias"));
    alias_->setPlaceholderText(QStringLiteral("(no alias — falls back to nick / id)"));
    saveAlias_->setObjectName(QStringLiteral("contactAliasSave"));
    saveAlias_->setProperty("role", QStringLiteral("primary"));
    aliasReason_->setObjectName(QStringLiteral("contactAliasReason"));
    verified_->setObjectName(QStringLiteral("contactVerified"));
    verifiedReason_->setObjectName(QStringLiteral("contactVerifiedReason"));
    risks_->setObjectName(QStringLiteral("contactRisks"));
    unpair_->setObjectName(QStringLiteral("contactUnpair"));
    unpair_->setProperty("role", QStringLiteral("danger"));
    delete_->setObjectName(QStringLiteral("contactDelete"));
    delete_->setProperty("role", QStringLiteral("danger"));

    auto* header = new QWidget;
    header->setObjectName(QStringLiteral("contactHeader"));
    header->setAttribute(Qt::WA_StyledBackground);
    auto* headerRow = new QHBoxLayout(header);
    headerRow->setContentsMargins(kGap, 0, 0, 0);
    headerRow->setSpacing(0);
    headerRow->addWidget(back_);
    headerRow->addWidget(title_, 1);

    auto* bodyWidget = new QWidget;
    bodyWidget->setObjectName(QStringLiteral("contactBody"));
    bodyWidget->setMaximumWidth(kBodyWidth);
    auto* body = new QVBoxLayout(bodyWidget);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    warning_->setContentsMargins(kPad, kPad, kPad, kPad);
    body->addWidget(warning_);

    auto* nickBody = new QVBoxLayout(nickSection_);
    nickBody->setContentsMargins(0, 0, 0, 0);
    nickBody->setSpacing(0);
    Section(nickBody, QStringLiteral("Peer-declared nick"))->addWidget(nick_);
    nickBody->addWidget(Divider());
    body->addWidget(nickSection_);

    QVBoxLayout* alias = Section(body, QStringLiteral("Alias (local)"));
    alias->addWidget(alias_);
    auto* aliasRow = new QHBoxLayout;
    aliasRow->setContentsMargins(0, kGap, 0, 0);
    aliasRow->setSpacing(kGap * 2);
    aliasRow->addWidget(saveAlias_);
    aliasRow->addWidget(resetAlias_);
    aliasRow->addStretch(1);
    alias->addLayout(aliasRow);
    alias->addWidget(aliasReason_);
    alias->addWidget(aliasHint_);
    body->addWidget(Divider());

    QVBoxLayout* peer = Section(body, QStringLiteral("Peer ID"));
    peer->addWidget(peerIdText_);
    peer->addWidget(copyPeerId_, 0, Qt::AlignLeft);
    body->addWidget(Divider());

    QVBoxLayout* identity = Section(body, QStringLiteral("Fingerprint"));
    identity->addWidget(fingerprint_);
    identity->addWidget(copyFingerprint_, 0, Qt::AlignLeft);
    identity->addSpacing(kGap);
    identity->addWidget(verified_);
    QLabel* verifiedHint = Words(QStringLiteral("Mark the contact once you compared this fingerprint with theirs. "
                                                "Your linked devices get the mark too."),
                                 "contactHint");
    verifiedHint->setIndent(kToggleIndent);
    identity->addWidget(verifiedHint);
    identity->addWidget(verifiedReason_);
    body->addWidget(Divider());

    auto* danger = new QVBoxLayout;
    danger->setContentsMargins(kPad, kPad, kPad, kPad);
    danger->setSpacing(kGap);
    danger->addWidget(Words(QStringLiteral("DANGER"), "contactDanger"));
    danger->addWidget(risks_);
    danger->addWidget(unpair_);
    danger->addWidget(delete_);
    body->addLayout(danger);
    body->addStretch(1);

    auto* scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("contactScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    scroll->setWidget(bodyWidget);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(header);
    layout->addWidget(scroll, 1);

    connect(back_, &QToolButton::clicked, this, [this] {
        qCDebug(lcContactPage) << "back from peer" << peerId_;
        emit BackWanted();
    });
    connect(alias_, &QLineEdit::textEdited, this, [this](const QString& text) {
        draftAlias_ = text;
        Draw();
    });
    connect(alias_, &QLineEdit::returnPressed, this, &ContactPage::SaveAlias);
    connect(CopyRoute::Install(alias_), &CopyRoute::Wanted, this,
            [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
    connect(saveAlias_, &QPushButton::clicked, this, &ContactPage::SaveAlias);
    connect(resetAlias_, &QPushButton::clicked, this, [this] {
        qCDebug(lcContactPage) << "alias reset of peer" << peerId_;
        draftAlias_ = savedAlias_;
        Draw();
    });
    connect(copyPeerId_, &QPushButton::clicked, this,
            [this] { send_(person_actions::kCopy, {{QStringLiteral("text"), peerId_}}); });
    connect(copyFingerprint_, &QPushButton::clicked, this, [this] {
        const ContactFingerprint& print = store_->contacts.fingerprint;
        if (print.peerId == peerId_ && contacts::FingerprintShown(print)) {
            send_(person_actions::kCopy, {{QStringLiteral("text"), contacts::Grouped(print.hex)}});
        }
    });
    connect(verified_, &QCheckBox::clicked, this, [this](bool checked) {
        qCDebug(lcContactPage) << "verified of peer" << peerId_ << "asked:" << checked;
        QJsonObject args = PeerArgs(peerId_);
        args.insert(QStringLiteral("verified"), checked);
        send_(person_actions::kVerifyContact, args);
        Draw();
    });
    connect(risks_, &QCheckBox::toggled, this, [this] { Draw(); });
    connect(unpair_, &QPushButton::clicked, this, [this] {
        qCDebug(lcContactPage) << "unpair of peer" << peerId_;
        send_(person_actions::kUnpair, PeerArgs(peerId_));
        emit BackWanted();
    });
    connect(delete_, &QPushButton::clicked, this, [this] {
        qCDebug(lcContactPage) << "delete of peer" << peerId_;
        send_(person_actions::kDeletePeer, PeerArgs(peerId_));
        emit BackWanted();
    });
}

const PeerEntry* ContactPage::Held() const { return peers::Find(*store_, peerId_); }

void ContactPage::Show(const QString& peerId) {
    const PeerEntry* peer = peers::Find(*store_, peerId);
    if (peer == nullptr) {
        qCDebug(lcContactPage) << "page of peer" << peerId << ": not held";
        emit BackWanted();
        return;
    }
    peerId_ = peerId;
    savedAlias_ = peer->alias;
    draftAlias_ = savedAlias_;
    risks_->setChecked(false);
    qCDebug(lcContactPage) << "page of peer" << peerId_ << "shown";
    send_(person_actions::kOpenContactPage, PeerArgs(peerId_));
    Draw();
}

void ContactPage::Follow() {
    if (peerId_.isEmpty()) {
        return;
    }
    const PeerEntry* peer = Held();
    if (peer == nullptr) {
        qCDebug(lcContactPage) << "peer" << peerId_ << "gone";
        peerId_.clear();
        emit BackWanted();
        return;
    }
    if (peer->alias != savedAlias_) {
        if (draftAlias_ == savedAlias_) {
            draftAlias_ = peer->alias;
        }
        savedAlias_ = peer->alias;
        qCDebug(lcContactPage) << "saved alias of peer" << peerId_ << "changed; field still changed:" << AliasChanged();
    }
    Draw();
}

bool ContactPage::AliasChanged() const { return draftAlias_ != savedAlias_; }

void ContactPage::SaveAlias() {
    const PeerEntry* peer = Held();
    if (peer == nullptr || contacts::Retired(*peer) || !AliasChanged()) {
        return;
    }
    qCDebug(lcContactPage) << "alias save of peer" << peerId_;
    QJsonObject args = PeerArgs(peerId_);
    args.insert(QStringLiteral("alias"), draftAlias_);
    send_(person_actions::kSaveAlias, args);
}

void ContactPage::Draw() {
    const PeerEntry* peer = Held();
    if (peer == nullptr) {
        return;
    }
    const bool retired = contacts::Retired(*peer);
    title_->setText(contacts::Name(*peer));
    const QString warning = contacts::WarningFor(*peer);
    warning_->setVisible(!warning.isEmpty());
    nickSection_->setVisible(!peer->nick.isEmpty());
    nick_->setText(peer->nick);

    if (alias_->text() != draftAlias_) {
        alias_->setText(draftAlias_);
    }
    alias_->setReadOnly(retired);
    aliasHint_->setText(
        retired ? QStringLiteral("Retired peers can't be renamed. Re-pair to give them a new local label.")
                : QStringLiteral("Only stored on this device. The peer never sees it; the daemon falls back to their "
                                 "declared nick or short id when empty."));
    saveAlias_->setEnabled(!retired && AliasChanged());
    resetAlias_->setEnabled(AliasChanged());
    const QString aliasReason = contacts::RefusalOf(*store_, peerId_, wire::kSetAlias);
    aliasReason_->setText(aliasReason);
    aliasReason_->setVisible(!aliasReason.isEmpty());

    peerIdText_->setText(peer->id);

    const ContactFingerprint& print = store_->contacts.fingerprint;
    const ContactFingerprint shown = print.peerId == peerId_ ? print : ContactFingerprint{};
    fingerprint_->setText(contacts::FingerprintText(shown));
    const bool ready = contacts::FingerprintShown(shown);
    if (fingerprint_->property("ready").toBool() != ready) {
        fingerprint_->setProperty("ready", ready);
        fingerprint_->style()->unpolish(fingerprint_);
        fingerprint_->style()->polish(fingerprint_);
    }
    copyFingerprint_->setVisible(ready);

    verified_->setChecked(contacts::VerifiedAsked(*store_, peerId_).value_or(peer->verified));
    const QString verifiedReason = contacts::RefusalOf(*store_, peerId_, wire::kSetPeerVerified);
    verifiedReason_->setText(verifiedReason);
    verifiedReason_->setVisible(!verifiedReason.isEmpty());

    unpair_->setVisible(!retired);
    unpair_->setEnabled(risks_->isChecked());
    delete_->setEnabled(risks_->isChecked());
}

}  
