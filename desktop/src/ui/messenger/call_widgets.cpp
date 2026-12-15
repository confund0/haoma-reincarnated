
#include "src/ui/messenger/call_widgets.h"

#include <QDateTime>
#include <QEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QLabel>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>
#include <chrono>
#include <cstdint>

#include "src/core/calls.h"
#include "src/core/store_calls.h"
#include "src/ui/messenger/call_levels.h"
#include "src/ui/messenger/call_popups.h"
#include "src/ui/messenger/call_route_popup.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {

Q_LOGGING_CATEGORY(lcCallUi, "haoma.messenger.calls")

namespace {

using theme::Role;

constexpr QLatin1StringView kIconFont(":/fonts/fa_solid.otf");
constexpr QLatin1StringView kBrandsFont(":/fonts/fa_brands.otf");
constexpr QStringView kWordsCalling(u"Calling…");
constexpr QStringView kWordsRinging(u"Ringing…");

constexpr double kDotScale = 8.0 / theme::kBaseFontPt;
constexpr double kStatusScale = 10.0 / theme::kBaseFontPt;
constexpr double kEndScale = 9.0 / theme::kBaseFontPt;
constexpr int kPillHeight = 28;
constexpr int kPillPadLeft = 14;
constexpr int kPillPadRight = 8;
constexpr int kDotGap = 6;
constexpr int kButtonGap = 18;
constexpr int kEndSize = 22;
constexpr int kLevelsGap = 20;
constexpr int kScreenGap = 24;
constexpr int kScreenSize = 28;
constexpr double kScreenScale = 12.0 / theme::kBaseFontPt;
constexpr int kFlashMs = 1500;
constexpr double kFlashHold = 0.3;
constexpr double kHoverRadius = 6;
constexpr std::int64_t kSecsPerMinute = 60;
constexpr std::chrono::milliseconds kTickTime{1000};
constexpr int kChipHeight = 20;
constexpr int kChipRadius = 10;
constexpr int kChipPadX = 8;
constexpr int kChipAlpha = 51;
constexpr int kChipLoudAlpha = 102;
constexpr int kStatsGap = 10;
constexpr double kChipScale = 9.0 / theme::kBaseFontPt;

struct ChipLook {
    bool loud = false;
    QColor text;
    double pointSize = 0;
    char16_t glyph = 0;
    QColor fill;
};

QString ChipStyle(const QWidget* chip, const ChipLook& look) {
    const QString fill = look.fill.isValid()
                             ? look.fill.name()
                             : QStringLiteral("rgba(0, 0, 0, %1)").arg(look.loud ? kChipLoudAlpha : kChipAlpha);
    QString style = QStringLiteral(
                        "background-color: %1; border: none; border-radius: %2px; padding: 0 %3px;"
                        " color: %4; font-size: %5pt;")
                        .arg(fill)
                        .arg(kChipRadius)
                        .arg(kChipPadX)
                        .arg(look.text.name())
                        .arg(look.pointSize, 0, 'f', 1);
    if (look.glyph != 0) {
        style += callwidgets::GlyphFont(look.glyph);
    }
    return QStringLiteral("#%1 { %2 }").arg(chip->objectName(), style);
}

void SetStyle(QWidget* widget, const QString& style) {
    if (widget->styleSheet() != style) {
        widget->setStyleSheet(style);
    }
}

Role HealthRole(calls::Health health) {
    switch (health) {
        case calls::Health::Ok:
            return Role::FgCallOk;
        case calls::Health::Warn:
            return Role::FgCallWarn;
        case calls::Health::Bad:
            break;
    }
    return Role::FgCallBad;
}

QFont Scaled(const QFont& base, double scale) {
    QFont font = base;
    if (base.pointSizeF() > 0) {
        font.setPointSizeF(base.pointSizeF() * scale);
    } else {
        font.setPixelSize(std::max(1, qRound(base.pixelSize() * scale)));
    }
    return font;
}

}  

namespace callwidgets {

QString IconFamily() {
    static const QString family = [] {
        const QStringList families = QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(kIconFont));
        qCDebug(lcCallUi) << "call glyph font loaded:" << (families.isEmpty() ? QStringLiteral("none") : families.first());
        return families.isEmpty() ? QString() : families.first();
    }();
    return family;
}

