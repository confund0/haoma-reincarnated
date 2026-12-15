
#include "src/notes/notes_picture.h"

#include <QBuffer>
#include <QColorSpace>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QLoggingCategory>
#include <QPainter>

#include <algorithm>
#include <array>

namespace haoma::desktop::notes {
namespace {

Q_LOGGING_CATEGORY(lcNotes, "haoma.notes")

constexpr int kFirstSide = 1920;

constexpr std::array<int, 4> kQualitySteps = {85, 75, 65, 60};

constexpr int kFloorQuality = 60;

constexpr std::array<int, 3> kSideSteps = {1600, 1280, 1024};
QImage ScaleToLongSide(const QImage& image, int side) {
    const int longSide = std::max(image.width(), image.height());
    if (side == longSide) {
        return image;
    }
    return image.scaled(QSize(side, side), Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

std::optional<QByteArray> EncodeJpeg(const QImage& image, int quality) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "jpeg");
    writer.setQuality(quality);
    if (!writer.write(image)) {
        qCDebug(lcNotes) << "jpeg encode failed:" << writer.errorString();
        return std::nullopt;
    }
    return bytes;
}

}  

std::optional<Picture> CompressPicture(const QString& source, qint64 goal) {
    QImageReader reader(source);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const QSize stored = reader.size();
    if (stored.isValid() && std::max(stored.width(), stored.height()) > kFirstSide) {
        reader.setScaledSize(stored.scaled(kFirstSide, kFirstSide, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
    QImage image = reader.read();
    if (image.isNull()) {
        qCDebug(lcNotes) << "image did not decode:" << reader.errorString();
        return std::nullopt;
    }

    image = image.convertToFormat(QImage::Format_ARGB32);
    if (image.colorSpace().isValid() && image.colorSpace() != QColorSpace(QColorSpace::SRgb)) {
        image.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
    }

    QImage flattened(image.size(), QImage::Format_RGB32);
    flattened.fill(Qt::white);
    QPainter painter(&flattened);
    painter.drawImage(0, 0, image);
    painter.end();
    image = QImage();

    const int longSide = std::max(flattened.width(), flattened.height());

    std::optional<Picture> last;
    int lastSide = 0;

    const int firstSide = std::min(longSide, kFirstSide);
    const QImage first = ScaleToLongSide(flattened, firstSide);
    for (const int quality : kQualitySteps) {
        const auto bytes = EncodeJpeg(first, quality);
        if (!bytes.has_value()) {
            return std::nullopt;
        }
        last = Picture{*bytes, quality, firstSide};
        lastSide = firstSide;
        if (bytes->size() <= goal) {
            return last;
        }
    }

    for (const int side : kSideSteps) {
        const int capped = std::min(side, longSide);
        if (capped >= lastSide) {
            continue;
        }
        const QImage scaled = ScaleToLongSide(flattened, capped);
        const auto bytes = EncodeJpeg(scaled, kFloorQuality);
        if (!bytes.has_value()) {
            return std::nullopt;
        }
        last = Picture{*bytes, kFloorQuality, capped};
        lastSide = capped;
        if (bytes->size() <= goal) {
            return last;
        }
    }

    return last;
}

}  
