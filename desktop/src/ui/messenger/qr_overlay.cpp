
#include "src/ui/messenger/qr_overlay.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QHideEvent>
#include <QImage>
#include <QLabel>
#include <QLoggingCategory>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

#include "src/core/invites.h"
#include "src/ui/qr.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcQrOverlay, "haoma.messenger.invites")

using theme::Role;

constexpr int kRadius = 12;
constexpr int kMargin = 16;
constexpr int kGap = 12;

}  

QrOverlay::QrOverlay(QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint),
      theme_(&theme::DefaultTheme()),
      code_(new QLabel),
      words_(new QLabel),
      hide_(new QPushButton(QString::fromUtf8(invites::kHideQr))) {
    setObjectName(QStringLiteral("qrOverlay"));
    setAttribute(Qt::WA_TranslucentBackground);
    auto* title = new QLabel(QString::fromUtf8(invites::kScanToAccept));
    title->setObjectName(QStringLiteral("qrOverlayTitle"));
    code_->setObjectName(QStringLiteral("qrOverlayCode"));
    code_->setAccessibleName(QString::fromUtf8(invites::kInviteQrCode));
    words_->setObjectName(QStringLiteral("qrOverlayWords"));
    words_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    words_->setAlignment(Qt::AlignCenter);
    words_->setWordWrap(true);
    hide_->setObjectName(QStringLiteral("qrOverlayHide"));
    hide_->setProperty("role", QStringLiteral("outline"));
    connect(hide_, &QPushButton::clicked, this, &QWidget::close);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(kGap);
    layout->addWidget(title, 0, Qt::AlignHCenter);
    layout->addWidget(code_, 0, Qt::AlignHCenter);
    layout->addWidget(words_);
    layout->addWidget(hide_, 0, Qt::AlignHCenter);
    clock_.setSingleShot(true);
    connect(&clock_, &QTimer::timeout, this, [this] {
        qCDebug(lcQrOverlay) << "qr code hidden by its clock";
        close();
    });
}

void QrOverlay::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    update();
}

void QrOverlay::Open(const Shown& shown) {
    handleId_ = shown.handleId;
    const QImage code = qr::Encode(shown.words);
    code_->setVisible(!code.isNull());
    if (!code.isNull()) {
        const int scale = std::max(1, kCodeSide / code.width());
        code_->setPixmap(QPixmap::fromImage(code.scaled(code.size() * scale, Qt::IgnoreAspectRatio,
                                                        Qt::FastTransformation)));
    }
    words_->setText(shown.words);
    adjustSize();
    QPoint place = shown.topLeft;
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        const QScreen* at = QGuiApplication::screenAt(shown.topLeft);
        const QRect screen = (at != nullptr ? at : this->screen())->availableGeometry();
        place.setX(std::max(screen.left(), std::min(place.x(), screen.right() + 1 - width())));
        place.setY(std::max(screen.top(), std::min(place.y(), screen.bottom() + 1 - height())));
    }
    move(place);
    show();
    hide_->setFocus();
    clock_.start(kShownMs);
    qCDebug(lcQrOverlay) << "qr code shown," << (code.isNull() ? "words only" : "code and words");
}

void QrOverlay::hideEvent(QHideEvent* event) {
    clock_.stop();
    handleId_.clear();
    words_->clear();
    code_->clear();
    QWidget::hideEvent(event);
}

void QrOverlay::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::Color(*theme_, Role::Divider), 1));
    painter.setBrush(theme::Color(*theme_, Role::BgBar));
    constexpr double kHalfPen = 0.5;
    painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), kRadius, kRadius);
}

}  
