
#include "src/ui/messenger/call_route_popup.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLoggingCategory>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <string_view>

#include "src/core/calls.h"
#include "src/core/store_calls.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcRouteUi, "haoma.messenger.calls")

using theme::Role;

constexpr int kWidth = 340;
constexpr int kPadLeft = 20;
constexpr int kPadTop = 18;
constexpr int kPadRight = 14;
constexpr int kPadBottom = 12;
constexpr int kSpacing = 2;
constexpr int kGroupGap = 16;
constexpr int kSectionGap = 16;
constexpr int kHairGap = 4;
constexpr int kCloseGap = 8;
constexpr int kGridGapX = 10;
constexpr int kGridGapY = 4;
constexpr int kCellWidth = 34;
constexpr int kCellHeight = 26;
constexpr int kCellRadius = 6;
constexpr int kGlyphWidth = 24;
constexpr double kPopupRadius = 12;
constexpr double kTitleScale = 13.0 / theme::kBaseFontPt;
constexpr double kHeadingScale = 11.0 / theme::kBaseFontPt;
constexpr double kGlyphScale = 11.0 / theme::kBaseFontPt;
constexpr double kNameScale = 10.0 / theme::kBaseFontPt;
constexpr QLatin1StringView kCellName("messengerCallRouteCell");

QString Q(std::string_view text) { return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size())); }

QString LabelStyle(const QColor& colour, double pointSize) {
    return QStringLiteral("color: %1; background: transparent; font-size: %2pt;")
        .arg(colour.name())
        .arg(pointSize, 0, 'f', 1);
}

QLabel* GlyphLabel(char16_t glyph, const QColor& colour, double pointSize) {
    auto* label = new QLabel(QString(QChar(glyph)));
    label->setFixedWidth(kGlyphWidth);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet(LabelStyle(colour, pointSize) + callwidgets::GlyphFont(glyph));
    return label;
}

}  

CallRoutePopup::CallRoutePopup(const theme::Theme& theme, QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint),
      theme_(&theme),
      layout_(new QVBoxLayout(this)),
      levels_(new QCheckBox(QStringLiteral("Show sound levels"))) {
    setObjectName(QStringLiteral("messengerCallRoute"));
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(kWidth);
    ensurePolished();
    layout_->setContentsMargins(kPadLeft, kPadTop, kPadRight, kPadBottom);
    layout_->setSpacing(kSpacing);
    auto* title = new QLabel(QStringLiteral("Devices"));
    title->setObjectName(QStringLiteral("messengerCallRouteTitle"));
    title->setStyleSheet(LabelStyle(theme::Color(theme, Role::FgPrimary), font().pointSizeF() * kTitleScale));
    layout_->addWidget(title);
    layout_->addSpacing(kGroupGap);
    levels_->setObjectName(QStringLiteral("messengerCallRouteLevels"));
    levels_->setCursor(Qt::PointingHandCursor);
    levels_->setFocusPolicy(Qt::NoFocus);
    levels_->setStyleSheet(LabelStyle(theme::Color(theme, Role::FgPrimary), font().pointSizeF() * kNameScale));
    connect(levels_, &QCheckBox::clicked, this, [this](bool checked) {
        qCDebug(lcRouteUi) << "route popup: sound levels" << (checked ? "on" : "off") << "asked";
        emit LevelsWanted(checked);
    });
    layout_->addSpacing(kGroupGap);
    layout_->addWidget(levels_, 0, Qt::AlignLeft);
    layout_->addSpacing(kCloseGap);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* closeButton = new QPushButton(QStringLiteral("Close"));
    closeButton->setObjectName(QStringLiteral("messengerCallRouteClose"));
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setFlat(true);
    closeButton->setStyleSheet(QStringLiteral("QPushButton { color: %1; background: transparent; border: none; "
                                              "font-weight: 600; padding: 6px 14px; }"
                                              " QPushButton:hover { background-color: %2; }")
                                   .arg(theme::Color(theme, Role::FgAccent).name(),
                                        theme::Color(theme, Role::BgHover).name()));
    connect(closeButton, &QPushButton::clicked, this, [this] { CloseFor("its Close button"); });
    buttons->addWidget(closeButton);
    layout_->addLayout(buttons);
}

