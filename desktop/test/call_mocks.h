
#pragma once

#include <QDialog>
#include <QFontDatabase>
#include <QFrame>
#include <QPainter>
#include <algorithm>
#include <array>
#include <string_view>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace window_rig::call_mocks {

using haoma::desktop::theme::Color;
using haoma::desktop::theme::Role;
using haoma::desktop::theme::Theme;

constexpr char16_t kPhone = 0xF095;
constexpr char16_t kHeadset = 0xF590;
constexpr char16_t kHeadphones = 0xF025;
constexpr char16_t kVolumeUp = 0xF028;
constexpr char16_t kMicrophone = 0xF130;
constexpr char16_t kMicrophoneSlash = 0xF131;
constexpr char16_t kVideo = 0xF03D;
constexpr char16_t kVideoSlash = 0xF4E2;
constexpr char16_t kBluetooth = 0xF294;  
constexpr char16_t kMinimize = 0xF2D1;   

constexpr int kPaneWidth = 1600;

inline QString FontFamily(const char* file) {
    const int id = QFontDatabase::addApplicationFont(
        QStringLiteral(HAOMA_DESKTOP_SRC_DIR "/../../mobile/Android/app/src/main/res/font/") +
        QString::fromUtf8(file));
    const QStringList families = QFontDatabase::applicationFontFamilies(id);
    return families.isEmpty() ? QString() : families.first();
}

inline QString IconFamily() {
    static const QString family = FontFamily("fa_solid.otf");
    return family;
}

inline QString BrandsFamily() {
    static const QString family = FontFamily("fa_brands.otf");
    return family;
}

inline QLabel* Glyph(char16_t codePoint, const QColor& colour, int pt) {
    const bool brands = codePoint == kBluetooth;
    auto* label = new QLabel(QString(QChar(codePoint)));
    label->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-family: \"%2\"; font-weight: %3; "
                                        "font-size: %4pt;")
                             .arg(colour.name(), brands ? BrandsFamily() : IconFamily(),
                                  brands ? QStringLiteral("400") : QStringLiteral("900"))
                             .arg(pt));
    return label;
}

struct CallColours {
    QColor aqua;    
    QColor green;   
    QColor red;     
    QColor yellow;  
    QColor inCall;  
};

inline CallColours Calls(const Theme& theme) {
    if (theme.id == std::string_view("gruvbox")) {
        return {QColor(0x8EC07C), QColor(0xB8BB26), QColor(0xFB4934), QColor(0xD79921), QColor(0xCC241D)};
    }
    return {QColor(0x427B58), QColor(0x79740E), QColor(0x9D0006), QColor(0xB57614), QColor(0x9D0006)};
}

inline QColor Aqua(const Theme& theme) { return Calls(theme).aqua; }

class PopupFrame : public QWidget {
   public:
    explicit PopupFrame(const Theme& theme) : QWidget(nullptr, Qt::Popup | Qt::FramelessWindowHint), theme_(&theme) {
        setAttribute(Qt::WA_TranslucentBackground);
    }

   protected:
    void paintEvent(QPaintEvent*  ) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(Color(*theme_, Role::Divider), 1));
        painter.setBrush(Color(*theme_, Role::BgBar));
        constexpr double kHalfPen = 0.5;
        constexpr double kRadius = 12;
        painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kRadius, kRadius);
    }

   private:
    const Theme* theme_;
};

inline QLabel* Label(const QString& text, Role role, const Theme& theme, int pt = 0) {
    auto* label = new QLabel(text);
    QString style = QStringLiteral("color: %1; background: transparent;").arg(Color(theme, role).name());
    if (pt > 0) {
        style += QStringLiteral(" font-size: %1pt;").arg(pt);
    }
    label->setStyleSheet(style);
    return label;
}

inline QString RowFill(const Theme& theme) {
    if (theme.id == std::string_view("gruvbox")) {
        return QStringLiteral("background-color: %1;").arg(Color(theme, Role::BgBase).name());
    }
    return QStringLiteral("background-color: %1; border: 1px solid %2;")
        .arg(Color(theme, Role::BgRowOpen).name(), Color(theme, Role::Divider).name());
}

