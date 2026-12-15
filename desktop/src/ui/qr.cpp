
#include "src/ui/qr.h"

#include <QLoggingCategory>
#include <QPainter>

#include <ZXing/BarcodeFormat.h>
#include <ZXing/BitMatrix.h>
#include <ZXing/ImageView.h>
#include <ZXing/MultiFormatWriter.h>
#include <ZXing/ReadBarcode.h>
#include <ZXing/ReaderOptions.h>

#include <cstddef>
#include <exception>
#include <span>
#include <string>

namespace haoma::desktop::qr {
namespace {

Q_LOGGING_CATEGORY(lcQr, "haoma.qr")

constexpr int kLevelM = 4;
constexpr uchar kDark = 0;
constexpr uchar kLight = 255;

std::span<uchar> Row(QImage& image, int y) {
    return {image.scanLine(y), static_cast<std::size_t>(image.bytesPerLine())};
}

QImage Grey(const QImage& picture) {
    if (!picture.hasAlphaChannel()) {
        return picture.convertToFormat(QImage::Format_Grayscale8);
    }
    QImage flat(picture.size(), QImage::Format_RGB32);
    if (flat.isNull()) {
        return flat;
    }
    flat.fill(qRgb(kLight, kLight, kLight));
    QPainter painter(&flat);
    painter.drawImage(0, 0, picture);
    painter.end();
    return flat.convertToFormat(QImage::Format_Grayscale8);
}

}  

bool Fits(QSize size) {
    return size.isValid() && size.width() <= kMaxSide && size.height() <= kMaxSide &&
           qint64{size.width()} * size.height() <= kMaxPixels;
}

QImage Encode(const QString& text) {
    ZXing::BitMatrix matrix;
    try {
        ZXing::MultiFormatWriter writer(ZXing::BarcodeFormat::QRCode);
        writer.setMargin(0);
        writer.setEccLevel(kLevelM);
        matrix = writer.encode(text.toStdString(), 0, 0);
    } catch (const std::exception& error) {
        qCDebug(lcQr) << "encode failed:" << error.what();
        return {};
    }
    const int side = matrix.width() + (2 * kQuietZone);
    QImage image(side, side, QImage::Format_Grayscale8);
    image.fill(kLight);
    for (int y = 0; y < matrix.height(); ++y) {
        const std::span<uchar> row = Row(image, y + kQuietZone);
        for (int x = 0; x < matrix.width(); ++x) {
            if (matrix.get(x, y)) {
                row[static_cast<std::size_t>(x) + std::size_t{kQuietZone}] = kDark;
            }
        }
    }
    qCDebug(lcQr) << "encoded," << matrix.width() << "modules";
    return image;
}

std::optional<QString> Decode(const QImage& picture) {
    if (picture.isNull()) {
        qCDebug(lcQr) << "decode: no picture";
        return std::nullopt;
    }
    if (!Fits(picture.size())) {
        qCDebug(lcQr) << "decode: a" << picture.width() << "x" << picture.height() << "picture is too big";
        return std::nullopt;
    }
    const QImage grey = Grey(picture);
    if (grey.isNull()) {
        qCDebug(lcQr) << "decode: no memory for the grey picture";
        return std::nullopt;
    }
    ZXing::Barcode found;
    try {
        const ZXing::ImageView view(grey.constBits(), grey.width(), grey.height(), ZXing::ImageFormat::Lum,
                                    static_cast<int>(grey.bytesPerLine()));
        ZXing::ReaderOptions options;
        options.setFormats(ZXing::BarcodeFormat::QRCode);
        options.setTryHarder(true);
        options.setTryRotate(true);
        options.setTryInvert(true);
        found = ZXing::ReadBarcode(view, options);
    } catch (const std::exception& error) {
        qCDebug(lcQr) << "decode failed:" << error.what();
        return std::nullopt;
    }
    if (!found.isValid()) {
        qCDebug(lcQr) << "decode: no code in a" << grey.width() << "x" << grey.height() << "picture";
        return std::nullopt;
    }
    qCDebug(lcQr) << "decode: a code found";
    const std::string text = found.text();
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

}  
