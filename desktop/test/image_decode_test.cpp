
#include <QtTest/QtTest>

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QString>

#include "src/core/image_decode.h"

namespace {

namespace decode = haoma::desktop::image_decode;

constexpr int kSide = 400;
constexpr int kHalf = 200;
constexpr int kCap = 100;
constexpr int kWide = 4;
constexpr int kHigh = 2;
constexpr int kBigSide = 2000;
constexpr int kSmallLimitMb = 4;
constexpr int kHugeSide = 8000;
constexpr int kBombSide = 5000;
constexpr QRgb kFill = 0xff3366ccU;

QByteArray Written(const char* format, QSize size) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(kFill);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    return writer.write(image) ? bytes : QByteArray();
}

QByteArray Gif() {
    return QByteArray::fromHex(
        "47494638396101000100800000000000ffffff21f90401000000002c00000000010001000002024401003b");
}

}  

class ImageDecodeTest : public QObject {
    Q_OBJECT

   private slots:
    void FormatsHere();
    void AllowListDecodes();
    void WebpWhenItsPluginIsHere();
    void WrongBytesForTheMimeDoNotDecode();
    void OtherMimesNeverDecode();
    void ScaledDecodeKeepsTheCap();
    void HugePictureDoesNotDecode();
    void UnscaledFormatHasTheLowerCap();
    void ThinPictureKeepsOnePixel();
    void ExifOrientationIsApplied();
};

void ImageDecodeTest::FormatsHere() {
    const QList<QByteArray> formats = QImageReader::supportedImageFormats();
    for (const char* format : {"jpeg", "png", "gif"}) {
        QVERIFY2(formats.contains(QByteArray(format)), format);
    }
}

void ImageDecodeTest::AllowListDecodes() {
    const QSize size(kWide, kHigh);
    QCOMPARE(decode::Decode(Written("png", size), QStringLiteral("image/png"), kCap).size(), size);
    QCOMPARE(decode::Decode(Written("jpeg", size), QStringLiteral("image/jpeg"), kCap).size(), size);
    QCOMPARE(decode::Decode(Gif(), QStringLiteral("image/gif"), kCap).size(), QSize(1, 1));
}

void ImageDecodeTest::WebpWhenItsPluginIsHere() {
    if (!QImageReader::supportedImageFormats().contains("webp")) {
        QSKIP("no webp plugin here (qt6-qtimageformats)");
    }
    const QSize size(kWide, kHigh);
    QCOMPARE(decode::Decode(Written("webp", size), QStringLiteral("image/webp"), kCap).size(), size);
}

void ImageDecodeTest::WrongBytesForTheMimeDoNotDecode() {
    const QSize size(kWide, kHigh);
    QVERIFY(decode::Decode(Written("png", size), QStringLiteral("image/jpeg"), kCap).isNull());
    QVERIFY(decode::Decode(Written("jpeg", size), QStringLiteral("image/png"), kCap).isNull());
    QVERIFY(decode::Decode(Gif(), QStringLiteral("image/png"), kCap).isNull());
    QVERIFY(decode::Decode(QByteArrayLiteral("not a picture"), QStringLiteral("image/jpeg"), kCap).isNull());
}

void ImageDecodeTest::OtherMimesNeverDecode() {
    const QSize size(kWide, kHigh);
    const QByteArray svg("<svg xmlns='http://www.w3.org/2000/svg' width='4' height='2'/>");
    QVERIFY(decode::Decode(svg, QStringLiteral("image/svg+xml"), kCap).isNull());
    QVERIFY(decode::Decode(QByteArrayLiteral("%PDF-1.4\n"), QStringLiteral("application/pdf"), kCap).isNull());
    QVERIFY(decode::Decode(Written("bmp", size), QStringLiteral("image/bmp"), kCap).isNull());
    QVERIFY(decode::Decode(Written("png", size), QStringLiteral("image/tiff"), kCap).isNull());
    QVERIFY(decode::Decode(Written("png", size), QString(), kCap).isNull());
}

void ImageDecodeTest::ScaledDecodeKeepsTheCap() {
    const QImage image = decode::Decode(Written("png", QSize(kSide, kHalf)), QStringLiteral("image/png"), kCap);
    QCOMPARE(image.size(), QSize(kCap, kCap / 2));
    QVERIFY(decode::Decode(Written("png", QSize(kSide, kHalf)), QStringLiteral("image/png"), 0).isNull());
    const QByteArray big = Written("jpeg", QSize(kBigSide, kBigSide));
    const int before = QImageReader::allocationLimit();
    QImageReader::setAllocationLimit(kSmallLimitMb);
    const QImage scaled = decode::Decode(big, QStringLiteral("image/jpeg"), kCap);
    const QImage full = decode::Decode(big, QStringLiteral("image/jpeg"), kBigSide);
    QImageReader::setAllocationLimit(before);
    QCOMPARE(scaled.size(), QSize(kCap, kCap));
    QVERIFY(full.isNull());
}

void ImageDecodeTest::HugePictureDoesNotDecode() {
    QImage image(kHugeSide, kHugeSide, QImage::Format_Mono);
    image.fill(0);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QVERIFY(QImageWriter(&buffer, "png").write(image));
    QVERIFY(decode::Decode(bytes, QStringLiteral("image/png"), kCap).isNull());
}

void ImageDecodeTest::UnscaledFormatHasTheLowerCap() {
    QImage image(kBombSide, kBombSide, QImage::Format_Grayscale8);
    image.fill(0);
    QByteArray png;
    QBuffer pngBuffer(&png);
    pngBuffer.open(QIODevice::WriteOnly);
    QVERIFY(QImageWriter(&pngBuffer, "png").write(image));
    QVERIFY(decode::Decode(png, QStringLiteral("image/png"), kCap).isNull());
    QByteArray jpeg;
    QBuffer jpegBuffer(&jpeg);
    jpegBuffer.open(QIODevice::WriteOnly);
    QVERIFY(QImageWriter(&jpegBuffer, "jpeg").write(image));
    QCOMPARE(decode::Decode(jpeg, QStringLiteral("image/jpeg"), kCap).size(), QSize(kCap, kCap));
}

void ImageDecodeTest::ThinPictureKeepsOnePixel() {
    const QImage image = decode::Decode(Written("png", QSize(kBigSide, 1)), QStringLiteral("image/png"), kCap);
    QCOMPARE(image.size(), QSize(kCap, 1));
}

void ImageDecodeTest::ExifOrientationIsApplied() {
    QByteArray turned = Written("jpeg", QSize(kWide, kHigh));
    QVERIFY(turned.startsWith(QByteArray::fromHex("ffd8")));
    turned.insert(2, QByteArray::fromHex("ffe10022457869660000"
                                         "4d4d002a00000008"
                                         "0001"
                                         "011200030000000100060000"
                                         "00000000"));
    QBuffer buffer;
    buffer.setData(turned);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "jpeg");
    if (reader.transformation() != QImageIOHandler::TransformationRotate90) {
        QSKIP("the jpeg writer here keeps no orientation tag");
    }
    QCOMPARE(decode::Decode(turned, QStringLiteral("image/jpeg"), kCap).size(), QSize(kHigh, kWide));
}

QTEST_GUILESS_MAIN(ImageDecodeTest)
#include "image_decode_test.moc"