void CallRoutePopup::Refresh(const AudioDevices& route, bool showLevels, bool cameras) {
    levels_->setChecked(showLevels);
    if (built_ && route.devices == devices_ && route.speaker == speaker_ && route.mic == mic_ &&
        route.cameras == cameras_ && route.camera == camera_ && cameras == camerasShown_) {
        return;
    }
    built_ = true;
    devices_ = route.devices;
    speaker_ = route.speaker;
    mic_ = route.mic;
    cameras_ = route.cameras;
    camera_ = route.camera;
    camerasShown_ = cameras;
    qCDebug(lcRouteUi) << "route popup lines:" << devices_.size() << "cameras:" << (cameras ? cameras_.size() : 0);
    BuildMatrix(route);
}

void CallRoutePopup::CloseFor(const char* why) {
    closeWhy_ = why;
    close();
}

void CallRoutePopup::BuildMatrix(const AudioDevices& route) {
    if (body_ != nullptr) {
        body_->hide();
        body_->setParent(nullptr);
        body_->deleteLater();
    }
    auto* matrix = new QWidget;
    matrix->setObjectName(QStringLiteral("messengerCallRouteMatrix"));
    matrix->setStyleSheet(QStringLiteral("#messengerCallRouteMatrix { background: transparent; }"));
    auto* grid = new QGridLayout(matrix);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(kGridGapX);
    grid->setVerticalSpacing(kGridGapY);
    grid->setColumnStretch(1, 1);
    int row = AddHeading(grid, 0,
                         {.words = QStringLiteral("Audio"),
                          .objectName = QStringLiteral("messengerCallRouteAudio"),
                          .heads = {callwidgets::kVolumeUp, callwidgets::kMicrophone}});
    if (route.devices.isEmpty()) {
        auto* none = new QLabel(QStringLiteral("No audio devices listed by the system yet."));
        none->setObjectName(QStringLiteral("messengerCallRouteNone"));
        none->setWordWrap(true);
        none->setStyleSheet(LabelStyle(theme::Color(*theme_, Role::FgSecondary), font().pointSizeF() * kNameScale));
        grid->addWidget(none, row++, 0, 1, 4);
    }
    for (const AudioDevice& device : route.devices) {
        AddLine(grid, row++, device, route);
    }
    const bool cameras = camerasShown_ && !route.cameras.isEmpty();
    if (cameras) {
        grid->setRowMinimumHeight(row++, kSectionGap);
        AddCameras(grid, row, route);
    }
    body_ = matrix;
    const auto lines = static_cast<int>(std::max<qsizetype>(route.devices.size(), 1) +
                                        (cameras ? route.cameras.size() : 0));
    if (lines > kShownLines) {
        auto* scroll = new QScrollArea;
        scroll->setObjectName(QStringLiteral("messengerCallRouteScroll"));
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
        scroll->setWidgetResizable(true);
        scroll->setFixedHeight(matrix->sizeHint().height() * kShownLines / lines);
        scroll->setWidget(matrix);
        scroll->viewport()->setAutoFillBackground(false);
        body_ = scroll;
    }
    constexpr int kBodyIndex = 2;
    layout_->insertWidget(kBodyIndex, body_);
    adjustSize();
}

void CallRoutePopup::AddLine(QGridLayout* grid, int row, const AudioDevice& device, const AudioDevices& route) {
    grid->addWidget(GlyphLabel(callwidgets::KindGlyph(device.kind), theme::Color(*theme_, Role::FgPrimary),
                               font().pointSizeF() * kGlyphScale),
                    row, 0);
    auto* name = new QLabel(device.name);
    name->setObjectName(QStringLiteral("messengerCallRouteName"));
    name->setTextFormat(Qt::PlainText);
    name->setStyleSheet(LabelStyle(theme::Color(*theme_, Role::FgPrimary), font().pointSizeF() * kNameScale));
    grid->addWidget(name, row, 1);
    if (device.out.has_value()) {
        grid->addWidget(Cell(Q(calls::kRouteSpk), device.out->id, device.name, device.out->id == route.speaker), row,
                        2, Qt::AlignCenter);
    }
    if (device.in.has_value()) {
        grid->addWidget(Cell(Q(calls::kRouteMic), device.in->id, device.name, device.in->id == route.mic), row, 3,
                        Qt::AlignCenter);
    }
}

