
#include "src/ui/messenger/linked_devices_page.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QVBoxLayout>

#include <array>
#include <optional>
#include <utility>

#include "src/core/devicelink.h"
#include "src/core/events_map.h"
#include "src/core/invites.h"
#include "src/ui/messenger/qr_overlay.h"
#include "src/ui/messenger/qr_words_field.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcLinkedPage, "haoma.messenger.linked")

constexpr int kPad = 16;
constexpr int kGap = 6;
constexpr int kBlockGap = 14;
constexpr int kBodyWidth = 560;
constexpr int kRowIndent = 3 + kGap;
constexpr int kMarkWidth = 22;
constexpr int kTickMs = 1000;
constexpr qint64 kMsPerSecond = 1000;
constexpr int kSpinMs = 100;
constexpr std::array<const char16_t*, 10> kSpinFrames{u"⠋", u"⠙", u"⠹", u"⠸", u"⠼", u"⠴", u"⠦", u"⠧", u"⠇", u"⠏"};

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setWordWrap(true);
    return label;
}

QLabel* Title(const QString& text) {
    QLabel* label = Words(text.toUpper(), "settingsGroup");
    label->setAccessibleName(text);
    return label;
}

QPushButton* Button(const QString& text, const char* objectName) {
    auto* button = new QPushButton(text);
    button->setObjectName(QLatin1StringView(objectName));
    button->setProperty("role", QStringLiteral("outline"));
    return button;
}

void SetFlag(QWidget* widget, const char* name, bool on) {
    if (widget->property(name).toBool() == on) {
        return;
    }
    widget->setProperty(name, on);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void SetText(QLabel* label, const QString& text) {
    if (label->text() != text) {
        label->setText(text);
    }
}

void SetText(QLineEdit* field, const QString& text) {
    if (field->text() != text) {
        field->setText(text);
    }
}

void AddIndented(QVBoxLayout* layout, QWidget* widget, Qt::Alignment alignment = {}) {
    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->addSpacing(kRowIndent);
    row->addWidget(widget, alignment == Qt::Alignment{} ? 1 : 0, alignment);
    if (alignment != Qt::Alignment{}) {
        row->addStretch(1);
    }
    layout->addLayout(row);
}

void AddIndented(QVBoxLayout* layout, QLayout* inner) {
    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->addSpacing(kRowIndent);
    row->addLayout(inner, 1);
    layout->addLayout(row);
}

QString MarkKind(const devicelink::LogRow& row) {
    if (row.spinner) {
        return QStringLiteral("spin");
    }
    if (row.mark == QString::fromUtf8(devicelink::kMarkDone)) {
        return QStringLiteral("done");
    }
    if (row.mark == QString::fromUtf8(devicelink::kMarkWarning)) {
        return QStringLiteral("warning");
    }
    if (row.mark == QString::fromUtf8(devicelink::kMarkFailed)) {
        return QStringLiteral("failed");
    }
    return QStringLiteral("none");
}

std::pair<QString, QString> VerifyLook(const QString& note) {
    if (note == QString::fromUtf8(devicelink::kVerifyAccepted)) {
        return {QString::fromUtf8(devicelink::kVerifyValid), QStringLiteral("valid")};
    }
    if (note == QString::fromUtf8(devicelink::kVerifyRefused)) {
        return {QString::fromUtf8(devicelink::kVerifyWrong), QStringLiteral("wrong")};
    }
    if (note == QString::fromUtf8(devicelink::kVerifyNoAnswer)) {
        return {QString::fromUtf8(devicelink::kVerifySilent), QStringLiteral("silent")};
    }
    return {note, QStringLiteral("other")};
}

QFrame* Divider() {
    auto* divider = new QFrame;
    divider->setObjectName(QStringLiteral("settingsDivider"));
    divider->setFixedHeight(1);
    return divider;
}

void PinField(QLineEdit* field, const QString& label) {
    field->setAccessibleName(label);
    field->setEchoMode(QLineEdit::Password);
    field->setMaxLength(4);
    field->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,4}")), field));
    field->setInputMethodHints(Qt::ImhDigitsOnly | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
}

void Untick(QCheckBox* box) {
    const QSignalBlocker quiet(box);
    box->setChecked(false);
}

QString BoldedPath(const QString& text) {
    const QString path = QString::fromUtf8(devicelink::kWipePath);
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"))
        .replace(path.toHtmlEscaped(), QStringLiteral("<b>%1</b>").arg(path.toHtmlEscaped()));
}

}  

