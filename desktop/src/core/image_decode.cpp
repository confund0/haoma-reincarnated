#include "src/core/image_decode.h"

#include <QBuffer>
#include <QColorSpace>
#include <QImageReader>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "src/core/withheld_text.h"

namespace haoma::desktop::image_decode {
namespace {

Q_LOGGING_CATEGORY(lcDecode, "haoma.files")

QByteArray FormatOf(const QString& mime) {
    if (mime == QLatin1StringView("image/jpeg")) {
        return QByteArrayLiteral("jpeg");
    }
    if (mime == QLatin1StringView("image/png")) {
        return QByteArrayLiteral("png");
    }
    if (mime == QLatin1StringView("image/gif")) {
        return QByteArrayLiteral("gif");
    }
    if (mime == QLatin1StringView("image/webp")) {
        return QByteArrayLiteral("webp");
    }
    return {};
}

}  

QImage Decode(const QByteArray& bytes, const QString& sniffedMime, int maxSide) {
    const QByteArray format = FormatOf(sniffedMime);
    if (format.isEmpty() || bytes.isEmpty() || maxSide <= 0) {
        qCDebug(lcDecode) << "decode: mime" << sniffedMime << "size" << bytes.size() << ": not decoded";
        return {};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    QSize size;
    {
        const log::WithheldText withheld;
        size = reader.size();
    }
    const qint64 cap = format == "jpeg" ? kMaxDecodePixels : kMaxDecodePixelsUnscaled;
    if (!size.isValid() || static_cast<qint64>(size.width()) * size.height() > cap) {
        qCDebug(lcDecode) << "decode: mime" << sniffedMime << "size" << bytes.size() << ": picture size" << size
                          << "unknown or too large; not decoded";
        return {};
    }
    if (std::max(size.width(), size.height()) > maxSide) {
        reader.setScaledSize(size.scaled(maxSide, maxSide, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
    QImage image;
    {
        const log::WithheldText withheld;
        image = reader.read();
    }
    if (image.isNull()) {
        qCDebug(lcDecode) << "decode: mime" << sniffedMime << "size" << bytes.size() << ": failed, error"
                          << static_cast<int>(reader.error());
        return {};
    }
    if (std::max(image.width(), image.height()) > maxSide) {
        image = image.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    qCDebug(lcDecode) << "decode: mime" << sniffedMime << "size" << bytes.size() << ": decoded" << image.size();
    return image;
}

QImage PixelsOnly(const QImage& image) {
    if (image.isNull()) {
        return {};
    }
    QImage srgb = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    if (srgb.colorSpace().isValid() && srgb.colorSpace() != QColorSpace(QColorSpace::SRgb)) {
        srgb.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
    }
    QImage clean(srgb.size(), srgb.format());
    if (clean.isNull()) {
        return {};
    }
    const auto rowBytes = static_cast<std::size_t>(std::min(srgb.bytesPerLine(), clean.bytesPerLine()));
    for (int y = 0; y < srgb.height(); ++y) {
        std::memcpy(clean.scanLine(y), srgb.constScanLine(y), rowBytes);
    }
    constexpr int kDotsPerMeter96Dpi = 3780;
    clean.setDotsPerMeterX(kDotsPerMeter96Dpi);
    clean.setDotsPerMeterY(kDotsPerMeter96Dpi);
    return clean;
}

void Start() {
    QImageReader::setAllocationLimit(kAllocationLimitMb);
    qCDebug(lcDecode) << "image formats here:" << QImageReader::supportedImageFormats() << "allocation limit"
                      << kAllocationLimitMb << "MB";
}

}  