inline QPushButton* TextButton(const QString& text, const QColor& colour, const char* objectName) {
    auto* button = new QPushButton(text);
    button->setObjectName(QLatin1StringView(objectName));
    button->setFlat(true);
    button->setStyleSheet(QStringLiteral("QPushButton { color: %1; background: transparent; border: none; "
                                         "font-weight: 600; padding: 6px 14px; }")
                              .arg(colour.name()));
    return button;
}

struct PillColours {
    QColor fill;
    QColor text;
    QColor arrows;
};

inline PillColours Pill(const Theme& theme) {
    if (theme.id == std::string_view("gruvbox")) {
        return {QColor(0x427B58), QColor(0xFBF1C7), QColor(0xB8BB26)};
    }
    return {QColor(0x8FBF88), QColor(0x1C1C1C), QColor(0x1A5E10)};
}

inline QWidget* BarChip(QWidget* content, bool loud) {
    auto* chip = new QFrame;
    chip->setObjectName(QStringLiteral("callMockBarChip"));
    chip->setStyleSheet(QStringLiteral("#callMockBarChip { background-color: rgba(0, 0, 0, %1); border-radius: 10px; }")
                            .arg(loud ? 102 : 51));
    chip->setFixedHeight(20);
    auto* layout = new QHBoxLayout(chip);
    layout->setContentsMargins(8, 0, 8, 0);
    layout->setSpacing(4);
    layout->addWidget(content);
    return chip;
}

struct PillState {
    QString status;
    bool accepted = false;
    bool muted = false;
    bool video = false;
};

inline QWidget* BuildCallPill(const Theme& theme, const PillColours& colours, const PillState& state) {
    constexpr int kButtonGap = 18;
    const CallColours calls = Calls(theme);
    auto* pill = new QFrame;
    pill->setObjectName(QStringLiteral("callMockPill"));
    pill->setFixedHeight(28);
    pill->setStyleSheet(QStringLiteral("#callMockPill { background-color: %1; border-radius: 14px; }")
                            .arg(colours.fill.name()));
    auto* layout = new QHBoxLayout(pill);
    layout->setContentsMargins(14, 0, 4, 0);
    layout->setSpacing(6);
    auto* dot = new QLabel(QStringLiteral("●"));
    dot->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 8pt;")
                           .arg(Color(theme, Role::CDanger).name()));
    layout->addWidget(dot);
    auto* status = new QLabel(state.status);
    status->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 10pt; font-weight: 600;%2")
                              .arg(colours.text.name(),
                                   state.accepted ? QStringLiteral(" font-family: monospace;") : QString()));
    layout->addWidget(status);
    const auto button = [layout](QWidget* widget) {
        layout->addSpacing(kButtonGap - layout->spacing());
        layout->addWidget(widget);
    };
    if (state.accepted) {
        auto* stats = new QLabel(QStringLiteral("<b style='color:%1'>↑</b> <b style='color:%1'>↓</b> 27ms")
                                     .arg(colours.arrows.name()));
        stats->setStyleSheet(
            QStringLiteral("color: %1; background: transparent; font-size: 9pt;").arg(colours.text.name()));
        layout->addSpacing(4);
        layout->addWidget(BarChip(stats, false));
    }
    auto* end = Glyph(kPhone, QColor(0xFFFFFF), 9);
    end->setFixedSize(22, 22);
    end->setAlignment(Qt::AlignCenter);
    end->setStyleSheet(end->styleSheet() +
                       QStringLiteral(" background-color: %1; border-radius: 11px;").arg(calls.red.name()));
    button(end);
    if (state.accepted) {
        const QColor danger = Color(theme, Role::CDanger);
        if (state.video) {
            button(BarChip(Glyph(kVideoSlash, danger, 9), true));
        }
        button(BarChip(Glyph(kVolumeUp, colours.text, 9), false));
        button(BarChip(Glyph(state.muted ? kMicrophoneSlash : kMicrophone, state.muted ? danger : colours.text, 9),
                       state.muted));
    }
    layout->addSpacing(4);
    return pill;
}