LinkedDevicesPage::LinkedDevicesPage(const Store* store, Send send, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      views_(new QStackedWidget),
      formNote_(Words(QString(), "linkFormNote")),
      tabs_(new QTabBar),
      formTitle_(nullptr),
      formWords_(new QrWordsField(QLatin1StringView("link"), QString::fromUtf8(devicelink::kFieldWords))),
      formAction_(Button(QString(), "linkFormAction")),
      joining_(nullptr),
      runTitle_(nullptr),
      readout_(nullptr),
      readoutWords_(Words(QString(), "linkReadout")),
      showQr_(Button(QString::fromUtf8(devicelink::kShowQr), "linkShowQr")),
      runWords_(new QrWordsField(QLatin1StringView("linkRun"), QString::fromUtf8(devicelink::kFieldWords))),
      log_(new QVBoxLayout),
      countdown_(Words(QString(), "linkCountdown")),
      note_(Words(QString(), "linkNote")),
      runAction_(Button(QString(), "linkRunAction")),
      retryPin_(Button(QString::fromUtf8(devicelink::kActionSetDestroyPin), "linkRetryPin")),
      close_(Button(QString::fromUtf8(devicelink::kActionClose), "linkClose")),
      cancel_(Button(QString::fromUtf8(devicelink::kActionCancel), "linkCancel")),
      deviceId_(Words(QString(), "linkDeviceId")),
      linkedAt_(Words(QString(), "linkLinkedAt")),
      guard_(Words(QString(), "linkGuard")),
      salt_(Words(QString(), "linkSalt")),
      busy_(Words(QString(), "linkBusy")),
      actionNote_(Words(QString(), "linkActionNote")),
      setPinGroup_(nullptr),
      setPin_(Button(QString::fromUtf8(devicelink::kActionSetDestroyPin), "linkSetPin")),
      verify_(Button(QString::fromUtf8(devicelink::kActionVerify), "linkVerify")),
      verifyOutcome_(Words(QString(), "linkVerifyOutcome")),
      risks_(new QCheckBox(QString::fromUtf8(devicelink::kRisks))),
      unlink_(new QPushButton(QString::fromUtf8(devicelink::kActionUnlink))),
      destroy_(new QPushButton(QString::fromUtf8(devicelink::kActionDestroy))),
      waitingNote_(Words(QString(), "linkWaitingNote")),
      waitingText_(Words(QString(), "linkWaitingText")),
      waitingAck_(new QCheckBox(QString::fromUtf8(devicelink::kWaitingAck))),
      stopWaiting_(Button(QString::fromUtf8(devicelink::kActionStopWaiting), "linkStopWaiting")),
      waitingBusy_(Words(QString(), "linkWaitingBusy")),
      qrOverlay_(new QrOverlay(this)) {
    setObjectName(QStringLiteral("settingsBody"));
    setMaximumWidth(kBodyWidth);
    views_->setObjectName(QStringLiteral("linkViews"));
    views_->addWidget(BuildRun());
    views_->addWidget(BuildLinked());
    views_->addWidget(BuildForm());
    views_->addWidget(BuildWaiting());
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kPad, kPad, kPad, kPad);
    layout->setSpacing(0);
    layout->addWidget(views_);
    layout->addStretch(1);
    connect(&clock_, &QTimer::timeout, this, &LinkedDevicesPage::Follow);
    spin_.setInterval(kSpinMs);
    connect(&spin_, &QTimer::timeout, this, [this] {
        spinFrame_ = (spinFrame_ + 1) % static_cast<int>(kSpinFrames.size());
        if (const std::optional<LinkRun>& run = store_->linkedDevices.run) {
            FollowLog(*run);
        }
        FollowBusy();
    });
    Follow();
}

PinPair LinkedDevicesPage::BuildPins(QVBoxLayout* layout, const char* name) {
    PinPair pins{.mine = new QLineEdit, .other = new QLineEdit};
    const QString prefix = QLatin1StringView(name);
    const std::array fields{std::pair{pins.mine, devicelink::kFieldMyPin},
                            std::pair{pins.other, devicelink::kFieldOtherPin}};
    for (const auto& [field, label] : fields) {
        layout->addWidget(Words(QString::fromUtf8(label), "settingsLabel"));
        field->setObjectName(prefix + (field == pins.mine ? QStringLiteral("MyPin") : QStringLiteral("OtherPin")));
        PinField(field, QString::fromUtf8(label));
        field->setMaximumWidth(kBodyWidth / 2);
        connect(field, &QLineEdit::textEdited, this, [this, pins] { SendPins(pins); });
        AddIndented(layout, field, Qt::AlignLeft);
    }
    return pins;
}