int CallRoutePopup::AddHeading(QGridLayout* grid, int row, const Heading& heading) {
    const QColor colour = theme::Color(*theme_, Role::FgHeading);
    const double headingPt = font().pointSizeF() * kHeadingScale;
    auto* label = new QLabel(heading.words);
    label->setObjectName(heading.objectName);
    label->setStyleSheet(LabelStyle(colour, headingPt) + QStringLiteral(" font-weight: 600;"));
    grid->addWidget(label, row, 0, 1, 2);
    int column = 2;
    for (const char16_t glyph : heading.heads) {
        QLabel* head = GlyphLabel(glyph, colour, font().pointSizeF() * kGlyphScale);
        head->setObjectName(heading.objectName + QStringLiteral("Head"));
        grid->addWidget(head, row, column++, Qt::AlignCenter);
    }
    auto* hairline = new QFrame;
    hairline->setObjectName(QStringLiteral("messengerCallRouteHairline"));
    hairline->setFixedHeight(1);
    hairline->setStyleSheet(QStringLiteral("background: %1; border: none;")
                                .arg(theme::Color(*theme_, Role::Divider).name()));
    grid->setRowMinimumHeight(++row, kHairGap);
    grid->addWidget(hairline, ++row, 0, 1, 4);
    grid->setRowMinimumHeight(++row, kHairGap);
    return row + 1;
}

void CallRoutePopup::AddCameras(QGridLayout* grid, int row, const AudioDevices& route) {
    row = AddHeading(grid, row,
                     {.words = QStringLiteral("Video"),
                      .objectName = QStringLiteral("messengerCallRouteCameras"),
                      .heads = {callwidgets::kVideo}});
    const QColor primary = theme::Color(*theme_, Role::FgPrimary);
    const double glyphPt = font().pointSizeF() * kGlyphScale;
    for (const CameraLine& camera : route.cameras) {
        grid->addWidget(GlyphLabel(callwidgets::kVideo, primary, glyphPt), row, 0);
        auto* name = new QLabel(camera.name);
        name->setObjectName(QStringLiteral("messengerCallRouteName"));
        name->setTextFormat(Qt::PlainText);
        name->setStyleSheet(LabelStyle(primary, font().pointSizeF() * kNameScale));
        grid->addWidget(name, row, 1);
        grid->addWidget(Cell(Q(calls::kRouteCam), camera.id, camera.name, camera.id == route.camera), row, 2,
                        Qt::AlignCenter);
        ++row;
    }
}

QPushButton* CallRoutePopup::Cell(const QString& stream, const QString& sideId, const QString& deviceName,
                                  bool current) {
    char16_t glyph = callwidgets::kMicrophone;
    QString what = QStringLiteral("Microphone: ");
    if (stream == Q(calls::kRouteSpk)) {
        glyph = callwidgets::kVolumeUp;
        what = QStringLiteral("Speaker: ");
    } else if (stream == Q(calls::kRouteCam)) {
        glyph = callwidgets::kVideo;
        what = QStringLiteral("Camera: ");
    }
    auto* cell = new QPushButton(QString(QChar(glyph)));
    cell->setObjectName(kCellName);
    cell->setAccessibleName(what + deviceName);
    cell->setCursor(Qt::PointingHandCursor);
    cell->setFocusPolicy(Qt::NoFocus);
    cell->setFixedSize(kCellWidth, kCellHeight);
    cell->setProperty("current", current);
    const QString fill = current ? theme::Color(*theme_, Role::FgAccent).name() : QStringLiteral("transparent");
    const QString line = current ? theme::Color(*theme_, Role::FgAccent).name()
                                 : theme::Color(*theme_, Role::Divider).name();
    const QString text = current ? theme::Color(*theme_, Role::BgCallPopup).name()
                                 : theme::Color(*theme_, Role::FgDim).name();
    cell->setStyleSheet(QStringLiteral("QPushButton#%1 { background-color: %2; border: 1px solid %3; color: %4; "
                                       "border-radius: %5px; padding: 0; font-size: %6pt; %7 }"
                                       " QPushButton#%1:hover { border-color: %8; }")
                            .arg(kCellName, fill, line, text)
                            .arg(kCellRadius)
                            .arg(font().pointSizeF() * kGlyphScale, 0, 'f', 1)
                            .arg(callwidgets::GlyphFont(glyph), theme::Color(*theme_, Role::FgAccent).name()));
    connect(cell, &QPushButton::clicked, this, [this, stream, sideId, deviceName] {
        qCDebug(lcRouteUi).noquote() << "route popup: picked" << deviceName << "for" << stream;
        emit Picked(stream, sideId);
    });
    return cell;
}

void CallRoutePopup::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgCallPopup));
    constexpr double kHalfPen = 0.5;
    painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kPopupRadius,
                            kPopupRadius);
}

void CallRoutePopup::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        CloseFor("Esc");
        return;
    }
    QWidget::keyPressEvent(event);
}

void CallRoutePopup::closeEvent(QCloseEvent* event) {
    qCDebug(lcRouteUi) << "route popup closed by" << closeWhy_;
    QWidget::closeEvent(event);
}

}  