inline QWidget* BuildHeader(const Theme& theme, const PillColours* colours, const PillState& state) {
    constexpr int kWidth = kPaneWidth;
    constexpr int kPadX = 12;
    constexpr int kPillGap = 24;
    const bool inCall = colours != nullptr;
    auto* header = new QWidget;
    header->setObjectName(QStringLiteral("callMockHeader"));
    header->setFixedSize(kWidth, 50);
    header->setStyleSheet(QStringLiteral("#callMockHeader { background-color: %1; }")
                              .arg(Color(theme, Role::BgBubbleIn).name()));
    auto* layout = new QHBoxLayout(header);
    layout->setContentsMargins(kPadX, 0, kPadX, 0);
    layout->setSpacing(8);

    auto* name = Label(QStringLiteral("Alice"), inCall ? Role::CDanger : Role::FgPrimary, theme, 12);
    name->setStyleSheet(name->styleSheet() + QStringLiteral(" font-weight: 600;"));
    layout->addWidget(name);
    const QColor dim = Color(theme, Role::FgSecondary);
    auto* timer = new QLabel;
    timer->setPixmap(haoma::desktop::ToolbarIcon(haoma::desktop::ToolIcon::Timer, dim).pixmap(12, 12));
    timer->setStyleSheet(QStringLiteral("background: transparent;"));
    layout->addWidget(timer);
    auto* retention = Label(QStringLiteral("4w"), Role::FgSecondary, theme, 9);
    layout->addWidget(retention);
    layout->addStretch(1);

    auto* phone = Glyph(kPhone, Color(theme, inCall ? Role::CDanger : Role::FgAccent), 13);
    phone->setFixedSize(28, 28);
    phone->setAlignment(Qt::AlignCenter);
    layout->addWidget(phone);
    layout->addSpacing(8);
    auto* search = new QLabel;
    search->setFixedSize(28, 28);
    search->setAlignment(Qt::AlignCenter);
    search->setPixmap(haoma::desktop::ToolbarIcon(haoma::desktop::ToolIcon::Search, dim).pixmap(18, 18));
    search->setStyleSheet(QStringLiteral("background: transparent;"));
    layout->addWidget(search);
    if (inCall) {
        auto* pill = BuildCallPill(theme, *colours, state);
        pill->setParent(header);
        header->ensurePolished();
        layout->activate();
        pill->adjustSize();
        const int marksEnd = retention->geometry().right();
        const int centred = ((marksEnd + (kWidth / 2)) / 2) - (pill->width() / 2);
        pill->move(std::max(marksEnd + kPillGap, centred), (header->height() - pill->height()) / 2);
    }
    return header;
}

inline QWidget* BuildStartCallMenu(const Theme& theme) {
    auto* menu = new PopupFrame(theme);
    menu->setObjectName(QStringLiteral("callMockStartMenu"));
    menu->setFixedWidth(300);
    auto* layout = new QVBoxLayout(menu);
    layout->setContentsMargins(20, 18, 20, 20);
    layout->setSpacing(8);
    auto* title = Label(QStringLiteral("Start call"), Role::FgAccent, theme, 12);
    title->setStyleSheet(title->styleSheet() + QStringLiteral(" font-weight: 600;"));
    layout->addWidget(title);
    layout->addSpacing(4);
    struct Mode {
        char16_t glyph;
        const char* label;
        const char* sublabel;
    };
    for (const Mode& mode : {Mode{kHeadset, "Voice call", "audio only"}, Mode{kVideo, "Video call", "audio + video"}}) {
        auto* row = new QFrame;
        row->setObjectName(QStringLiteral("callMockModeRow"));
        row->setStyleSheet(QStringLiteral("#callMockModeRow { %1 border-radius: 6px; }").arg(RowFill(theme)));
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(18, 8, 12, 8);
        rowLayout->setSpacing(0);
        auto* glyph = Glyph(mode.glyph, Aqua(theme), 15);
        glyph->setFixedWidth(28);
        rowLayout->addWidget(glyph);
        rowLayout->addSpacing(18);
        auto* text = new QWidget;
        text->setObjectName(QStringLiteral("callMockModeText"));
        text->setStyleSheet(QStringLiteral("#callMockModeText { background: transparent; }"));
        auto* textLayout = new QVBoxLayout(text);
        textLayout->setContentsMargins(0, 0, 0, 0);
        textLayout->setSpacing(0);
        auto* label = Label(QString::fromUtf8(mode.label), Role::FgAccent, theme, 11);
        label->setStyleSheet(label->styleSheet() + QStringLiteral(" font-weight: 600;"));
        textLayout->addWidget(label);
        textLayout->addWidget(Label(QString::fromUtf8(mode.sublabel), Role::FgDim, theme, 9));
        rowLayout->addWidget(text, 1);
        layout->addWidget(row);
    }
    return menu;
}