void LinkedDevicesPage::SendPins(const PinPair& pins) {
    send_(person_actions::kLinkPins,
          {{QStringLiteral("mine"), pins.mine->text()}, {QStringLiteral("other"), pins.other->text()}});
}

QWidget* LinkedDevicesPage::BuildForm() {
    auto* form = new QWidget;
    form->setObjectName(QStringLiteral("linkForm"));
    auto* layout = new QVBoxLayout(form);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kGap);
    layout->addWidget(formNote_);
    tabs_->setObjectName(QStringLiteral("linkForms"));
    tabs_->setExpanding(true);
    tabs_->setDrawBase(false);
    tabs_->addTab(QString::fromUtf8(devicelink::kTabInvite));
    tabs_->addTab(QString::fromUtf8(devicelink::kTabJoin));
    connect(tabs_, &QTabBar::tabBarClicked, this,
            [this](int index) { send_(person_actions::kLinkTab, {{QStringLiteral("join"), index == 1}}); });
    auto* header = new QWidget;
    header->setObjectName(QStringLiteral("linkHeader"));
    header->setAttribute(Qt::WA_StyledBackground);
    auto* tabsRow = new QHBoxLayout(header);
    tabsRow->setContentsMargins(0, 0, 0, 0);
    tabsRow->addWidget(tabs_, 1);
    layout->addWidget(header);
    layout->addSpacing(kBlockGap);
    formTitle_ = Words(QString(), "settingsGroup");
    layout->addWidget(formTitle_);
    AddIndented(layout, Words(QString::fromUtf8(devicelink::kPinHelp), "settingsHint"));
    connect(formWords_, &QrWordsField::Edited, this,
            [this](const QString& text) { send_(person_actions::kLinkWords, {{QStringLiteral("text"), text}}); });
    connect(formWords_, &QrWordsField::CopyWanted, this,
            [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
    AddIndented(layout, formWords_);
    formPins_ = BuildPins(layout, "linkForm");
    layout->addSpacing(kGap);
    connect(formAction_, &QPushButton::clicked, this, [this] {
        const bool join = store_->linkedDevices.draft.joinTab && devicelink::JoinOffered(*store_);
        send_(join ? person_actions::kLinkJoin : person_actions::kLinkInvite, {});
    });
    AddIndented(layout, formAction_, Qt::AlignLeft);
    joining_ = new QWidget;
    joining_->setObjectName(QStringLiteral("linkJoining"));
    auto* joiningLayout = new QVBoxLayout(joining_);
    joiningLayout->setContentsMargins(0, kBlockGap, 0, 0);
    joiningLayout->setSpacing(kGap);
    joiningLayout->addWidget(Divider());
    joiningLayout->addSpacing(kGap);
    joiningLayout->addWidget(Title(QString::fromUtf8(devicelink::kJoiningTitle)));
    QLabel* why = Words(BoldedPath(QString::fromUtf8(devicelink::kJoinNotOffered)), "settingsHint");
    why->setTextFormat(Qt::RichText);
    AddIndented(joiningLayout, why);
    layout->addWidget(joining_);
    layout->addStretch(1);
    return form;
}

QWidget* LinkedDevicesPage::BuildRun() {
    auto* run = new QWidget;
    run->setObjectName(QStringLiteral("linkRun"));
    auto* layout = new QVBoxLayout(run);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kGap);
    runTitle_ = Words(QString(), "settingsGroup");
    layout->addWidget(runTitle_);
    runPins_ = BuildPins(layout, "linkRun");
    layout->addSpacing(kGap);
    readout_ = new QWidget;
    readout_->setObjectName(QStringLiteral("linkReadoutRow"));
    auto* readoutLayout = new QVBoxLayout(readout_);
    readoutLayout->setContentsMargins(0, 0, 0, 0);
    readoutLayout->setSpacing(kGap);
    readoutWords_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    readoutLayout->addWidget(readoutWords_);
    connect(showQr_, &QPushButton::clicked, this, &LinkedDevicesPage::ShowQr);
    readoutLayout->addWidget(showQr_, 0, Qt::AlignLeft);
    AddIndented(layout, readout_);
    connect(runWords_, &QrWordsField::Edited, this,
            [this](const QString& text) { send_(person_actions::kLinkWords, {{QStringLiteral("text"), text}}); });
    connect(runWords_, &QrWordsField::CopyWanted, this,
            [this](const QString& text) { send_(person_actions::kCopy, {{QStringLiteral("text"), text}}); });
    AddIndented(layout, runWords_);
    layout->addSpacing(kBlockGap);
    log_->setContentsMargins(0, 0, 0, 0);
    log_->setSpacing(kGap);
    AddIndented(layout, log_);
    AddIndented(layout, countdown_);
    AddIndented(layout, note_);
    layout->addSpacing(kBlockGap);
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(kBlockGap);
    connect(runAction_, &QPushButton::clicked, this, [this] { send_(person_actions::kLinkProceed, {}); });
    connect(retryPin_, &QPushButton::clicked, this, [this] { send_(person_actions::kLinkRetryPin, {}); });
    connect(close_, &QPushButton::clicked, this, [this] { send_(person_actions::kLinkClose, {}); });
    connect(cancel_, &QPushButton::clicked, this, [this] { send_(person_actions::kLinkCancel, {}); });
    for (QPushButton* button : {runAction_, retryPin_, close_, cancel_}) {
        buttons->addWidget(button);
    }
    buttons->addStretch(1);
    AddIndented(layout, buttons);
    layout->addStretch(1);
    return run;
}