char16_t KindGlyph(const QString& kind) {
    if (kind == QLatin1StringView(calls::kKindHeadphones)) {
        return kHeadphones;
    }
    if (kind == QLatin1StringView(calls::kKindBluetooth)) {
        return kBluetooth;
    }
    if (kind == QLatin1StringView(calls::kKindMicrophone)) {
        return kMicrophone;
    }
    if (kind == QLatin1StringView(calls::kKindHeadset)) {
        return kHeadset;
    }
    return kVolumeUp;
}

QString GlyphFont(char16_t glyph) {
    if (glyph == kBluetooth) {
        static const QString brands = [] {
            const QStringList families =
                QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(kBrandsFont));
            qCDebug(lcCallUi) << "brands glyph font loaded:"
                              << (families.isEmpty() ? QStringLiteral("none") : families.first());
            return families.isEmpty() ? QString() : families.first();
        }();
        return QStringLiteral(" font-family: \"%1\"; font-weight: 400;").arg(brands);
    }
    return QStringLiteral(" font-family: \"%1\"; font-weight: 900;").arg(IconFamily());
}

QString PillStatus(const CallEntry& call, qint64 nowSecs) {
    if (call.status == QLatin1StringView(calls::kStatusAccepted)) {
        const qint64 secs = std::max<qint64>(0, nowSecs - call.startedAt);
        constexpr int kDigits = 2;
        constexpr int kBase = 10;
        return QStringLiteral("%1:%2")
            .arg(secs / kSecsPerMinute, kDigits, kBase, QLatin1Char('0'))
            .arg(secs % kSecsPerMinute, kDigits, kBase, QLatin1Char('0'));
    }
    return (call.status == QLatin1StringView(calls::kStatusRinging) ? kWordsRinging : kWordsCalling).toString();
}

}  

GlyphButton::GlyphButton(Glyph glyph, QWidget* parent)
    : QAbstractButton(parent), glyph_(glyph.codePoint), scale_(glyph.scale) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
}

void GlyphButton::SetLook(const QColor& glyph, const QColor& disc, const QColor& hover) {
    glyphColour_ = glyph;
    disc_ = disc;
    hover_ = hover;
    update();
}

void GlyphButton::enterEvent(QEnterEvent* event) {
    QAbstractButton::enterEvent(event);
    update();
}

void GlyphButton::leaveEvent(QEvent* event) {
    QAbstractButton::leaveEvent(event);
    update();
}

void GlyphButton::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    if (disc_.isValid()) {
        painter.setBrush(disc_);
        painter.drawEllipse(rect());
    } else if (underMouse()) {
        painter.setBrush(hover_);
        painter.drawRoundedRect(rect(), kHoverRadius, kHoverRadius);
    }
    QFont font = Scaled(this->font(), scale_);
    font.setFamily(callwidgets::IconFamily());
    font.setWeight(QFont::Black);
    painter.setFont(font);
    painter.setPen(glyphColour_);
    painter.drawText(rect(), Qt::AlignCenter, QString(QChar(glyph_)));
}

