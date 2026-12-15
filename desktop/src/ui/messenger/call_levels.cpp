
#include "src/ui/messenger/call_levels.h"

#include <QLoggingCategory>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <string_view>

#include "src/core/calls.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcLevelsUi, "haoma.messenger.calls")

using theme::Role;

constexpr int kHeight = 28;
constexpr int kLineHeight = kHeight / 2;
constexpr int kGlyphWidth = 12;
constexpr int kGlyphGap = 4;
constexpr int kBarWidth = 120;
constexpr int kBarTop = 2;
constexpr int kBarHeight = 5;
constexpr int kTriangleGap = 1;
constexpr int kTriangleHeight = 4;
constexpr double kTriangleHalfWidth = 0.9;
constexpr int kLeds = 30;
constexpr int kLedGap = 1;
constexpr double kMaxPercent = 150;
constexpr double kFullPercent = 100;
constexpr double kGlyphScale = 7.0 / theme::kBaseFontPt;
constexpr float kFallPerTick = 0.04F;
constexpr int kLineMic = 0;
constexpr int kLineSpk = 1;

QString Q(std::string_view text) { return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size())); }

double Percent(double linear) { return std::cbrt(std::max(linear, 0.0)) * kFullPercent; }

QString VolumeWords(const QString& name, const std::optional<StreamVolume>& stream) {
    if (!stream.has_value()) {
        return name + QStringLiteral(": not playing");
    }
    constexpr double kDbPerDecade = 20;
    const double db = stream->volume > 0 ? kDbPerDecade * std::log10(stream->volume) : -HUGE_VAL;
    return QStringLiteral("%1: %2 % (%3 dB)").arg(name).arg(qRound(Percent(stream->volume))).arg(db, 0, 'f', 1);
}

}  

CallLevels::CallLevels(QWidget* parent) : QWidget(parent), theme_(&theme::DefaultTheme()) {
    setObjectName(QStringLiteral("messengerCallLevels"));
    setCursor(Qt::PointingHandCursor);
    setFixedSize(sizeHint());
    hide();
}

QSize CallLevels::sizeHint() const { return {kGlyphWidth + kGlyphGap + kBarWidth, kHeight}; }

void CallLevels::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    update();
}

void CallLevels::SetStreams(const std::optional<StreamVolume>& spk, const std::optional<StreamVolume>& mic) {
    if (spk == spk_ && mic == mic_) {
        return;
    }
    spk_ = spk;
    mic_ = mic;
    setToolTip(VolumeWords(QStringLiteral("Microphone"), mic_) + QLatin1Char('\n') +
               VolumeWords(QStringLiteral("Speaker"), spk_));
    update();
}

void CallLevels::ShowPeaks(const AudioPeaks& peaks) {
    const float mic = std::max(peaks.mic, std::max(shownMic_ - kFallPerTick, 0.0F));
    const float spk = std::max(peaks.spk, std::max(shownSpk_ - kFallPerTick, 0.0F));
    if (mic == shownMic_ && spk == shownSpk_) {
        return;
    }
    shownMic_ = mic;
    shownSpk_ = spk;
    update();
}

QRect CallLevels::BarRect(int line) const {
    return {kGlyphWidth + kGlyphGap, (line * kLineHeight) + kBarTop, kBarWidth, kBarHeight};
}

int CallLevels::LineAt(int y) const { return y < kLineHeight ? kLineMic : kLineSpk; }

void CallLevels::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QFont glyphFont(callwidgets::IconFamily());
    glyphFont.setWeight(QFont::Black);
    glyphFont.setPointSizeF(font().pointSizeF() * kGlyphScale);
    const QColor glyph = theme::Color(*theme_, Role::FgSecondary);
    const QColor off = theme::Color(*theme_, Role::Divider);
    const QColor ok = theme::Color(*theme_, Role::COk);
    const QColor loud = theme::Color(*theme_, Role::CDanger);
    const QColor mark = theme::Color(*theme_, Role::FgAccent);
    const double ledWidth = static_cast<double>(kBarWidth - ((kLeds - 1) * kLedGap)) / kLeds;
    for (const int line : {kLineMic, kLineSpk}) {
        const std::optional<StreamVolume>& stream = line == kLineMic ? mic_ : spk_;
        const float level = line == kLineMic ? shownMic_ : shownSpk_;
        painter.setFont(glyphFont);
        painter.setPen(glyph);
        painter.drawText(QRect(0, line * kLineHeight, kGlyphWidth, kLineHeight), Qt::AlignCenter,
                         QString(QChar(line == kLineMic ? callwidgets::kMicrophone : callwidgets::kVolumeUp)));
        const QRect bar = BarRect(line);
        const int lit = static_cast<int>(Percent(static_cast<double>(level)) / kMaxPercent * kLeds);
        painter.setPen(Qt::NoPen);
        for (int led = 0; led < kLeds; ++led) {
            const bool past = (led + 1) * kMaxPercent / kLeds > kFullPercent;
            painter.setBrush(led < lit ? (past ? loud : ok) : off);
            painter.drawRect(QRectF(bar.left() + (led * (ledWidth + kLedGap)), bar.top(), ledWidth, kBarHeight));
        }
        if (!stream.has_value()) {
            continue;
        }
        const double x = bar.left() + (std::min(Percent(stream->volume), kMaxPercent) / kMaxPercent * kBarWidth);
        const double top = bar.bottom() + 1 + kTriangleGap;
        QPainterPath triangle;
        triangle.moveTo(x, top);
        triangle.lineTo(x - (kTriangleHeight * kTriangleHalfWidth), top + kTriangleHeight);
        triangle.lineTo(x + (kTriangleHeight * kTriangleHalfWidth), top + kTriangleHeight);
        triangle.closeSubpath();
        painter.setBrush(mark);
        painter.drawPath(triangle);
    }
}

void CallLevels::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    dragged_ = LineAt(event->position().toPoint().y());
    SetAt(event->position().toPoint().x());
}

void CallLevels::mouseMoveEvent(QMouseEvent* event) {
    if ((event->buttons() & Qt::LeftButton) == 0) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    SetAt(event->position().toPoint().x());
}

void CallLevels::SetAt(int x) {
    const std::optional<StreamVolume>& stream = dragged_ == kLineMic ? mic_ : spk_;
    if (!stream.has_value()) {
        return;
    }
    const QRect bar = BarRect(dragged_);
    const double share = std::clamp(static_cast<double>(x - bar.left()) / (bar.width() - 1), 0.0, 1.0);
    const double percent = share * kMaxPercent / kFullPercent;
    const double volume = percent * percent * percent;
    const QString name = dragged_ == kLineMic ? Q(calls::kRouteMic) : Q(calls::kRouteSpk);
    qCDebug(lcLevelsUi).noquote() << "level bar:" << name << "volume to" << qRound(share * kMaxPercent) << "%";
    emit VolumeWanted(name, volume);
}

}  