QWidget* LinkedDevicesPage::BuildLinked() {
    auto* linked = new QWidget;
    linked->setObjectName(QStringLiteral("linkLinked"));
    auto* layout = new QVBoxLayout(linked);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kGap);
    layout->addWidget(Title(QString::fromUtf8(devicelink::kSectionTitle)));
    deviceId_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    for (QLabel* line : {deviceId_, linkedAt_, guard_, salt_}) {
        AddIndented(layout, line);
    }
    layout->addSpacing(kGap);
    for (QLabel* line : {busy_, actionNote_}) {
        AddIndented(layout, line);
    }
    BuildLinkedActions(layout);
    layout->addStretch(1);
    return linked;
}

void LinkedDevicesPage::BuildLinkedActions(QVBoxLayout* layout) {
    setPinGroup_ = new QWidget;
    setPinGroup_->setObjectName(QStringLiteral("linkSetPinGroup"));
    auto* setPinLayout = new QVBoxLayout(setPinGroup_);
    setPinLayout->setContentsMargins(0, kBlockGap, 0, 0);
    setPinLayout->setSpacing(kGap);
    setPinLayout->addWidget(Divider());
    setPinLayout->addSpacing(kGap);
    setPinLayout->addWidget(Title(QString::fromUtf8(devicelink::kActionSetDestroyPin)));
    AddIndented(setPinLayout, Words(QString::fromUtf8(devicelink::kSetPinHelp), "settingsHint"));
    AddIndented(setPinLayout, setPin_, Qt::AlignLeft);
    connect(setPin_, &QPushButton::clicked, this, [this] { send_(person_actions::kSetDestroyPin, {}); });
    layout->addWidget(setPinGroup_);

    layout->addSpacing(kBlockGap);
    layout->addWidget(Divider());
    layout->addSpacing(kGap);
    layout->addWidget(Title(QString::fromUtf8(devicelink::kActionsTitle)));
    auto* verifyRow = new QHBoxLayout;
    verifyRow->setContentsMargins(0, 0, 0, 0);
    verifyRow->setSpacing(kGap * 2);
    verifyRow->addWidget(verify_, 0, Qt::AlignLeft | Qt::AlignVCenter);
    verifyRow->addWidget(verifyOutcome_, 1, Qt::AlignVCenter);
    AddIndented(layout, verifyRow);
    connect(verify_, &QPushButton::clicked, this, [this] { AskPin(LinkedActionKind::Verify); });

    layout->addSpacing(kBlockGap);
    layout->addWidget(Divider());
    layout->addSpacing(kGap);
    layout->addWidget(Words(QString::fromUtf8(devicelink::kDangerTitle), "linkDanger"));
    risks_->setObjectName(QStringLiteral("linkRisks"));
    AddIndented(layout, risks_, Qt::AlignLeft);
    connect(risks_, &QCheckBox::toggled, this, &LinkedDevicesPage::Follow);
    auto* danger = new QWidget;
    auto* dangerLayout = new QVBoxLayout(danger);
    dangerLayout->setContentsMargins(0, 0, 0, 0);
    dangerLayout->setSpacing(kGap);
    unlink_->setObjectName(QStringLiteral("linkUnlink"));
    destroy_->setObjectName(QStringLiteral("linkDestroy"));
    for (QPushButton* button : {unlink_, destroy_}) {
        button->setProperty("role", QStringLiteral("danger"));
        dangerLayout->addWidget(button);
    }
    AddIndented(layout, danger, Qt::AlignLeft);
    connect(unlink_, &QPushButton::clicked, this, &LinkedDevicesPage::AskUnlink);
    connect(destroy_, &QPushButton::clicked, this, [this] { AskPin(LinkedActionKind::Destroy); });
}