CallPill::CallPill(QWidget* parent)
    : QWidget(parent),
      theme_(&theme::DefaultTheme()),
      end_(new GlyphButton({.codePoint = callwidgets::kPhone, .scale = kEndScale}, this)),
      answer_(new GlyphButton({.codePoint = callwidgets::kPhone, .scale = kEndScale}, this)),
      screen_(new GlyphButton({.codePoint = callwidgets::kDesktop, .scale = kScreenScale}, this)),
      flash_(new QVariantAnimation(this)),
      stats_(new QLabel(this)),
      camera_(new QPushButton(this)),
      route_(new QPushButton(this)),
      mic_(new QPushButton(this)),
      levels_(new CallLevels(this)),
      tick_(new QTimer(this)),
      wordsClear_(new QTimer(this)) {
    setObjectName(QStringLiteral("messengerCallPill"));
    stats_->setObjectName(QStringLiteral("messengerCallStatsChip"));
    stats_->setTextFormat(Qt::RichText);
    stats_->setAlignment(Qt::AlignCenter);
    stats_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(stats_, &QLabel::customContextMenuRequested, this, [this] { OpenStats(); });
    camera_->setObjectName(QStringLiteral("messengerCallCamera"));
    camera_->setFocusPolicy(Qt::NoFocus);
    connect(camera_, &QPushButton::clicked, this, [this] {
        if (calls_ != nullptr && calls_->cameraFailed.contains(callId_)) {
            qCDebug(lcCallUi) << "camera click on call" << callId_ << "ignored: no camera";
            return;
        }
        qCDebug(lcCallUi) << "camera asked on the pill of call" << callId_;
        emit CameraWanted(callId_);
    });
    mic_->setObjectName(QStringLiteral("messengerCallMic"));
    mic_->setCursor(Qt::PointingHandCursor);
    mic_->setFocusPolicy(Qt::NoFocus);
    connect(mic_, &QPushButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "mute asked on the pill of call" << callId_;
        emit MuteWanted(callId_);
    });
    route_->setObjectName(QStringLiteral("messengerCallRouteChip"));
    route_->setCursor(Qt::PointingHandCursor);
    route_->setFocusPolicy(Qt::NoFocus);
    route_->setToolTip(QStringLiteral("Devices"));
    route_->setAccessibleName(route_->toolTip());
    connect(route_, &QPushButton::clicked, this, &CallPill::OpenRoute);
    connect(levels_, &CallLevels::VolumeWanted, this, &CallPill::AudioVolumeWanted);
    for (QWidget* chip : {static_cast<QWidget*>(stats_), static_cast<QWidget*>(camera_), static_cast<QWidget*>(route_),
                          static_cast<QWidget*>(mic_)}) {
        chip->setFixedHeight(kChipHeight);
        chip->hide();
    }
    wordsClear_->setSingleShot(true);
    wordsClear_->setInterval(callwidgets::kWordsFor);
    connect(wordsClear_, &QTimer::timeout, this, [this] {
        words_.clear();
        adjustSize();
        update();
    });
    end_->setObjectName(QStringLiteral("messengerCallEnd"));
    end_->setAccessibleName(QStringLiteral("End call"));
    end_->setToolTip(QStringLiteral("End call"));
    end_->setFixedSize(kEndSize, kEndSize);
    tick_->setInterval(kTickTime);
    connect(tick_, &QTimer::timeout, this, &CallPill::Tick);
    connect(end_, &GlyphButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "hang up asked on the pill of call" << callId_;
        emit HangUpWanted(callId_);
    });
    answer_->setObjectName(QStringLiteral("messengerCallAnswer"));
    answer_->setAccessibleName(QStringLiteral("Answer"));
    answer_->setToolTip(QStringLiteral("Answer"));
    answer_->setFixedSize(kEndSize, kEndSize);
    answer_->hide();
    connect(answer_, &GlyphButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "answer asked on the pill of call" << callId_;
        emit AnswerWanted(callId_);
    });
    screen_->setObjectName(QStringLiteral("messengerCallScreen"));
    screen_->setAccessibleName(QStringLiteral("Show the video"));
    screen_->setToolTip(QStringLiteral("Show the video"));
    screen_->setFixedSize(kScreenSize, kScreenSize);
    screen_->hide();
    connect(screen_, &GlyphButton::clicked, this, [this] {
        qCDebug(lcCallUi) << "video view asked on the pill's screen button, call" << callId_;
        emit VideoWanted(callId_);
    });
    flash_->setDuration(kFlashMs);
    connect(flash_, &QVariantAnimation::valueChanged, this, [this](const QVariant& colour) {
        screen_->SetLook(colour.value<QColor>(), theme::Color(*theme_, Role::BgUnreadCount), QColor());
    });
    SetTheme(*theme_);
    hide();
}

void CallPill::Show(const CallEntry& call) {
    if (call.callId != callId_) {
        words_.clear();
        wordsClear_->stop();
    }
    callId_ = call.callId;
    startedAt_ = call.startedAt;
    accepted_ = call.status == QLatin1StringView(calls::kStatusAccepted);
    ringingIn_ = call.direction == QLatin1StringView("in") && call.status == QLatin1StringView(calls::kStatusRinging);
    video_ = call.modalities.contains(QLatin1StringView(calls::kModalityVideo));
    if (accepted_ != tick_->isActive()) {
        qCDebug(lcCallUi) << "pill tick" << (accepted_ ? "starts" : "stops") << "for call" << callId_;
    }
    if (accepted_) {
        if (!tick_->isActive()) {
            tick_->start();
        }
    } else {
        tick_->stop();
    }
    status_ = callwidgets::PillStatus(call, QDateTime::currentSecsSinceEpoch());
    setAccessibleName(QStringLiteral("Call: %1").arg(status_));
    FollowLive();
    show();
    updateGeometry();
    adjustSize();
    update();
}

