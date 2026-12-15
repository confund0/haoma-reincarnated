
#include "src/ui/messenger/status_tab.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QScrollArea>
#include <QStyle>

#include <array>
#include <chrono>
#include <optional>

#include "src/core/notices.h"
#include "src/core/status.h"
#include "src/ui/messenger/status_light.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcStatusTab, "haoma.statustab")

constexpr int kPad = 16;
constexpr int kGap = 6;
constexpr int kBodyWidth = 560;
constexpr int kColumnWidth = 220;
constexpr int kNameWidth = 200;
constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 3600;
constexpr qint64 kDay = 86'400;
constexpr qsizetype kShortId = 8;

const auto kAppStarted = std::chrono::steady_clock::now();

constexpr std::array<QLatin1StringView, 3> kSectionWords{
    QLatin1StringView("Info"), QLatin1StringView("Tor"), QLatin1StringView("Logs")};

enum class Tone : std::uint8_t { Ok, Warn, Bad, Dim };

QLatin1StringView ToneWord(Tone tone) {
    switch (tone) {
        case Tone::Ok:
            return QLatin1StringView("ok");
        case Tone::Warn:
            return QLatin1StringView("warn");
        case Tone::Bad:
            return QLatin1StringView("bad");
        case Tone::Dim:
            return QLatin1StringView("dim");
    }
    return QLatin1StringView("dim");
}

QString HumanAge(qint64 seconds) {
    const qint64 secs = seconds < 0 ? 0 : seconds;
    if (secs < kMinute) {
        return QStringLiteral("%1s").arg(secs);
    }
    if (secs < kHour) {
        return QStringLiteral("%1m").arg(secs / kMinute);
    }
    if (secs < kDay) {
        return QStringLiteral("%1h").arg(secs / kHour);
    }
    return QStringLiteral("%1d").arg(secs / kDay);
}

void SetValue(QLabel* label, const QString& text, Tone tone) {
    label->setText(text);
    const QLatin1StringView word = ToneWord(tone);
    if (label->property("tone").toString() != word) {
        label->setProperty("tone", QString(word));
        label->style()->unpolish(label);
        label->style()->polish(label);
    }
}

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setWordWrap(true);
    return label;
}

void AddGroup(QVBoxLayout* layout, const QString& title, bool first) {
    if (!first) {
        layout->addSpacing(kGap);
        auto* line = new QFrame;
        line->setObjectName(QStringLiteral("settingsDivider"));
        line->setFrameShape(QFrame::NoFrame);
        line->setFixedHeight(1);
        line->setAttribute(Qt::WA_StyledBackground);
        layout->addWidget(line);
        layout->addSpacing(kGap);
    }
    QLabel* label = Words(title.toUpper(), "settingsGroup");
    label->setAccessibleName(title);
    layout->addWidget(label);
}

QWidget* Scrolled(QWidget* body) {
    auto* scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    return scroll;
}

QVBoxLayout* BodyLayout(QWidget* body) {
    body->setObjectName(QStringLiteral("settingsBody"));
    body->setMaximumWidth(kBodyWidth);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(kPad, kPad, kPad, kPad);
    layout->setSpacing(kGap);
    return layout;
}

void SetProbe(QLabel* value, std::optional<ReachState> reach, qint64 nowSecs) {
    if (!reach) {
        SetValue(value, QStringLiteral("pending"), Tone::Warn);
        return;
    }
    const QString verb = reach->ok ? QStringLiteral("ok") : QStringLiteral("failed");
    SetValue(value, QStringLiteral("%1 · %2 ago").arg(verb, HumanAge(nowSecs - reach->at)),
             reach->ok ? Tone::Ok : Tone::Bad);
}

void SetVersion(QLabel* value, const SystemProcess& process) {
    if (process.version.isEmpty()) {
        SetValue(value, QStringLiteral("(unwired)"), Tone::Dim);
        return;
    }
    SetValue(value, process.version, Tone::Ok);
}