inline QWidget* BuildRingDialog(const Theme& theme, bool video) {
    const CallColours calls = Calls(theme);
    auto* ring = new PopupFrame(theme);
    ring->setObjectName(QStringLiteral("callMockRing"));
    ring->setFixedWidth(340);
    auto* layout = new QVBoxLayout(ring);
    layout->setContentsMargins(22, 20, 14, 12);
    layout->setSpacing(12);
    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    top->addWidget(Glyph(video ? kVideo : kHeadset, calls.yellow, 17));
    top->addWidget(Label(video ? QStringLiteral("Incoming video call") : QStringLiteral("Incoming audio call"),
                         Role::FgPrimary, theme, 14),
                   1);
    layout->addLayout(top);
    layout->addWidget(Label(QStringLiteral("From: Alice"), Role::FgPrimary, theme, 11));
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(TextButton(QStringLiteral("Decline"), calls.red, "callMockDecline"));
    buttons->addWidget(TextButton(QStringLiteral("Answer"), calls.green, "callMockAnswer"));
    layout->addLayout(buttons);
    return ring;
}

inline QWidget* BuildAudioRoute(const Theme& theme) {
    auto* popup = new PopupFrame(theme);
    popup->setObjectName(QStringLiteral("callMockRoute"));
    popup->setFixedWidth(340);
    auto* layout = new QVBoxLayout(popup);
    layout->setContentsMargins(20, 18, 14, 12);
    layout->setSpacing(2);
    auto* title = Label(QStringLiteral("Audio route"), Role::FgPrimary, theme, 13);
    layout->addWidget(title);
    struct Device {
        char16_t glyph;
        const char* name;
        bool current;
    };
    const auto group = [&](const QString& words, std::initializer_list<Device> devices) {
        layout->addSpacing(10);
        layout->addWidget(Label(words, Role::FgDim, theme, 9));
        for (const Device& device : devices) {
            auto* row = new QFrame;
            row->setObjectName(QStringLiteral("callMockRouteRow"));
            row->setStyleSheet(
                QStringLiteral("#callMockRouteRow { %1 border-radius: 8px; }")
                    .arg(device.current ? RowFill(theme) : QStringLiteral("background-color: transparent;")));
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(10, 8, 10, 8);
            rowLayout->setSpacing(10);
            auto* glyph = Glyph(device.glyph, Color(theme, Role::FgPrimary), 11);
            glyph->setFixedWidth(24);
            glyph->setAlignment(Qt::AlignCenter);
            rowLayout->addWidget(glyph);
            auto* name = Label(QString::fromUtf8(device.name), device.current ? Role::FgAccent : Role::FgPrimary, theme, 10);
            if (device.current) {
                name->setStyleSheet(name->styleSheet() + QStringLiteral(" font-weight: 600;"));
            }
            rowLayout->addWidget(name, 1);
            layout->addWidget(row);
        }
    };
    group(QStringLiteral("Speaker"), {Device{kVolumeUp, "Built-in Audio Analog Stereo", true},
                                      Device{kHeadphones, "USB Headset", false},
                                      Device{kBluetooth, "WH-1000XM4", false}});
    group(QStringLiteral("Microphone"), {Device{kMicrophone, "Built-in Audio Analog Stereo", true},
                                         Device{kHeadset, "USB Headset", false},
                                         Device{kBluetooth, "WH-1000XM4", false}});
    layout->addSpacing(8);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(TextButton(QStringLiteral("Close"), Color(theme, Role::FgAccent), "callMockRouteClose"));
    layout->addLayout(buttons);
    return popup;
}