void CallPill::Hide() {
    if (!callId_.isEmpty()) {
        qCDebug(lcCallUi) << "pill hidden, call" << callId_;
    }
    callId_.clear();
    words_.clear();
    tick_->stop();
    wordsClear_->stop();
    CloseStats();
    CloseRoute();
    hide();
}

void CallPill::CloseStats() {
    if (statsPopup_ != nullptr) {
        qCDebug(lcCallUi) << "stats popup closed with the pill";
        statsPopup_->close();
        statsPopup_ = nullptr;
    }
}

void CallPill::CloseRoute() {
    if (routePopup_ != nullptr) {
        routePopup_->CloseFor("the pill");
        routePopup_ = nullptr;
    }
}

void CallPill::OpenRoute() {
    if (!routeShown_) {
        return;
    }
    qCDebug(lcCallUi) << "route popup opened for call" << callId_;
    if (routePopup_ == nullptr || !routePopup_->isVisible()) {
        routePopup_ = new CallRoutePopup(*theme_, this);
        connect(routePopup_, &CallRoutePopup::Picked, this, &CallPill::AudioRouteWanted);
        connect(routePopup_, &CallRoutePopup::LevelsWanted, this, &CallPill::SoundLevelsWanted);
    }
    FollowLive();
    routePopup_->adjustSize();
    routePopup_->move(route_->mapToGlobal(QPoint(0, route_->height())));
    routePopup_->show();
}

void CallPill::OpenStats() {
    if (!accepted_) {
        return;
    }
    qCDebug(lcCallUi) << "stats popup opened for call" << callId_;
    if (statsPopup_ == nullptr || !statsPopup_->isVisible()) {
        statsPopup_ = new CallStatsPopup(*theme_, this);
    }
    FollowLive();
    statsPopup_->adjustSize();
    statsPopup_->move(stats_->mapToGlobal(QPoint(0, stats_->height())));
    statsPopup_->show();
}

