
#include "src/ui/messenger/call_popups.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLoggingCategory>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <optional>

#include "src/core/store_calls.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

using theme::Role;

constexpr int kPopupWidth = 300;
constexpr double kPopupRadius = 12;
constexpr int kPopupPadX = 20;
constexpr int kPopupPadTop = 18;
constexpr int kPopupPadBottom = 20;
constexpr int kPopupSpacing = 8;
constexpr int kTitleGap = 4;
constexpr int kRowPadLeft = 18;
constexpr int kRowPadY = 8;
constexpr int kRowPadRight = 12;
constexpr int kModeGlyphWidth = 28;
constexpr int kModeGlyphGap = 18;
constexpr double kModeGlyphScale = 15.0 / theme::kBaseFontPt;
constexpr int kRingWidth = 340;
constexpr int kRingPadLeft = 22;
constexpr int kRingPadTop = 20;
constexpr int kRingPadRight = 14;
constexpr int kRingPadBottom = 12;
constexpr int kRingSpacing = 12;
constexpr double kRingGlyphScale = 17.0 / theme::kBaseFontPt;
constexpr double kRingTitleScale = 14.0 / theme::kBaseFontPt;
constexpr int kStatsWidth = 280;
constexpr int kStatsPadX = 22;
constexpr int kStatsPadTop = 16;
constexpr int kStatsPadBottom = 18;
constexpr int kStatsSpacing = 3;
constexpr int kStatsTitleGap = 6;
constexpr double kStatsTitleScale = 10.0 / theme::kBaseFontPt;
constexpr double kStatsRowScale = 9.0 / theme::kBaseFontPt;
constexpr qsizetype kStatsIdChars = 16;

QString LabelStyle(const QColor& colour, double pointSize) {
    return QStringLiteral("color: %1; background: transparent; font-size: %2pt;")
        .arg(colour.name())
        .arg(pointSize, 0, 'f', 1);
}

}  

CallStatsPopup::CallStatsPopup(const theme::Theme& theme, QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint), theme_(&theme) {
    setObjectName(QStringLiteral("messengerCallStats"));
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(kStatsWidth);
    ensurePolished();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kStatsPadX, kStatsPadTop, kStatsPadX, kStatsPadBottom);
    layout->setSpacing(kStatsSpacing);
    Title(layout, QStringLiteral("Call diagnostics"));
    callId_ = Row(layout, {.words = QStringLiteral("call id"), .name = QStringLiteral("messengerCallStatsCallId")});
    mic_ = Side(layout, {.title = {.words = QStringLiteral("mic ↑"), .name = QStringLiteral("messengerCallStatsMic")},
                         .framesWords = QStringLiteral("frames out"),
                         .framesField = &StreamSide::framesOut});
    spk_ = Side(layout, {.title = {.words = QStringLiteral("spk ↓"), .name = QStringLiteral("messengerCallStatsSpk")},
                         .framesWords = QStringLiteral("frames in"),
                         .framesField = &StreamSide::framesIn});
}

void CallStatsPopup::Title(QVBoxLayout* layout, const QString& words) {
    auto* title = new QLabel(words);
    title->setStyleSheet(LabelStyle(theme::Color(*theme_, Role::FgPrimary), font().pointSizeF() * kStatsTitleScale) +
                         QStringLiteral(" font-weight: 600;"));
    layout->addSpacing(kStatsTitleGap);
    layout->addWidget(title);
}

QLabel* CallStatsPopup::Row(QVBoxLayout* layout, const Named& row) {
    const double pointSize = font().pointSizeF() * kStatsRowScale;
    auto* line = new QHBoxLayout;
    auto* keyLabel = new QLabel(row.words);
    keyLabel->setObjectName(row.name + QStringLiteral("Key"));
    keyLabel->setStyleSheet(LabelStyle(theme::Color(*theme_, Role::FgDim), pointSize));
    line->addWidget(keyLabel);
    line->addStretch(1);
    auto* value = new QLabel(callwidgets::kNoValue.toString());
    value->setObjectName(row.name);
    value->setTextFormat(Qt::PlainText);
    value->setStyleSheet(LabelStyle(theme::Color(*theme_, Role::FgPrimary), pointSize) +
                         QStringLiteral(" font-family: monospace;"));
    line->addWidget(value);
    layout->addLayout(line);
    return value;
}

CallStatsPopup::SideRows CallStatsPopup::Side(QVBoxLayout* layout, const SideSpec& side) {
    const QString& name = side.title.name;
    Title(layout, side.title.words);
    SideRows rows;
    rows.frames = Row(layout, {.words = side.framesWords, .name = name + QStringLiteral("Frames")});
    rows.age = Row(layout, {.words = QStringLiteral("sample age"), .name = name + QStringLiteral("Age")});
    rows.jitter = Row(layout, {.words = QStringLiteral("jitter"), .name = name + QStringLiteral("Jitter")});
    rows.framesField = side.framesField;
    return rows;
}