QWidget* LinkedDevicesPage::BuildWaiting() {
    auto* waiting = new QWidget;
    waiting->setObjectName(QStringLiteral("linkWaiting"));
    auto* layout = new QVBoxLayout(waiting);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kGap);
    layout->addWidget(Title(QString::fromUtf8(devicelink::kWaitingTitle)));
    AddIndented(layout, waitingNote_);
    AddIndented(layout, waitingText_);
    layout->addSpacing(kGap);
    waitingAck_->setObjectName(QStringLiteral("linkWaitingAck"));
    AddIndented(layout, waitingAck_, Qt::AlignLeft);
    connect(waitingAck_, &QCheckBox::toggled, this, &LinkedDevicesPage::Follow);
    AddIndented(layout, stopWaiting_, Qt::AlignLeft);
    connect(stopWaiting_, &QPushButton::clicked, this, [this] {
        Untick(waitingAck_);
        send_(person_actions::kStopWaiting, {});
        Follow();
    });
    AddIndented(layout, waitingBusy_);
    layout->addStretch(1);
    return waiting;
}

void LinkedDevicesPage::SetTheme(const theme::Theme& theme) {
    formWords_->SetTheme(theme);
    runWords_->SetTheme(theme);
    qrOverlay_->SetTheme(theme);
}

void LinkedDevicesPage::CloseForLock() {
    qrOverlay_->close();
    formWords_->CloseForLock();
    runWords_->CloseForLock();
    CloseDialog();
    Untick(risks_);
    Untick(waitingAck_);
    ForgetVerify();
}

void LinkedDevicesPage::hideEvent(QHideEvent* event) {
    if (!event->spontaneous()) {
        ForgetVerify();
    }
    QWidget::hideEvent(event);
}

void LinkedDevicesPage::CloseDialog() {
    if (dialog_) {
        qCDebug(lcLinkedPage) << "the action's dialog closed";
        if (auto* pin = dialog_->findChild<QLineEdit*>(QStringLiteral("linkDialogPin"))) {
            pin->clear();
        }
        dialog_->close();
        dialog_->deleteLater();
    }
}

void LinkedDevicesPage::Follow() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const LinkedDevicesPart& part = store_->linkedDevices;
    FollowForm();
    if (!part.run) {
        for (QLineEdit* field : {runPins_.mine, runPins_.other}) {
            SetText(field, QString());
        }
        runWords_->SetText(QString());
    }
    const devicelink::View view = devicelink::ViewOf(part);
    const QString cardPeer = view == devicelink::View::Linked ? CardPeer() : QString();
    if (cardPeer != cardPeer_) {
        CloseDialog();
        Untick(risks_);
        cardPeer_ = cardPeer;
    }
    if (view != devicelink::View::Waiting) {
        Untick(waitingAck_);
    }
    switch (view) {
        case devicelink::View::Run:
            views_->setCurrentIndex(0);
            FollowRun(nowMs);
            break;
        case devicelink::View::Linked:
            views_->setCurrentIndex(1);
            FollowLinked(nowMs / kMsPerSecond);
            break;
        case devicelink::View::Form:
            views_->setCurrentIndex(2);
            break;
        case devicelink::View::Waiting:
            views_->setCurrentIndex(3);
            FollowWaiting(nowMs / kMsPerSecond);
            break;
    }
    const QString waitingLine =
        part.action.noteKind == LinkedActionKind::Destroy ? part.action.note : devicelink::NoteAfterTheCard(part);
    waitingNote_->setVisible(!waitingLine.isEmpty());
    SetText(waitingNote_, waitingLine);
    FollowBusy();
    const std::optional<LinkRun>& run = part.run;
    if (!qrOverlay_->HandleId().isEmpty() &&
        (!run || !run->wordsReleased || run->words.isEmpty() || run->handleId != qrOverlay_->HandleId())) {
        qCDebug(lcLinkedPage) << "the qr code's offer is not live; closed";
        qrOverlay_->close();
    }
    FollowClocks(view == devicelink::View::Waiting);
}

void LinkedDevicesPage::FollowClocks(bool waiting) {
    const std::optional<LinkRun>& run = store_->linkedDevices.run;
    const bool ticking = (run && run->phase == LinkPhase::Working) || waiting;
    if (ticking && !clock_.isActive()) {
        clock_.start(kTickMs);
    } else if (!ticking && clock_.isActive()) {
        clock_.stop();
    }
    const bool spinning = (run && run->busy) || devicelink::ActionBusy(store_->linkedDevices);
    if (spinning && !spin_.isActive()) {
        spin_.start();
    } else if (!spinning && spin_.isActive()) {
        spin_.stop();
    }
}

