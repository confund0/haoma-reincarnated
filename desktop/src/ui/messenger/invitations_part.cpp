
#include "src/ui/messenger/invitations_part.h"

#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLoggingCategory>
#include <QPushButton>
#include <QVBoxLayout>

#include <utility>

#include "src/core/events_map.h"
#include "src/core/inherited.h"
#include "src/core/invitations.h"
#include "src/ui/messenger/chat_marks.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcInvitationsPart, "haoma.messenger.invitations")

constexpr int kPadX = 12;
constexpr int kPadY = 8;
constexpr int kMarkGap = 10;
constexpr int kNameX = kPadX + chatmarks::kArrowsWidth + kMarkGap;
constexpr int kLineGap = 2;
constexpr int kLinkInset = 15;

QString OutcomeKind(const AcceptOutcome& outcome) {
    if (outcome.ok) {
        return QStringLiteral("ok");
    }
    return outcome.torSlow ? QStringLiteral("slow") : QStringLiteral("failed");
}

void Empty(QLayout* layout) {
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}

}  

InvitationsPart::InvitationsPart(const Store* store, Send send, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      failure_(new QLabel),
      failureHint_(new QLabel),
      readAgain_(new QPushButton(QString::fromUtf8(inherited::kReadAgainAction))),
      note_(new QLabel),
      accepting_(new QLabel),
      outcome_(new QFrame),
      outcomeLines_(new QVBoxLayout(outcome_)),
      rows_(new QWidget),
      rowsLayout_(new QVBoxLayout(rows_)) {
    setObjectName(QStringLiteral("invitationsPart"));

    auto* title = new QLabel(QString::fromUtf8(invitations::kSectionTitle).toUpper());
    title->setObjectName(QStringLiteral("invitationsTitle"));
    auto* headerBand = new QWidget;
    headerBand->setObjectName(QStringLiteral("invitationsHeader"));
    auto* header = new QHBoxLayout(headerBand);
    header->setContentsMargins(kNameX, kPadY, kPadX, kPadY);
    header->addWidget(title);
    header->addStretch(1);

    failure_->setObjectName(QStringLiteral("invitationsFailure"));
    failure_->setWordWrap(true);
    failureHint_->setObjectName(QStringLiteral("invitationsFailureHint"));
    failureHint_->setWordWrap(true);
    readAgain_->setObjectName(QStringLiteral("invitationsReadAgain"));
    readAgain_->setProperty("role", QStringLiteral("link"));
    connect(readAgain_, &QPushButton::clicked, this,
            [this] { send_(person_actions::kReadInvitationsAgain, {}); });
    note_->setObjectName(QStringLiteral("invitationsNote"));
    note_->setWordWrap(true);
    accepting_->setObjectName(QStringLiteral("invitationsAccepting"));
    accepting_->setWordWrap(true);

    outcome_->setObjectName(QStringLiteral("invitationsOutcome"));
    outcome_->setCursor(Qt::PointingHandCursor);
    outcome_->installEventFilter(this);
    outcomeLines_->setContentsMargins(0, 0, 0, 0);
    outcomeLines_->setSpacing(kLineGap);

    rows_->setObjectName(QStringLiteral("invitationsRows"));
    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(0);

    auto* words = new QVBoxLayout;
    words->setContentsMargins(kNameX, 0, kPadX, 0);
    words->setSpacing(kLineGap);
    words->addWidget(failure_);
    words->addWidget(failureHint_);
    words->addWidget(readAgain_, 0, Qt::AlignLeft);
    words->addWidget(note_);
    words->addWidget(accepting_);
    words->addWidget(outcome_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kPadY);
    layout->addWidget(headerBand);
    layout->addLayout(words);
    layout->addWidget(rows_);

    ShowOutcome();
    Follow();
}

void InvitationsPart::Follow() {
    const OfferedToMe& offered = store_->invites.offered;
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    const bool failed = !offered.listFailure.isEmpty();
    failure_->setText(failed ? offered.listFailure.first() : QString());
    failureHint_->setText(offered.listFailure.mid(1).join(QLatin1Char('\n')));
    failure_->setVisible(failed);
    failureHint_->setVisible(failed && offered.listFailure.size() > 1);
    readAgain_->setVisible(failed);
    note_->setText(offered.note);
    note_->setVisible(failed && !offered.note.isEmpty());

    const bool accepting = !offered.acceptingMsgId.isEmpty();
    accepting_->setText(accepting ? invitations::AcceptingLine(offered.acceptingName) : QString());
    accepting_->setVisible(accepting);

    if (offered.outcome != outcomeShown_) {
        outcomeShown_ = offered.outcome;
        ShowOutcome();
    }

    QList<Shown> shown;
    for (const OfferedInvitation& invitation : invitations::Acceptable(offered, now)) {
        shown.append({.msgId = invitation.msgId,
                      .name = invitations::RowName(invitation),
                      .line = invitations::OfferedLine(invitation.expiresAt)});
    }
    if (shown != shown_) {
        MakeRows(shown);
    }
    const bool canAccept = store_->session.haomaConnected && !accepting;
    for (QPushButton* accept : std::as_const(accepts_)) {
        accept->setEnabled(canAccept);
    }
    rows_->setVisible(!shown_.isEmpty());
    qCDebug(lcInvitationsPart) << "invitation rows" << shown_.size();
}

void InvitationsPart::MakeRows(const QList<Shown>& shown) {
    Empty(rowsLayout_);
    accepts_.clear();
    shown_ = shown;
    for (const Shown& row : shown_) {
        auto* box = new QWidget;
        box->setObjectName(QStringLiteral("invitationRow"));
        auto* name = new QLabel(row.name);
        name->setObjectName(QStringLiteral("invitationName"));
        auto* line = new QLabel(row.line);
        line->setObjectName(QStringLiteral("invitationLine"));
        auto* accept = new QPushButton(QString::fromUtf8(invitations::kAcceptAction));
        accept->setObjectName(QStringLiteral("invitationAccept"));
        accept->setProperty("role", QStringLiteral("link"));
        const QString msgId = row.msgId;
        connect(accept, &QPushButton::clicked, this,
                [this, msgId] { send_(person_actions::kAcceptInvitation, {{QStringLiteral("msg_id"), msgId}}); });
        accepts_.append(accept);

        auto* text = new QVBoxLayout;
        text->setSpacing(kLineGap);
        text->addWidget(name);
        text->addWidget(line);
        auto* layout = new QHBoxLayout(box);
        layout->setContentsMargins(kNameX, kPadY, kPadX - kLinkInset, kPadY);
        layout->addLayout(text, 1);
        layout->addWidget(accept, 0, Qt::AlignVCenter);
        rowsLayout_->addWidget(box);
    }
}

void InvitationsPart::ShowOutcome() {
    Empty(outcomeLines_);
    outcome_->setVisible(outcomeShown_.has_value());
    if (!outcomeShown_) {
        return;
    }
    for (qsizetype i = 0; i < outcomeShown_->lines.size(); ++i) {
        auto* line = new QLabel(outcomeShown_->lines.at(i));
        line->setObjectName(i == 0 ? QStringLiteral("invitationsOutcomeHead") : QStringLiteral("invitationsOutcomeLine"));
        line->setWordWrap(true);
        if (i == 0) {
            line->setProperty("outcome", OutcomeKind(*outcomeShown_));
        }
        line->installEventFilter(this);
        outcomeLines_->addWidget(line);
    }
}

bool InvitationsPart::eventFilter(QObject* watched, QEvent* event) {
    const bool onOutcome = watched == outcome_ || (watched->parent() == outcome_);
    if (onOutcome && event->type() == QEvent::MouseButtonRelease) {
        send_(person_actions::kDismissAcceptOutcome, {});
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

}  