void CallPill::FollowLive() {
    for (QWidget* chip : {static_cast<QWidget*>(stats_), static_cast<QWidget*>(mic_)}) {
        chip->setVisible(accepted_);
    }
    camera_->setVisible(accepted_ && video_);
    const AudioDevices route = calls_ == nullptr ? AudioDevices{} : calls_->route;
    routeShown_ = accepted_ && std::ranges::any_of(route.devices, [](const AudioDevice& line) {
                      return line.out.has_value();
                  });
    route_->setVisible(routeShown_);
    const bool otherAccepted =
        calls_ != nullptr && std::ranges::any_of(calls_->live, [](const CallEntry& call) {
            return call.status == QLatin1StringView(calls::kStatusAccepted);
        });
    answerShown_ = ringingIn_ && !otherAccepted;
    answer_->setVisible(answerShown_);
    levelsShown_ = accepted_ && calls_ != nullptr && calls_->showLevels;
    levels_->setVisible(levelsShown_);
    screenShown_ = accepted_ && video_ && !videoShown_;
    screen_->setVisible(screenShown_);
    levels_->SetStreams(route.spkStream, route.micStream);
    if (!routeShown_) {
        CloseRoute();
    }
    if (!accepted_) {
        CloseStats();
        return;
    }
    const CallStream stream = calls_ == nullptr ? CallStream{} : calls_->streams.value(callId_);
    const bool muted = calls_ != nullptr && calls_->muted.contains(callId_);
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const double pointSize = font().pointSizeF() * kChipScale;
    const QColor text = theme::Color(*theme_, Role::FgCallPill);
    const QColor danger = theme::Color(*theme_, Role::CDanger);
    const QString jitter = stream.spk.has_value()
                               ? QStringLiteral("%1ms").arg(static_cast<qint64>(stream.spk.value_or(StreamSide{}).jitterMs))
                               : callwidgets::kNoValue.toString();
    stats_->setText(QStringLiteral("<b style='color:%1'>↑</b> <b style='color:%2'>↓</b> %3")
                        .arg(theme::Color(*theme_, HealthRole(calls::HealthOf(stream.mic, calls::Side::Mic, nowMs))).name(),
                             theme::Color(*theme_, HealthRole(calls::HealthOf(stream.spk, calls::Side::Spk, nowMs))).name(),
                             jitter));
    SetStyle(stats_, ChipStyle(stats_, {.loud = false, .text = text, .pointSize = pointSize, .glyph = 0, .fill = {}}));
    const bool cameraFailed = calls_ != nullptr && calls_->cameraFailed.contains(callId_);
    const bool cameraOff = cameraFailed || (calls_ != nullptr && calls_->videoMuted.contains(callId_));
    const char16_t cameraGlyph = cameraOff ? callwidgets::kVideoSlash : callwidgets::kVideo;
    camera_->setText(QString(QChar(cameraGlyph)));
    if (cameraFailed) {
        camera_->setToolTip(QStringLiteral("No camera"));
    } else {
        camera_->setToolTip(cameraOff ? QStringLiteral("Turn camera on") : QStringLiteral("Turn camera off"));
    }
    camera_->setAccessibleName(camera_->toolTip());
    camera_->setCursor(cameraFailed ? Qt::ArrowCursor : Qt::PointingHandCursor);
    SetStyle(camera_, ChipStyle(camera_, {.loud = cameraOff,
                                          .text = cameraOff ? danger : text,
                                          .pointSize = pointSize,
                                          .glyph = cameraGlyph,
                                          .fill = {}}));
    const bool micSystemMuted = calls::SystemMuted(route, QString::fromLatin1(calls::kRouteMic));
    const bool spkSystemMuted = calls::SystemMuted(route, QString::fromLatin1(calls::kRouteSpk));
    const QColor warn = theme::Color(*theme_, Role::FgCallPeer);
    const char16_t micGlyph = muted ? callwidgets::kMicrophoneSlash : callwidgets::kMicrophone;
    mic_->setText(QString(QChar(micGlyph)));
    QStringList micStates;
    if (muted) {
        micStates.append(QStringLiteral("Muted in app"));
    }
    if (micSystemMuted) {
        micStates.append(QStringLiteral("Muted in system"));
    }
    mic_->setToolTip(micStates.isEmpty() ? QStringLiteral("Mute") : micStates.join(QLatin1Char('\n')));
    mic_->setAccessibleName(muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
    SetStyle(mic_, ChipStyle(mic_, {.loud = muted,
                                    .text = muted ? danger : text,
                                    .pointSize = pointSize,
                                    .glyph = micGlyph,
                                    .fill = micSystemMuted ? warn : QColor()}));
    route_->setText(QString(QChar(callwidgets::kGear)));
    route_->setToolTip(spkSystemMuted ? QStringLiteral("Muted in system") : QStringLiteral("Devices"));
    SetStyle(route_, ChipStyle(route_, {.loud = false,
                                        .text = text,
                                        .pointSize = pointSize,
                                        .glyph = callwidgets::kGear,
                                        .fill = spkSystemMuted ? warn : QColor()}));
    for (QWidget* chip : {static_cast<QWidget*>(stats_), static_cast<QWidget*>(camera_), static_cast<QWidget*>(route_),
                          static_cast<QWidget*>(mic_)}) {
        chip->resize(chip->sizeHint().width(), kChipHeight);
    }
    if (statsPopup_ != nullptr) {
        statsPopup_->Refresh(callId_, stream, nowMs);
    }
    if (routePopup_ != nullptr) {
        routePopup_->Refresh(route, calls_ != nullptr && calls_->showLevels,
                             video_ && !cameraOff && !route.camera.isEmpty());
    }
}

void CallPill::ShowPeaks(const AudioPeaks& peaks) {
    if (levelsShown_) {
        levels_->ShowPeaks(peaks);
    }
}

void CallPill::ShowWords(const QString& words) {
    qCDebug(lcCallUi) << "pill shows error words for call" << callId_;
    words_ = words;
    wordsClear_->start();
    adjustSize();
    update();
}

void CallPill::Tick() {
    CallEntry call;
    call.status = QString(QLatin1StringView(calls::kStatusAccepted));
    call.startedAt = startedAt_;
    const QSize before = sizeHint();
    FollowLive();
    status_ = callwidgets::PillStatus(call, QDateTime::currentSecsSinceEpoch());
    if (sizeHint() != before) {
        adjustSize();
    }
    update();
}

void CallPill::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    end_->SetLook(theme::Color(theme, Role::FgOnCallRed), theme::Color(theme, Role::CCallRed), QColor());
    answer_->SetLook(theme::Color(theme, Role::FgOnCallRed), theme::Color(theme, Role::FgCallAnswer), QColor());
    flash_->stop();
    screen_->SetLook(theme::Color(theme, Role::FgUnread), theme::Color(theme, Role::BgUnreadCount), QColor());
    levels_->SetTheme(theme);
    FollowLive();
    update();
}