inline QWidget* BuildStatsSheet(const Theme& theme) {
    auto* sheet = new PopupFrame(theme);
    sheet->setObjectName(QStringLiteral("callMockStats"));
    sheet->setFixedWidth(280);
    auto* layout = new QVBoxLayout(sheet);
    layout->setContentsMargins(22, 16, 22, 18);
    layout->setSpacing(3);
    const auto title = [&theme, layout](const QString& words) {
        auto* label = Label(words, Role::FgPrimary, theme, 10);
        label->setStyleSheet(label->styleSheet() + QStringLiteral(" font-weight: 600;"));
        layout->addSpacing(6);
        layout->addWidget(label);
    };
    const auto row = [&theme, layout](const char* key, const char* value) {
        auto* line = new QHBoxLayout;
        line->addWidget(Label(QString::fromUtf8(key), Role::FgDim, theme, 9));
        line->addStretch(1);
        line->addWidget(Label(QString::fromUtf8(value), Role::FgPrimary, theme, 9));
        layout->addLayout(line);
    };
    title(QStringLiteral("Call diagnostics"));
    row("call id", "a1b2c3d4e5f6a7b8");
    title(QStringLiteral("mic ↑"));
    row("frames out", "2140");
    row("sample age", "120ms");
    row("jitter", "14.2ms");
    title(QStringLiteral("spk ↓"));
    row("frames out", "2130");
    row("sample age", "90ms");
    row("jitter", "27.0ms");
    return sheet;
}

inline QColor ControlFill(const Theme& theme, bool off) {
    if (off) {
        QColor red = Calls(theme).red;
        red.setAlpha(64);
        return red;
    }
    return theme.id == std::string_view("gruvbox") ? QColor(255, 255, 255, 31) : QColor(0, 0, 0, 26);
}

inline QLabel* ControlDisc(char16_t glyph, const QColor& colour, const QColor& disc, int size = 48) {
    auto* button = Glyph(glyph, colour, 12);
    button->setFixedSize(size, size);
    button->setAlignment(Qt::AlignCenter);
    button->setStyleSheet(button->styleSheet() + QStringLiteral(" background-color: %1; border-radius: %2px;")
                                                     .arg(disc.name(QColor::HexArgb))
                                                     .arg(size / 2));
    return button;
}

inline QWidget* BuildVideoCall(const Theme& theme, bool peerCameraOff) {
    const CallColours calls = Calls(theme);
    const QColor text = Color(theme, Role::FgPrimary);
    const QColor page = Color(theme, Role::BgBase);
    auto* window = new QWidget;
    window->setObjectName(QStringLiteral("callMockVideo"));
    window->setFixedWidth(kPaneWidth);
    window->setStyleSheet(QStringLiteral("#callMockVideo { background-color: %1; }").arg(page.name()));
    auto* layout = new QVBoxLayout(window);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    constexpr int kWidth = kPaneWidth;
    constexpr int kPadLeft = 20;
    auto* header = new QHBoxLayout;
    header->setContentsMargins(kPadLeft, 6, 12, 6);
    auto* left = new QWidget;
    left->setObjectName(QStringLiteral("callMockVideoLeft"));
    left->setStyleSheet(QStringLiteral("#callMockVideoLeft { background: transparent; }"));
    left->setFixedWidth((kWidth / 2) - kPadLeft);
    auto* leftLayout = new QHBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(12);
    auto* nick = new QLabel(QStringLiteral("Alice"));
    nick->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 13pt; font-weight: 600;")
                            .arg(calls.yellow.name()));
    leftLayout->addWidget(nick);
    auto* time = new QLabel(QStringLiteral("00:42"));
    time->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-family: monospace; font-size: 10pt; "
                                       "font-weight: 600;")
                            .arg(text.name()));
    leftLayout->addWidget(time);
    auto* stats = new QLabel(QStringLiteral("<b style='color:%1'>↑</b> <b style='color:%1'>↓</b> 27ms")
                                 .arg(Pill(theme).arrows.name()));
    stats->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 9pt;").arg(text.name()));
    auto* statsChip = new QFrame;
    statsChip->setObjectName(QStringLiteral("callMockVideoStats"));
    statsChip->setStyleSheet(QStringLiteral("#callMockVideoStats { background-color: %1; border-radius: 10px; }")
                                 .arg(ControlFill(theme, false).name(QColor::HexArgb)));
    statsChip->setFixedHeight(20);
    auto* statsLayout = new QHBoxLayout(statsChip);
    statsLayout->setContentsMargins(8, 0, 8, 0);
    statsLayout->addWidget(stats);
    leftLayout->addStretch(1);
    leftLayout->addWidget(statsChip);
    leftLayout->addStretch(1);
    header->addWidget(left);
    header->addStretch(1);
    header->addWidget(ControlDisc(kMinimize, text, ControlFill(theme, false), 32));
    layout->addLayout(header);

    constexpr int kVideoW = kPaneWidth - 24;
    constexpr int kVideoH = 760;
    constexpr int kPictureW = kVideoH * 480 / 640;
    QPixmap stage(kVideoW, kVideoH);
    stage.fill(Qt::transparent);
    {
        QPainter painter(&stage);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(page.darker(115));
        painter.drawRoundedRect(QRectF(0, 0, kVideoW, kVideoH), 8, 8);
        const QRect picture((kVideoW - kPictureW) / 2, 0, kPictureW, kVideoH);
        if (peerCameraOff) {
            QFont words = painter.font();
            words.setPointSize(13);
            painter.setFont(words);
            painter.setPen(text);
            painter.drawText(picture, Qt::AlignCenter, QStringLiteral("Camera off"));
        } else {
            QLinearGradient fade(picture.topLeft(), picture.bottomRight());
            fade.setColorAt(0, QColor(0x45, 0x85, 0x88));
            fade.setColorAt(1, QColor(0x3C, 0x38, 0x36));
            painter.setBrush(fade);
            painter.drawRect(picture);
        }
        const QRect self(kVideoW - 16 - 180, kVideoH - 16 - 240, 180, 240);
        painter.setPen(QPen(Color(theme, Role::Divider), 1));
        painter.setBrush(Color(theme, Role::BgBar));
        painter.drawRoundedRect(QRectF(self), 6, 6);
        QLinearGradient own(self.topRight(), self.bottomLeft());
        own.setColorAt(0, QColor(0x68, 0x9D, 0x6A));
        own.setColorAt(1, QColor(0x3C, 0x38, 0x36));
        painter.setBrush(own);
        painter.drawRoundedRect(QRectF(self.adjusted(1, 1, -1, -1)), 6, 6);
    }
    auto* video = new QLabel;
    video->setPixmap(stage);
    video->setStyleSheet(QStringLiteral("background: transparent;"));
    layout->addWidget(video, 0, Qt::AlignHCenter);

    return window;
}