void SetUptime(QLabel* value, const SystemProcess& process, qint64 nowSecs) {
    if (process.startedAt.isEmpty()) {
        SetValue(value, QStringLiteral("(unwired)"), Tone::Dim);
        return;
    }
    const QDateTime started = QDateTime::fromString(process.startedAt, Qt::ISODateWithMs);
    if (!started.isValid()) {
        SetValue(value, QStringLiteral("?"), Tone::Dim);
        return;
    }
    SetValue(value, HumanAge(nowSecs - started.toSecsSinceEpoch()), Tone::Ok);
}

}  

StatusTab::StatusTab(const Store* store, QWidget* parent)
    : QWidget(parent), store_(store), sections_(new QStackedWidget), tick_(this) {
    setObjectName(QStringLiteral("messengerStatusTab"));

    auto* column = new QWidget;
    column->setObjectName(QStringLiteral("settingsColumn"));
    column->setFixedWidth(kColumnWidth);
    auto* columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(0, kGap, 0, kGap);
    columnLayout->setSpacing(0);
    for (std::size_t index = 0; index < kSectionWords.size(); ++index) {
        auto* item = new QPushButton(QString(kSectionWords.at(index)));
        item->setObjectName(QStringLiteral("settingsSectionItem"));
        item->setCheckable(true);
        item->setAutoExclusive(true);
        item->setFocusPolicy(Qt::TabFocus);
        connect(item, &QPushButton::clicked, this, [this, index] { Show(static_cast<int>(index)); });
        columnLayout->addWidget(item);
        sectionItems_.append(item);
    }
    columnLayout->addStretch(1);
    sections_->addWidget(BuildInfo());
    sections_->addWidget(BuildTor());
    auto* logs = new QWidget;
    QVBoxLayout* logsLayout = BodyLayout(logs);
    exportLogs_ = new QPushButton(QStringLiteral("Export"));
    exportLogs_->setObjectName(QStringLiteral("settingsAction"));
    connect(exportLogs_, &QPushButton::clicked, this, &StatusTab::ExportLogsWanted);
    auto* exportLine = new QHBoxLayout;
    exportLine->addWidget(exportLogs_);
    exportLine->addStretch(1);
    logsLayout->addLayout(exportLine);
    logsLayout->addStretch(1);
    sections_->addWidget(Scrolled(logs));

    auto* columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(0);
    columns->addWidget(column);
    columns->addWidget(sections_, 1);
    auto* title = new QLabel(QStringLiteral("Status"));
    title->setObjectName(QStringLiteral("settingsTitle"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(title);
    layout->addLayout(columns, 1);

    tick_.setInterval(StatusLight::kTick);
    connect(&tick_, &QTimer::timeout, this, &StatusTab::Follow);

    Show(0);
    Follow();
}

void StatusTab::Show(int section) {
    if (section < 0 || section >= sections_->count()) {
        return;
    }
    sections_->setCurrentIndex(section);
    sectionItems_.at(section)->setChecked(true);
    qCDebug(lcStatusTab) << "section shown:" << kSectionWords.at(static_cast<std::size_t>(section));
}

StatusTab::Row StatusTab::AddRow(QVBoxLayout* layout, const QString& name) {
    auto* line = new QWidget;
    auto* lineLayout = new QHBoxLayout(line);
    lineLayout->setContentsMargins(0, 0, 0, 0);
    lineLayout->setSpacing(kGap);
    Row row{.name = Words(name, "statusName"), .value = Words(QString(), "statusValue")};
    row.name->setFixedWidth(kNameWidth);
    lineLayout->addWidget(row.name);
    lineLayout->addWidget(row.value, 1);
    layout->addWidget(line);
    return row;
}

QWidget* StatusTab::BuildInfo() {
    auto* body = new QWidget;
    QVBoxLayout* layout = BodyLayout(body);
    notices_ = new QWidget;
    noticesLayout_ = new QVBoxLayout(notices_);
    noticesLayout_->setContentsMargins(0, 0, 0, 0);
    noticesLayout_->setSpacing(kGap);
    notices_->hide();
    layout->addWidget(notices_);
    AddGroup(layout, QStringLiteral("Connectivity"), true);
    ipc_ = AddRow(layout, QStringLiteral("IPC ↔ haoma"));
    haomad_ = AddRow(layout, QStringLiteral("haomad reachable"));
    bootstrap_ = AddRow(layout, QStringLiteral("Tor bootstrap"));
    external_ = AddRow(layout, QStringLiteral("Tor external probe"));
    selfProbe_ = AddRow(layout, QStringLiteral("Tor self-probe"));
    AddGroup(layout, QStringLiteral("Identity & versions"), false);
    nick_ = AddRow(layout, QStringLiteral("Self-nick"));
    notesVersion_ = AddRow(layout, QStringLiteral("haoma-notes"));
    haomaVersion_ = AddRow(layout, QStringLiteral("haoma"));
    haomadVersion_ = AddRow(layout, QStringLiteral("haomad"));
    torVersion_ = AddRow(layout, QStringLiteral("tor"));
    AddGroup(layout, QStringLiteral("Uptimes"), false);
    notesUptime_ = AddRow(layout, QStringLiteral("haoma-notes"));
    haomaUptime_ = AddRow(layout, QStringLiteral("haoma"));
    haomadUptime_ = AddRow(layout, QStringLiteral("haomad"));
    torUptime_ = AddRow(layout, QStringLiteral("tor"));
    AddGroup(layout, QStringLiteral("Binaries (SHA-256)"), false);
    auto* binaries = new QWidget;
    binariesLayout_ = new QVBoxLayout(binaries);
    binariesLayout_->setContentsMargins(0, 0, 0, 0);
    binariesLayout_->setSpacing(kGap);
    layout->addWidget(binaries);
    layout->addStretch(1);
    return Scrolled(body);
}

QWidget* StatusTab::BuildTor() {
    auto* body = new QWidget;
    QVBoxLayout* layout = BodyLayout(body);
    torHealth_ = Words(QString(), "statusValue");
    layout->addWidget(torHealth_);
    torTorVersion_ = AddRow(layout, QStringLiteral("tor"));
    torExternal_ = AddRow(layout, QStringLiteral("Tor external probe"));
    layout->addSpacing(kGap);
    slots_ = Words(QString(), "settingsGroup");
    layout->addWidget(slots_);
    noSlots_ = Words(QStringLiteral("No onions published yet — pair a peer to mint one."), "settingsInfo");
    layout->addWidget(noSlots_);
    layout->addSpacing(kGap);
    resetTor_ = new QPushButton(QStringLiteral("Reset Tor"));
    resetTor_->setObjectName(QStringLiteral("settingsAction"));
    connect(resetTor_, &QPushButton::clicked, this, &StatusTab::ResetTorWanted);
    auto* buttonLine = new QHBoxLayout;
    buttonLine->addWidget(resetTor_);
    buttonLine->addStretch(1);
    layout->addLayout(buttonLine);
    layout->addStretch(1);
    return Scrolled(body);
}

void StatusTab::Follow() {
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
    FollowNotices(QDateTime::currentMSecsSinceEpoch());
    FollowConnectivity(nowSecs);
    FollowVersions(nowSecs);
    FollowBinaries();
    FollowTor(nowSecs);
}

void StatusTab::FollowConnectivity(qint64 nowSecs) {
    const StatusPart& status = store_->status;
    const BackendStatus& backend = status.backend;
    const bool connected = store_->session.haomaConnected;
    SetValue(ipc_.value, connected ? QStringLiteral("ok") : QStringLiteral("down"), connected ? Tone::Ok : Tone::Bad);
    SetValue(haomad_.value, backend.backendReachable ? QStringLiteral("ok") : QStringLiteral("unreachable"),
             backend.backendReachable ? Tone::Ok : Tone::Bad);
    if (backend.torUnreachable) {
        SetValue(bootstrap_.value, QStringLiteral("unreachable"), Tone::Bad);
    } else if (!backend.torReady) {
        SetValue(bootstrap_.value, QStringLiteral("bootstrapping %1%").arg(backend.torBootstrap), Tone::Warn);
    } else {
        SetValue(bootstrap_.value, QStringLiteral("ready (100%)"), Tone::Ok);
    }
    SetProbe(external_.value, status::MiddleReach(status), nowSecs);

    if (status.selfReach.isEmpty()) {
        bool paired = false;
        for (const PeerEntry& peer : store_->contacts.rows) {
            paired = paired || peer.retiredAt == 0;
        }
        selfProbe_.name->setText(QStringLiteral("Tor self-probe"));
        SetValue(selfProbe_.value, paired ? QStringLiteral("pending") : QStringLiteral("no peers paired yet"),
                 Tone::Warn);
        return;
    }
    QString freshest;
    ReachState reach;
    for (auto it = status.selfReach.cbegin(); it != status.selfReach.cend(); ++it) {
        const bool newer = it.value().at > reach.at;
        const bool tieSmaller = it.value().at == reach.at && it.key() < freshest;
        if (freshest.isEmpty() || newer || tieSmaller) {
            freshest = it.key();
            reach = it.value();
        }
    }
    QString label = freshest.left(kShortId);
    for (const PeerEntry& peer : store_->contacts.rows) {
        if (peer.id == freshest && !peer.label.isEmpty()) {
            label = peer.label;
        }
    }
    selfProbe_.name->setText(QStringLiteral("Tor self-probe (%1)").arg(label));
    SetProbe(selfProbe_.value, reach, nowSecs);
}

void StatusTab::FollowVersions(qint64 nowSecs) {
    const QString& nick = store_->settings.selfNick;
    SetValue(nick_.value, nick.isEmpty() ? QStringLiteral("(unset)") : nick,
             nick.isEmpty() || store_->settings.selfNickIsDefault ? Tone::Warn : Tone::Ok);
    SetValue(notesVersion_.value, QCoreApplication::applicationVersion(), Tone::Ok);
    const SystemInfo& system = store_->status.system;
    SetVersion(haomaVersion_.value, system.haoma);
    SetVersion(haomadVersion_.value, system.haomad);
    SetVersion(torVersion_.value, system.tor);
    const auto running = std::chrono::steady_clock::now() - kAppStarted;
    SetValue(notesUptime_.value, HumanAge(std::chrono::duration_cast<std::chrono::seconds>(running).count()),
             Tone::Ok);
    SetUptime(haomaUptime_.value, system.haoma, nowSecs);
    SetUptime(haomadUptime_.value, system.haomad, nowSecs);
    SetUptime(torUptime_.value, system.tor, nowSecs);
}

void StatusTab::FollowBinaries() {
    const QList<BinaryHash>& binaries = store_->status.binaries;
    if (binariesShown_ == binaries.size()) {
        return;
    }
    binariesShown_ = binaries.size();
    while (QLayoutItem* item = binariesLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (binaries.isEmpty()) {
        binariesLayout_->addWidget(Words(QStringLiteral("(computing…)"), "settingsInfo"));
        return;
    }
    for (const BinaryHash& binary : binaries) {
        const Row row = AddRow(binariesLayout_, binary.name);
        const bool missing = binary.sha256 == QLatin1StringView("missing");
        SetValue(row.value, binary.sha256, missing ? Tone::Warn : Tone::Dim);
        row.value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
}

void StatusTab::FollowTor(qint64 nowSecs) {
    const StatusPart& status = store_->status;
    const BackendStatus& backend = status.backend;
    if (status.backendPushes == 0) {
        SetValue(torHealth_, QStringLiteral("tor: …"), Tone::Dim);
    } else if (backend.torUnreachable) {
        SetValue(torHealth_, QStringLiteral("tor: unreachable"), Tone::Bad);
    } else if (!backend.torReady) {
        SetValue(torHealth_, QStringLiteral("tor: bootstrapping %1%").arg(backend.torBootstrap), Tone::Warn);
    } else {
        SetValue(torHealth_, QStringLiteral("tor: ready (100%)"), Tone::Ok);
    }
    SetVersion(torTorVersion_.value, status.system.tor);
    SetProbe(torExternal_.value, status::MiddleReach(status), nowSecs);
    slots_->setText(QStringLiteral("Onion slots (%1)").arg(backend.onionCount));
    noSlots_->setVisible(status.backendPushes != 0 && backend.onionCount == 0);
    resetTor_->setEnabled(status.resetId.isEmpty());
    exportLogs_->setEnabled(status.exportId.isEmpty() && status.resetId.isEmpty());
}

void StatusTab::FollowNotices(qint64 nowMs) {
    const StatusPart& status = store_->status;
    const QList<notices::Notice> live = notices::Live(status, nowMs);
    const bool waiting = !status.snoozeId.isEmpty();
    const QString label = notices::SnoozeLabel(status, live);
    QString key = (waiting ? QStringLiteral("waiting ") : QString()) + label;
    for (const notices::Notice& notice : live) {
        key += QLatin1Char('\n') + notice.id + QLatin1Char(' ') + notice.body;
    }
    if (key == noticesShown_) {
        return;
    }
    noticesShown_ = key;
    qCDebug(lcStatusTab) << "notices shown:" << live.size() << "snooze out" << waiting;
    while (QLayoutItem* item = noticesLayout_->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    notices_->setVisible(!live.isEmpty());
    if (live.isEmpty()) {
        return;
    }
    QLabel* group = Words(QStringLiteral("NOTICES"), "settingsGroup");
    group->setAccessibleName(QStringLiteral("Notices"));
    noticesLayout_->addWidget(group);
    for (const notices::Notice& notice : live) {
        const Tone tone = notice.severity == notices::Severity::Severe ? Tone::Bad
                          : notice.severity == notices::Severity::Warn ? Tone::Warn
                                                                       : Tone::Ok;
        auto* head = new QWidget;
        auto* headLayout = new QHBoxLayout(head);
        headLayout->setContentsMargins(0, kGap, 0, 0);
        headLayout->setSpacing(kGap);
        auto* glyph = new QLabel;
        glyph->setObjectName(QStringLiteral("noticeGlyph"));
        SetValue(glyph, notice.severity == notices::Severity::Severe ? QStringLiteral("!!")
                        : notice.severity == notices::Severity::Warn ? QStringLiteral("!")
                                                                     : QStringLiteral("i"),
                 tone);
        auto* title = new QLabel;
        title->setObjectName(QStringLiteral("noticeTitle"));
        SetValue(title, notice.title, tone);
        headLayout->addWidget(glyph);
        headLayout->addWidget(title, 1);
        noticesLayout_->addWidget(head);
        noticesLayout_->addWidget(Words(notice.body, "settingsInfo"));
    }
    auto* snooze = new QPushButton(label);
    snooze->setObjectName(QStringLiteral("noticesSnooze"));
    snooze->setEnabled(!waiting);
    connect(snooze, &QPushButton::clicked, this, &StatusTab::SnoozeWanted);
    auto* snoozeLine = new QWidget;
    auto* snoozeLayout = new QHBoxLayout(snoozeLine);
    snoozeLayout->setContentsMargins(0, kGap, 0, 0);
    snoozeLayout->addWidget(snooze);
    snoozeLayout->addStretch(1);
    noticesLayout_->addWidget(snoozeLine);
    noticesLayout_->addSpacing(kGap);
    auto* line = new QFrame;
    line->setObjectName(QStringLiteral("settingsDivider"));
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    line->setAttribute(Qt::WA_StyledBackground);
    noticesLayout_->addWidget(line);
    noticesLayout_->addSpacing(kGap);
}

void StatusTab::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    Follow();
    tick_.start();
}

void StatusTab::hideEvent(QHideEvent* event) {
    tick_.stop();
    QWidget::hideEvent(event);
}

}  