QFont CallPill::StatusFont() const {
    QFont font = Scaled(this->font(), kStatusScale);
    font.setWeight(QFont::DemiBold);
    if (accepted_ && words_.isEmpty()) {
        font.setFamilies({QStringLiteral("monospace")});
        font.setStyleHint(QFont::Monospace);
    }
    return font;
}

QFont CallPill::DotFont() const { return Scaled(font(), kDotScale); }

QSize CallPill::sizeHint() const {
    const int dot = QFontMetrics(DotFont()).horizontalAdvance(QStringLiteral("●"));
    const int status = QFontMetrics(StatusFont()).horizontalAdvance(Shown());
    int chips = 0;
    if (accepted_) {
        chips = kStatsGap + stats_->width() + kButtonGap + mic_->width();
        if (routeShown_) {
            chips += kButtonGap + route_->width();
        }
        if (video_) {
            chips += kButtonGap + camera_->width();
        }
    }
    if (answerShown_) {
        chips += kButtonGap + kEndSize;
    }
    return {kPillPadLeft + dot + kDotGap + status + chips + kButtonGap + kEndSize + kPillPadRight + OutsideWidth(),
            kPillHeight};
}

int CallPill::OutsideWidth() const {
    return (levelsShown_ ? kLevelsGap + levels_->width() : 0) + (accepted_ && video_ ? kScreenGap + kScreenSize : 0);
}

int CallPill::FillWidth() const { return width() - OutsideWidth(); }

void CallPill::SetVideoShown(bool shown) {
    if (shown == videoShown_) {
        return;
    }
    videoShown_ = shown;
    FollowLive();
    adjustSize();
    update();
}

void CallPill::FlashScreen() {
    if (!screenShown_) {
        return;
    }
    const QColor lit = theme::Color(*theme_, Role::FgCallPeer);
    flash_->stop();
    flash_->setKeyValues({{0.0, lit}, {kFlashHold, lit}, {1.0, theme::Color(*theme_, Role::FgUnread)}});
    flash_->start();
}

QWidget* CallPill::ScreenButton() const { return screenShown_ ? screen_ : nullptr; }

void CallPill::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && accepted_ && video_ && event->position().x() < FillWidth()) {
        qCDebug(lcCallUi) << "video view asked on the pill, call" << callId_;
        emit VideoWanted(callId_);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void CallPill::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    int right = FillWidth() - kPillPadRight;
    const int chipTop = (height() - kChipHeight) / 2;
    levels_->move(FillWidth() + kLevelsGap, (height() - levels_->height()) / 2);
    screen_->move(width() - kScreenSize, (height() - kScreenSize) / 2);
    if (answerShown_) {
        right -= kEndSize;
        answer_->move(right, (height() - kEndSize) / 2);
        right -= kButtonGap;
    }
    if (accepted_) {
        right -= mic_->width();
        mic_->move(right, chipTop);
        right -= kButtonGap;
        if (routeShown_) {
            right -= route_->width();
            route_->move(right, chipTop);
            right -= kButtonGap;
        }
        if (video_) {
            right -= camera_->width();
            camera_->move(right, chipTop);
            right -= kButtonGap;
        }
    }
    right -= kEndSize;
    end_->move(right, (height() - kEndSize) / 2);
    stats_->move(right - kButtonGap - stats_->width(), chipTop);
    emit Resized();
}

void CallPill::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme::Color(*theme_, Role::BgCallPill));
    const double radius = height() / 2.0;
    painter.drawRoundedRect(QRect(0, 0, FillWidth(), height()), radius, radius);
    const QFont dotFont = DotFont();
    const int dot = QFontMetrics(dotFont).horizontalAdvance(QStringLiteral("●"));
    painter.setFont(dotFont);
    painter.setPen(theme::Color(*theme_, Role::CDanger));
    painter.drawText(QRect(kPillPadLeft, 0, dot, height()), Qt::AlignCenter, QStringLiteral("●"));
    const int left = kPillPadLeft + dot + kDotGap;
    painter.setFont(StatusFont());
    painter.setPen(theme::Color(*theme_, Role::FgCallPill));
    const int textEnd = accepted_ ? stats_->x() - kStatsGap : end_->x();
    painter.drawText(QRect(left, 0, textEnd - left, height()), Qt::AlignLeft | Qt::AlignVCenter, Shown());
}

}  