void LinkedDevicesPage::FollowForm() {
    const LinkDraft& draft = store_->linkedDevices.draft;
    const bool offered = devicelink::JoinOffered(*store_);
    const bool join = offered && draft.joinTab;
    tabs_->parentWidget()->setVisible(offered);
    if (tabs_->currentIndex() != (join ? 1 : 0)) {
        const QSignalBlocker quiet(tabs_);
        tabs_->setCurrentIndex(join ? 1 : 0);
    }
    joining_->setVisible(!offered);
    const QString title = QString::fromUtf8(join ? devicelink::kActionJoin : devicelink::kActionInvite);
    SetText(formTitle_, title.toUpper());
    formTitle_->setAccessibleName(title);
    formAction_->setText(title);
    formWords_->setVisible(join);
    formWords_->SetText(draft.words);
    SetText(formPins_.mine, draft.myPin);
    SetText(formPins_.other, draft.otherPin);
}

void LinkedDevicesPage::FollowRun(qint64 nowMs) {
    const std::optional<LinkRun>& found = store_->linkedDevices.run;
    if (!found) {
        return;
    }
    const LinkRun& run = *found;
    const bool collecting = run.phase == LinkPhase::Collecting;
    const QString title = devicelink::RunTitle(run.mode);
    SetText(runTitle_, title.toUpper());
    runTitle_->setAccessibleName(title);
    for (QLineEdit* field : {runPins_.mine, runPins_.other}) {
        field->setEnabled(collecting);
    }
    SetText(runPins_.mine, run.myPin);
    SetText(runPins_.other, run.otherPin);
    readout_->setVisible(run.mode == LinkMode::Inviting);
    runWords_->setVisible(run.mode == LinkMode::Joining);
    const bool live = run.wordsReleased && !run.words.isEmpty();
    SetText(readoutWords_, live ? run.words.join(QLatin1Char(' ')) : QString::fromUtf8(devicelink::kWordsHeld));
    SetFlag(readoutWords_, "held", !live);
    showQr_->setVisible(live);
    runWords_->SetOpen(collecting);
    runWords_->SetText(run.wordsInput);
    FollowLog(run);
    const bool dialing = run.dialStartedMs != 0 && run.phase == LinkPhase::Working;
    countdown_->setVisible(dialing);
    if (dialing) {
        SetText(countdown_, devicelink::JoinWaitLine(run.dialStartedMs, nowMs));
    }
    note_->setVisible(!run.note.isEmpty());
    SetText(note_, run.note);
    runAction_->setVisible(collecting);
    runAction_->setText(devicelink::RunAction(run.mode));
    retryPin_->setVisible(run.retryable);
    const bool done = run.phase == LinkPhase::Done;
    close_->setVisible(done);
    close_->setEnabled(!run.closing);
    cancel_->setVisible(!done);
}

void LinkedDevicesPage::FollowLog(const LinkRun& run) {
    const QList<devicelink::LogRow> rows = devicelink::LogRows(run);
    while (logRows_.size() > rows.size()) {
        QWidget* row = logRows_.takeLast();
        row->hide();
        row->deleteLater();
    }
    while (logRows_.size() < rows.size()) {
        auto* row = new QWidget;
        row->setObjectName(QStringLiteral("linkLogRow"));
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(0);
        QLabel* mark = Words(QString(), "linkLogMark");
        mark->setWordWrap(false);
        mark->setFixedWidth(kMarkWidth);
        mark->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        rowLayout->addWidget(mark, 0, Qt::AlignTop);
        rowLayout->addWidget(Words(QString(), "linkLogText"), 1);
        log_->addWidget(row);
        logRows_.append(row);
    }
    for (qsizetype index = 0; index < rows.size(); ++index) {
        const devicelink::LogRow& line = rows.at(index);
        auto* mark = logRows_.at(index)->findChild<QLabel*>(QStringLiteral("linkLogMark"));
        auto* text = logRows_.at(index)->findChild<QLabel*>(QStringLiteral("linkLogText"));
        SetText(mark, line.spinner ? QString::fromUtf16(kSpinFrames.at(static_cast<std::size_t>(spinFrame_)))
                                   : line.mark);
        const QString kind = MarkKind(line);
        if (mark->property("mark").toString() != kind) {
            mark->setProperty("mark", kind);
            mark->style()->unpolish(mark);
            mark->style()->polish(mark);
        }
        SetText(text, line.text);
        SetFlag(text, "aside", line.aside);
        SetFlag(text, "torSlow", line.torSlow);
    }
}