void CallStatsPopup::Refresh(const QString& callId, const CallStream& stream, qint64 nowMs) {
    callId_->setText(callId.left(kStatsIdChars));
    const auto fill = [nowMs](const SideRows& rows, const std::optional<StreamSide>& side) {
        const StreamSide sample = side.value_or(StreamSide{});
        rows.frames->setText(QString::number(sample.*rows.framesField));
        rows.age->setText(side.has_value() && sample.lastSampleMs > 0
                              ? QStringLiteral("%1ms").arg(nowMs - sample.lastSampleMs)
                              : callwidgets::kNoValue.toString());
        rows.jitter->setText(side.has_value() ? QStringLiteral("%1ms").arg(sample.jitterMs, 0, 'f', 1)
                                              : callwidgets::kNoValue.toString());
    };
    fill(mic_, stream.mic);
    fill(spk_, stream.spk);
}

void CallStatsPopup::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgCallPopup));
    constexpr double kHalfPen = 0.5;
    painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kPopupRadius,
                            kPopupRadius);
}

StartCallPopup::StartCallPopup(const QString& chatId, const theme::Theme& theme, QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint), chatId_(chatId), theme_(&theme) {
    setObjectName(QStringLiteral("messengerStartCall"));
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(kPopupWidth);
    ensurePolished();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kPopupPadX, kPopupPadTop, kPopupPadX, kPopupPadBottom);
    layout->setSpacing(kPopupSpacing);
    auto* title = new QLabel(QStringLiteral("Start call"));
    title->setObjectName(QStringLiteral("messengerStartCallTitle"));
    layout->addWidget(title);
    layout->addSpacing(kTitleGap);
    layout->addWidget(Row({.glyph = callwidgets::kHeadset, .name = u"Voice call", .note = u"audio only", .video = false}));
    layout->addWidget(
        Row({.glyph = callwidgets::kVideo, .name = u"Video call", .note = u"audio + video", .video = true}));
}

QWidget* StartCallPopup::Row(const Mode& mode) {
    const char16_t glyph = mode.glyph;
    const QString label = mode.name.toString();
    const QString sublabel = mode.note.toString();
    const bool video = mode.video;
    auto* row = new QPushButton;
    row->setObjectName(video ? QStringLiteral("messengerStartVideoCall") : QStringLiteral("messengerStartVoiceCall"));
    row->setAccessibleName(label);
    row->setCursor(Qt::PointingHandCursor);
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(kRowPadLeft, kRowPadY, kRowPadRight, kRowPadY);
    rowLayout->setSpacing(0);
    auto* mark = new QLabel(QString(QChar(glyph)));
    mark->setObjectName(QStringLiteral("messengerCallModeGlyph"));
    mark->setFixedWidth(kModeGlyphWidth);
    mark->setStyleSheet(QStringLiteral("font-family: \"%1\"; font-weight: 900; font-size: %2pt;")
                            .arg(callwidgets::IconFamily())
                            .arg(font().pointSizeF() * kModeGlyphScale, 0, 'f', 1));
    rowLayout->addWidget(mark);
    rowLayout->addSpacing(kModeGlyphGap);
    auto* words = new QVBoxLayout;
    words->setContentsMargins(0, 0, 0, 0);
    words->setSpacing(0);
    auto* name = new QLabel(label);
    name->setObjectName(QStringLiteral("messengerCallModeName"));
    words->addWidget(name);
    auto* under = new QLabel(sublabel);
    under->setObjectName(QStringLiteral("messengerCallModeNote"));
    words->addWidget(under);
    rowLayout->addLayout(words, 1);
    for (QLabel* part : {mark, name, under}) {
        part->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    row->setMinimumHeight(rowLayout->sizeHint().height());
    connect(row, &QPushButton::clicked, this, [this, video] {
        qCDebug(lcCallUi) << "start popup: picked" << (video ? "video" : "voice") << "for chat" << chatId_;
        emit Picked(chatId_, video);
        close();
    });
    return row;
}

void StartCallPopup::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgCallPopup));
    constexpr double kHalfPen = 0.5;
    painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kPopupRadius,
                            kPopupRadius);
}