inline QWidget* BuildChatRow(const Theme& theme, bool inCall) {
    const CallColours calls = Calls(theme);
    QColor tint = calls.inCall;
    tint.setAlpha(46);
    auto* row = new QWidget;
    row->setObjectName(QStringLiteral("callMockChatRow"));
    row->setFixedSize(360, 44);
    row->setStyleSheet(QStringLiteral("#callMockChatRow { background-color: %1; }")
                           .arg(Color(theme, Role::BgBase).name()));
    auto* fill = new QFrame(row);
    fill->setObjectName(QStringLiteral("callMockChatRowFill"));
    fill->setGeometry(0, 0, 360, 44);
    fill->setStyleSheet(QStringLiteral("#callMockChatRowFill { background-color: %1; }")
                            .arg(inCall ? tint.name(QColor::HexArgb) : QStringLiteral("transparent")));
    auto* layout = new QHBoxLayout(fill);
    layout->setContentsMargins(16, 0, 16, 0);
    layout->setSpacing(6);
    if (inCall) {
        auto* glyph = new QLabel(QStringLiteral("☎"));
        glyph->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 12pt; font-weight: 700;")
                                 .arg(calls.inCall.name()));
        layout->addWidget(glyph);
    }
    auto* name = new QLabel(QStringLiteral("Alice"));
    name->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 11pt;%2")
                            .arg(inCall ? calls.inCall.name() : Color(theme, Role::FgPrimary).name(),
                                 inCall ? QStringLiteral(" font-weight: 700;") : QString()));
    layout->addWidget(name);
    layout->addStretch(1);
    layout->addWidget(Label(QStringLiteral("21:04"), Role::FgDim, theme, 9));
    return row;
}