void LinkedDevicesPage::FollowLinked(qint64 now) {
    const LinkedDevicesPart& part = store_->linkedDevices;
    if (!part.devices || part.devices->isEmpty()) {
        return;
    }
    const LinkedDevice& device = part.devices->first();
    SetText(deviceId_, devicelink::ShortPeerId(device.peerId));
    SetText(linkedAt_, QStringLiteral("Linked ") + devicelink::LinkedAtLine(device.linkedAt, now));
    const bool held = part.guard && part.guard->set;
    SetText(guard_, QString::fromUtf8(held ? devicelink::kGuardHeld : devicelink::kGuardNotHeld));
    const bool saltHeld = devicelink::SaltHeld(part, device.peerId);
    SetText(salt_, QString::fromUtf8(saltHeld ? devicelink::kSaltHeld : devicelink::kSaltNotHeld));
    const LinkedAction& action = part.action;
    const bool busy = devicelink::ActionBusy(part);
    const bool noted = !busy && action.peerId == device.peerId && !action.note.isEmpty() &&
                       action.noteKind != LinkedActionKind::Verify;
    actionNote_->setVisible(noted);
    SetText(actionNote_, noted ? action.note : QString());
    setPinGroup_->setVisible(devicelink::GuardOnlyOffered(part));
    setPin_->setEnabled(!busy);
    verify_->setEnabled(saltHeld && !busy);
    risks_->setEnabled(!busy);
    unlink_->setEnabled(risks_->isChecked() && !busy);
    destroy_->setEnabled(risks_->isChecked() && !busy);
}

void LinkedDevicesPage::FollowWaiting(qint64 now) {
    const std::optional<DestroyGuard>& guard = store_->linkedDevices.guard;
    if (!guard || !guard->waiting) {
        return;
    }
    SetText(waitingText_,
            devicelink::DestroyWaitText(devicelink::DestroyWaitRemaining(guard->waiting->deadline, now)));
    stopWaiting_->setEnabled(waitingAck_->isChecked() && !devicelink::ActionBusy(store_->linkedDevices));
}

void LinkedDevicesPage::FollowBusy() {
    const LinkedAction& action = store_->linkedDevices.action;
    const bool busy = devicelink::ActionBusy(store_->linkedDevices);
    const QString line =
        busy ? QString::fromUtf16(kSpinFrames.at(static_cast<std::size_t>(spinFrame_))) + QLatin1Char(' ') +
                   devicelink::BusyLine(action.kind)
             : QString();
    busy_->setVisible(busy && action.kind != LinkedActionKind::Verify);
    waitingBusy_->setVisible(busy);
    for (QLabel* label : {busy_, waitingBusy_}) {
        SetText(label, line);
    }
    FollowVerify();
    const QString formLine = busy ? line : devicelink::NoteAfterTheCard(store_->linkedDevices);
    formNote_->setVisible(!formLine.isEmpty());
    SetText(formNote_, formLine);
}

bool LinkedDevicesPage::VerifyOut() const {
    return devicelink::ActionBusy(store_->linkedDevices) &&
           store_->linkedDevices.action.kind == LinkedActionKind::Verify;
}

void LinkedDevicesPage::ForgetVerify() {
    if (!VerifyOut()) {
        verifyShown_ = false;
    }
    FollowVerify();
}

void LinkedDevicesPage::FollowVerify() {
    const LinkedAction& action = store_->linkedDevices.action;
    QString text;
    QString kind;
    QString line;
    if (VerifyOut()) {
        text = QString::fromUtf16(kSpinFrames.at(static_cast<std::size_t>(spinFrame_)));
        kind = QStringLiteral("spin");
        line = devicelink::BusyLine(action.kind);
    } else if (verifyShown_ && action.kind == LinkedActionKind::None &&
               action.noteKind == LinkedActionKind::Verify && action.peerId == CardPeer() &&
               !action.note.isEmpty()) {
        const auto [look, lookKind] = VerifyLook(action.note);
        text = look;
        kind = lookKind;
        line = action.note;
    }
    verifyOutcome_->setAccessibleName(line);
    verifyOutcome_->setToolTip(text == line ? QString() : line);
    verifyOutcome_->setVisible(!text.isEmpty());
    SetText(verifyOutcome_, text);
    if (verifyOutcome_->property("outcome").toString() != kind) {
        verifyOutcome_->setProperty("outcome", kind);
        verifyOutcome_->style()->unpolish(verifyOutcome_);
        verifyOutcome_->style()->polish(verifyOutcome_);
    }
}