RingPopup::RingPopup(QWidget* parent)
    : QWidget(parent),
      theme_(&theme::DefaultTheme()),
      glyph_(new QLabel),
      title_(new QLabel),
      from_(new QLabel),
      words_(new QLabel),
      silence_(new QPushButton(QStringLiteral("Silence"))),
      decline_(new QPushButton(QStringLiteral("Decline"))),
      answer_(new QPushButton(QStringLiteral("Answer"))),
      wordsClear_(new QTimer(this)) {
    setObjectName(QStringLiteral("messengerRing"));
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(kRingWidth);
    glyph_->setObjectName(QStringLiteral("messengerRingGlyph"));
    title_->setObjectName(QStringLiteral("messengerRingTitle"));
    from_->setObjectName(QStringLiteral("messengerRingFrom"));
    words_->setObjectName(QStringLiteral("messengerRingWords"));
    silence_->setObjectName(QStringLiteral("messengerRingSilence"));
    decline_->setObjectName(QStringLiteral("messengerRingDecline"));
    answer_->setObjectName(QStringLiteral("messengerRingAnswer"));
    for (QLabel* label : {title_, from_, words_}) {
        label->setTextFormat(Qt::PlainText);
    }
    for (QPushButton* button : {silence_, decline_, answer_}) {
        button->setFlat(true);
        button->setCursor(Qt::PointingHandCursor);
    }
    words_->setWordWrap(true);
    words_->hide();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kRingPadLeft, kRingPadTop, kRingPadRight, kRingPadBottom);
    layout->setSpacing(kRingSpacing);
    auto* top = new QHBoxLayout;
    top->setSpacing(kRingSpacing);
    top->addWidget(glyph_);
    top->addWidget(title_, 1);
    layout->addLayout(top);
    layout->addWidget(from_);
    layout->addWidget(words_);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(silence_);
    buttons->addWidget(decline_);
    buttons->addWidget(answer_);
    layout->addLayout(buttons);
    wordsClear_->setSingleShot(true);
    wordsClear_->setInterval(callwidgets::kWordsFor);
    connect(wordsClear_, &QTimer::timeout, this, [this] {
        words_->clear();
        words_->hide();
        adjustSize();
        Place();
    });
    connect(answer_, &QPushButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "ring popup: answer asked for call" << callId_;
        emit AnswerWanted(callId_);
    });
    connect(decline_, &QPushButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "ring popup: decline asked for call" << callId_;
        emit DeclineWanted(callId_);
    });
    connect(silence_, &QPushButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "ring popup: silence asked for call" << callId_;
        emit SilenceWanted(callId_);
    });
    if (parent != nullptr) {
        parent->installEventFilter(this);
    }
    hide();
}

bool RingPopup::Ring(const QString& callId, bool video, const QString& from, bool declineOnly) {
    if (!isHidden() && callId == callId_ && declineOnly == declineOnly_ && from == fromName_) {
        return false;
    }
    declineOnly_ = declineOnly;
    fromName_ = from;
    const bool fresh = callId != callId_;
    if (fresh) {
        qCDebug(lcCallUi) << "ring popup shows call" << callId << (video ? "video" : "audio") << "decline only"
                          << declineOnly;
        words_->clear();
        words_->hide();
        wordsClear_->stop();
    }
    callId_ = callId;
    const double base = font().pointSizeF();
    glyph_->setText(QString(QChar(video ? callwidgets::kVideo : callwidgets::kHeadset)));
    glyph_->setStyleSheet(QStringLiteral("font-family: \"%1\"; font-weight: 900; font-size: %2pt;")
                              .arg(callwidgets::IconFamily())
                              .arg(base * kRingGlyphScale, 0, 'f', 1));
    title_->setText(video ? QStringLiteral("Incoming video call") : QStringLiteral("Incoming audio call"));
    title_->setStyleSheet(QStringLiteral("font-size: %1pt;").arg(base * kRingTitleScale, 0, 'f', 1));
    from_->setText(QStringLiteral("From: %1").arg(from));
    answer_->setVisible(!declineOnly);
    show();
    raise();
    adjustSize();
    Place();
    return fresh;
}

void RingPopup::Close() {
    if (!callId_.isEmpty()) {
        qCDebug(lcCallUi) << "ring popup closed, call" << callId_;
    }
    callId_.clear();
    wordsClear_->stop();
    hide();
}

void RingPopup::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    update();
}

void RingPopup::ShowWords(const QString& words) {
    qCDebug(lcCallUi) << "ring popup shows error words for call" << callId_;
    words_->setText(words);
    words_->show();
    wordsClear_->start();
    adjustSize();
    Place();
}

void RingPopup::Place() {
    if (parentWidget() != nullptr) {
        move((parentWidget()->width() - width()) / 2, (parentWidget()->height() - height()) / 2);
    }
}

bool RingPopup::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        Place();
    }
    return QWidget::eventFilter(watched, event);
}

void RingPopup::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgCallPopup));
    constexpr double kHalfPen = 0.5;
    painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kPopupRadius,
                            kPopupRadius);
}

}  
