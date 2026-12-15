#include "src/ui/messenger/image_viewer.h"

#include <QMouseEvent>
#include <QPainter>

#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

constexpr double kPageShare = 0.9;
constexpr double kMargin = 1.12;
constexpr int kInset = 12;

QRect PictureArea(const QRect& panel) {
    QRect area(QPoint(), (QSizeF(panel.size()) / kMargin).toSize());
    area.moveCenter(panel.center());
    return area;
}

}  

using theme::Role;

ImageViewer::ImageViewer(const At& at, const theme::Theme& theme, QWidget* parent)
    : InWindowPopup(theme, parent), at_(at), words_(QStringLiteral("Loading the picture…")) {
    setObjectName(QStringLiteral("messengerImageViewer"));
    setAccessibleName(QStringLiteral("Picture"));
}

QSize ImageViewer::PanelSize(const QSize& page) const {
    const QSize most = (QSizeF(page) * kPageShare).toSize();
    if (image_.isNull()) {
        const QSize words(fontMetrics().horizontalAdvance(words_), fontMetrics().lineSpacing());
        return words.grownBy({kInset * 2, kInset * 2, kInset * 2, kInset * 2}).boundedTo(most);
    }
    const QSizeF wanted = image_.deviceIndependentSize() * kMargin;
    return wanted.width() <= most.width() && wanted.height() <= most.height()
               ? wanted.toSize()
               : wanted.scaled(QSizeF(most), Qt::KeepAspectRatio).toSize();
}

void ImageViewer::ShowImage(const QImage& image) {
    if (image.isNull()) {
        ShowFailed();
        return;
    }
    image_ = image;
    words_.clear();
    Place();
}

void ImageViewer::ShowFailed() {
    image_ = QImage();
    words_ = QStringLiteral("The picture could not be shown.");
    Place();
}

void ImageViewer::paintEvent(QPaintEvent* event) {
    InWindowPopup::paintEvent(event);
    QPainter painter(this);
    if (image_.isNull()) {
        painter.setPen(theme::Color(Theme(), Role::FgPrimary));
        painter.drawText(Panel()->geometry(), Qt::AlignCenter, words_);
        return;
    }
    const QRect area = PictureArea(Panel()->geometry());
    QSize size = image_.deviceIndependentSize().toSize();
    if (size.width() > area.width() || size.height() > area.height()) {
        size = size.scaled(area.size(), Qt::KeepAspectRatio);
    }
    QRect place(QPoint(), size);
    place.moveCenter(area.center());
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(place, image_);
}

void ImageViewer::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        Close();
        return;
    }
    InWindowPopup::mouseReleaseEvent(event);
}

}  