QString LinkedDevicesPage::CardPeer() const {
    const std::optional<QList<LinkedDevice>>& devices = store_->linkedDevices.devices;
    return (devices && !devices->isEmpty()) ? devices->first().peerId : QString();
}

void LinkedDevicesPage::AskPin(LinkedActionKind kind) {
    const QString peerId = CardPeer();
    if (peerId.isEmpty() || dialog_) {
        return;
    }
    const bool destroy = kind == LinkedActionKind::Destroy;
    auto* dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("linkPinDialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setWindowTitle(devicelink::ActionLabel(kind));
    auto* layout = new QVBoxLayout(dialog);
    layout->setSpacing(kGap);
    QLabel* body = Words(destroy ? devicelink::DestroyConfirmText(peerId) : QString::fromUtf8(devicelink::kVerifyBody),
                         "linkDialogBody");
    body->setMaximumWidth(kBodyWidth);
    layout->addWidget(body);
    layout->addSpacing(kGap);
    layout->addWidget(Words(QString::fromUtf8(devicelink::kFieldOtherPin), "settingsLabel"));
    auto* pin = new QLineEdit;
    pin->setObjectName(QStringLiteral("linkDialogPin"));
    PinField(pin, QString::fromUtf8(devicelink::kFieldOtherPin));
    pin->setMaximumWidth(kBodyWidth / 2);
    layout->addWidget(pin, 0, Qt::AlignLeft);
    auto* buttons = new QDialogButtonBox;
    QPushButton* confirm = buttons->addButton(
        QString::fromUtf8(destroy ? devicelink::kActionDestroy : devicelink::kActionCheck), QDialogButtonBox::AcceptRole);
    confirm->setObjectName(QStringLiteral("linkDialogConfirm"));
    if (destroy) {
        confirm->setProperty("role", QStringLiteral("danger"));
    }
    confirm->setEnabled(false);
    buttons->addButton(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(pin, &QLineEdit::textChanged, confirm,
            [confirm](const QString& text) { confirm->setEnabled(devicelink::FourDigits(text)); });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, dialog, pin, kind, peerId] {
        if (!devicelink::FourDigits(pin->text())) {
            return;
        }
        const QString typed = pin->text();
        pin->clear();
        dialog->accept();
        if (kind == LinkedActionKind::Destroy) {
            risks_->setChecked(false);
        } else {
            verifyShown_ = true;
        }
        qCDebug(lcLinkedPage) << "action" << static_cast<int>(kind) << "confirmed";
        send_(kind == LinkedActionKind::Destroy ? person_actions::kDestroy : person_actions::kVerifyDestroyPin,
              {{QStringLiteral("peer_id"), peerId}, {QStringLiteral("pin"), typed}});
    });
    dialog_ = dialog;
    dialog->open();
}

void LinkedDevicesPage::AskUnlink() {
    const QString peerId = CardPeer();
    if (peerId.isEmpty() || dialog_) {
        return;
    }
    auto* box = new QMessageBox(this);
    box->setObjectName(QStringLiteral("linkUnlinkConfirm"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->setWindowTitle(QString::fromUtf8(devicelink::kActionUnlink));
    box->setText(devicelink::UnlinkConfirmText(peerId));
    QPushButton* yes = box->addButton(QString::fromUtf8(devicelink::kActionUnlink), QMessageBox::DestructiveRole);
    yes->setObjectName(QStringLiteral("linkUnlinkYes"));
    box->setDefaultButton(box->addButton(QMessageBox::Cancel));
    connect(box, &QMessageBox::buttonClicked, this, [this, yes, peerId](QAbstractButton* button) {
        if (button != yes) {
            qCDebug(lcLinkedPage) << "unlink cancelled";
            return;
        }
        risks_->setChecked(false);
        qCDebug(lcLinkedPage) << "unlink confirmed";
        send_(person_actions::kUnlink, {{QStringLiteral("peer_id"), peerId}});
    });
    dialog_ = box;
    box->open();
}

void LinkedDevicesPage::ShowQr() {
    const std::optional<LinkRun>& run = store_->linkedDevices.run;
    if (!run || !run->wordsReleased || run->words.isEmpty()) {
        qCDebug(lcLinkedPage) << "qr code asked for an offer not live; nothing shown";
        return;
    }
    const QPoint topLeft = readout_->mapToGlobal(QPoint(readout_->width() + kPad, 0));
    qrOverlay_->Open({.handleId = run->handleId, .words = run->words.join(QLatin1Char(' ')), .topLeft = topLeft});
}

}  