inline QWidget* BuildCallChip(const Theme& theme) {
    auto* header = new QWidget;
    header->setObjectName(QStringLiteral("callMockChipHeader"));
    header->setStyleSheet(QStringLiteral("#callMockChipHeader { background-color: %1; }")
                              .arg(Color(theme, Role::BgBase).name()));
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(12, 8, 12, 8);
    auto* chip = new QFrame;
    chip->setObjectName(QStringLiteral("callMockChip"));
    chip->setStyleSheet(QStringLiteral("#callMockChip { background-color: %1; border-radius: 11px; }")
                            .arg(Color(theme, Role::BgBubbleIn).name()));
    chip->setFixedHeight(22);
    auto* chipLayout = new QHBoxLayout(chip);
    chipLayout->setContentsMargins(10, 0, 10, 0);
    chipLayout->setSpacing(6);
    chipLayout->addWidget(Label(QStringLiteral("●"), Role::FgOk, theme, 8));
    chipLayout->addWidget(Label(QStringLiteral("Alice · 00:42"), Role::FgPrimary, theme, 10));
    headerLayout->addWidget(chip);
    return header;
}

inline QWidget* BuildCallHistory(const Theme& theme) {
    const bool dark = theme.id == std::string_view("gruvbox");
    const QColor ok = dark ? QColor(0x98971A) : QColor(0x79740E);
    const QColor bad = Color(theme, Role::CDanger);
    const QColor neutral(0x8A8A8A);
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("callMockHistory"));
    page->setFixedSize(420, 300);
    page->setStyleSheet(QStringLiteral("#callMockHistory { background-color: %1; }").arg(Color(theme, Role::BgBase).name()));
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* header = new QWidget;
    header->setObjectName(QStringLiteral("callMockHistoryHeader"));
    header->setFixedHeight(44);
    header->setStyleSheet(QStringLiteral("#callMockHistoryHeader { background-color: %1; }")
                              .arg(Color(theme, Role::BgBubbleIn).name()));
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(14, 0, 14, 0);
    headerLayout->setSpacing(10);
    headerLayout->addWidget(Label(QStringLiteral("‹"), Role::FgAccent, theme, 15));
    headerLayout->addWidget(Label(QStringLiteral("Calls — Alice"), Role::FgPrimary, theme, 12), 1);
    layout->addWidget(header);
    layout->addSpacing(4);

    struct Row {
        const char* arrow;
        QColor accent;
        const char* line;
        const char* time;
    };
    const Row rows[] = {
        {"↓", ok, "audio · 1:12", "Today 21:04"},
        {"↑", ok, "video · 3:40", "Today 18:20"},
        {"↓", bad, "audio · missed", "Yesterday 09:11"},
        {"↑", neutral, "audio · no answer", "Dec 1, 14:02"},
        {"↑", bad, "audio · declined", "Nov 29, 20:15"},
    };
    for (const Row& r : rows) {
        auto* line = new QHBoxLayout;
        line->setContentsMargins(18, 6, 16, 6);
        line->setSpacing(16);
        auto* arrow = new QLabel(QString::fromUtf8(r.arrow));
        arrow->setFixedWidth(14);
        arrow->setStyleSheet(QStringLiteral("color: %1; background: transparent; font-size: 13pt; font-weight: 700;")
                                 .arg(r.accent.name()));
        line->addWidget(arrow);
        auto* text = new QVBoxLayout;
        text->setSpacing(0);
        text->addWidget(Label(QString::fromUtf8(r.line), Role::FgPrimary, theme, 10));
        text->addWidget(Label(QString::fromUtf8(r.time), Role::FgDim, theme, 8));
        line->addLayout(text, 1);
        layout->addLayout(line);
    }
    layout->addStretch(1);
    return page;
}

inline QWidget* BuildSettingsAdvanced() {
    auto* body = new QWidget;
    body->setObjectName(QStringLiteral("settingsBody"));
    body->setFixedWidth(480);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(6);

    const auto group = [&](const QString& text) {
        auto* label = new QLabel(text.toUpper());
        label->setObjectName(QStringLiteral("settingsGroup"));
        layout->addWidget(label);
    };
    const auto info = [&](const QString& text) {
        auto* label = new QLabel(text);
        label->setObjectName(QStringLiteral("settingsInfo"));
        label->setWordWrap(true);
        layout->addWidget(label);
    };

    group(QStringLiteral("Audio"));
    info(QStringLiteral(
        "Calls use the system's default microphone and speaker. To use another device, move the "
        "haoma-mic or haoma-spk stream once in the system's sound settings; the system keeps that "
        "choice for later calls."));
    layout->addStretch(1);
    return body;
}

}  
