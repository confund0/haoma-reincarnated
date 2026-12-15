
#include <QtTest/QtTest>

#include <QBuffer>
#include <QByteArray>
#include <QColorSpace>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QRandomGenerator>
#include <QSize>
#include <QTemporaryDir>

#include <optional>

#include "src/notes/notes_picture.h"
#include "test/picture_fixtures.h"

namespace {

namespace notes = haoma::desktop::notes;
using notes::CompressPicture;
using notes::Picture;
using notes::fixtures::kStripeImageHeight;
using notes::fixtures::kStripeImageWidth;
using notes::fixtures::MakeExifJpeg;

constexpr qint64 kHugeGoal = 1'000'000'000;
constexpr qint64 kTinyGoal = 1;
constexpr int kTransparentImageSize = 50;
constexpr int kSolidImageSize = 64;
constexpr int kJpegTolerance = 6;
constexpr int kHugeMonoSide = 9000;
constexpr QSize kLargeJpegSize(4000, 3000);
constexpr int kLowAllocationLimitMb = 16;

QString SaveImage(const QTemporaryDir& dir, const QString& name, const QImage& image, const char* format) {
    const QString path = dir.filePath(name);
    return image.save(path, format) ? path : QString();
}

QImage NoiseImage(QSize size, quint32 seed) {
    QImage image(size, QImage::Format_RGB32);
    QRandomGenerator rng(seed);
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            const int r = rng.bounded(256);
            const int g = rng.bounded(256);
            const int b = rng.bounded(256);
            image.setPixel(x, y, qRgb(r, g, b));
        }
    }
    return image;
}

QImage DecodeJpeg(const QByteArray& bytes) {
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "jpeg");
    return reader.read();
}

int LongSide(const Picture& picture) {
    const QImage decoded = DecodeJpeg(picture.jpeg);
    const int side = std::max(decoded.width(), decoded.height());
    return side == picture.longSide ? side : -1;
}

}  

class NotesPictureTest : public QObject {
    Q_OBJECT

   private slots:
    void ExifTurnIsAppliedAndDropped();
    void NoMetadataInTheResult();
    void TransparencyIsWhite();
    void QualityStepsDownFirst();
    void SideStepsDownAtQualitySixty();
    void NothingIsScaledUp();
    void ColourSpaceBecomesSrgb();
    void ALargeJpegDecodesScaled();
    void AHugeLowBitImageIsRefused();
    void AFileThatDoesNotDecode();
};

void NotesPictureTest::ExifTurnIsAppliedAndDropped() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = MakeExifJpeg(dir, QStringLiteral("exif.jpg"));

    QImageReader probe(path);
    probe.setAutoTransform(true);
    const QImage probeImage = probe.read();
    QCOMPARE(probeImage.size(), QSize(20, 40));

    const auto result = CompressPicture(path, kHugeGoal);
    QVERIFY(result.has_value());
    const Picture picture = result.value_or(Picture{});

    const QImage decoded = DecodeJpeg(picture.jpeg);
    QCOMPARE(decoded.size(), QSize(20, 40));

    const QColor topPixel = decoded.pixelColor(10, 5);
    QVERIFY(topPixel.red() > 200);
    QVERIFY(topPixel.blue() < 60);

    QVERIFY(!picture.jpeg.contains("Exif"));

    QBuffer buffer;
    buffer.setData(picture.jpeg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader resultReader(&buffer, "jpeg");
    resultReader.read();
    QCOMPARE(resultReader.transformation(), QImageIOHandler::TransformationNone);
}

void NotesPictureTest::NoMetadataInTheResult() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QImage image(kStripeImageWidth, kStripeImageHeight, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    image.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));

    const QString path = dir.filePath(QStringLiteral("meta.png"));
    QImageWriter writer(path, "png");
    writer.setText(QStringLiteral("Comment"), QStringLiteral("secret-text"));
    QVERIFY(writer.write(image));

    const auto result = CompressPicture(path, kHugeGoal);
    QVERIFY(result.has_value());
    const Picture picture = result.value_or(Picture{});

    QVERIFY(!picture.jpeg.contains("secret-text"));
    QVERIFY(!picture.jpeg.contains("ICC_PROFILE"));
    QVERIFY(!picture.jpeg.contains("Exif"));

    QBuffer buffer;
    buffer.setData(picture.jpeg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader resultReader(&buffer, "jpeg");
    const QImage decoded = resultReader.read();
    QVERIFY(resultReader.textKeys().isEmpty());
    QVERIFY(!decoded.colorSpace().isValid());
}

void NotesPictureTest::TransparencyIsWhite() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QImage image(kTransparentImageSize, kTransparentImageSize, QImage::Format_ARGB32);
    image.fill(qRgba(0, 0, 0, 0));
    const QString path = SaveImage(dir, QStringLiteral("transparent.png"), image, "PNG");

    const auto result = CompressPicture(path, kHugeGoal);
    QVERIFY(result.has_value());
    const Picture picture = result.value_or(Picture{});

    const QImage decoded = DecodeJpeg(picture.jpeg);
    const QColor pixel = decoded.pixelColor(25, 25);
    QVERIFY(pixel.red() >= 245);
    QVERIFY(pixel.green() >= 245);
    QVERIFY(pixel.blue() >= 245);
}

void NotesPictureTest::QualityStepsDownFirst() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QImage noise = NoiseImage(QSize(2000, 1500), 12345);
    const QString path = SaveImage(dir, QStringLiteral("noise.png"), noise, "PNG");

    const auto r85 = CompressPicture(path, kHugeGoal);
    QVERIFY(r85.has_value());
    const Picture p85 = r85.value_or(Picture{});
    QCOMPARE(p85.quality, 85);
    QCOMPARE(LongSide(p85), 1920);

    const auto r75 = CompressPicture(path, p85.jpeg.size() - 1);
    QVERIFY(r75.has_value());
    const Picture p75 = r75.value_or(Picture{});
    QCOMPARE(p75.quality, 75);
    QCOMPARE(LongSide(p75), 1920);

    const auto r65 = CompressPicture(path, p75.jpeg.size() - 1);
    QVERIFY(r65.has_value());
    const Picture p65 = r65.value_or(Picture{});
    QCOMPARE(p65.quality, 65);
    QCOMPARE(LongSide(p65), 1920);

    const auto r60 = CompressPicture(path, p65.jpeg.size() - 1);
    QVERIFY(r60.has_value());
    const Picture p60 = r60.value_or(Picture{});
    QCOMPARE(p60.quality, 60);
    QCOMPARE(LongSide(p60), 1920);
}

void NotesPictureTest::SideStepsDownAtQualitySixty() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QImage noise = NoiseImage(QSize(2000, 1500), 12345);
    const QString path = SaveImage(dir, QStringLiteral("noise.png"), noise, "PNG");

    const auto r85 = CompressPicture(path, kHugeGoal);
    QVERIFY(r85.has_value());
    const Picture p85 = r85.value_or(Picture{});
    const auto r75 = CompressPicture(path, p85.jpeg.size() - 1);
    QVERIFY(r75.has_value());
    const Picture p75 = r75.value_or(Picture{});
    const auto r65 = CompressPicture(path, p75.jpeg.size() - 1);
    QVERIFY(r65.has_value());
    const Picture p65 = r65.value_or(Picture{});
    const auto r60at1920 = CompressPicture(path, p65.jpeg.size() - 1);
    QVERIFY(r60at1920.has_value());
    const Picture p60at1920 = r60at1920.value_or(Picture{});
    QCOMPARE(p60at1920.quality, 60);
    QCOMPARE(LongSide(p60at1920), 1920);

    const auto r60at1600 = CompressPicture(path, p60at1920.jpeg.size() - 1);
    QVERIFY(r60at1600.has_value());
    const Picture p60at1600 = r60at1600.value_or(Picture{});
    QCOMPARE(p60at1600.quality, 60);
    QCOMPARE(LongSide(p60at1600), 1600);

    const auto r60at1280 = CompressPicture(path, p60at1600.jpeg.size() - 1);
    QVERIFY(r60at1280.has_value());
    const Picture p60at1280 = r60at1280.value_or(Picture{});
    QCOMPARE(p60at1280.quality, 60);
    QCOMPARE(LongSide(p60at1280), 1280);

    const auto r60at1024 = CompressPicture(path, kTinyGoal);
    QVERIFY(r60at1024.has_value());
    const Picture p60at1024 = r60at1024.value_or(Picture{});
    QCOMPARE(p60at1024.quality, 60);
    QCOMPARE(LongSide(p60at1024), 1024);
    QVERIFY(!p60at1024.jpeg.isEmpty());
    QVERIFY(p60at1024.jpeg.size() > kTinyGoal);
}

void NotesPictureTest::NothingIsScaledUp() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QImage small = NoiseImage(QSize(300, 200), 777);
    const QString smallPath = SaveImage(dir, QStringLiteral("small.png"), small, "PNG");

    const auto bigGoal = CompressPicture(smallPath, kHugeGoal);
    QVERIFY(bigGoal.has_value());
    const Picture bigGoalPicture = bigGoal.value_or(Picture{});
    QCOMPARE(LongSide(bigGoalPicture), 300);
    QCOMPARE(bigGoalPicture.quality, 85);

    const auto smallGoal = CompressPicture(smallPath, kTinyGoal);
    QVERIFY(smallGoal.has_value());
    const Picture smallGoalPicture = smallGoal.value_or(Picture{});
    QCOMPARE(LongSide(smallGoalPicture), 300);
    QCOMPARE(smallGoalPicture.quality, 60);

    const QImage medium = NoiseImage(QSize(1500, 1000), 888);
    const QString mediumPath = SaveImage(dir, QStringLiteral("medium.png"), medium, "PNG");

    const auto mediumResult = CompressPicture(mediumPath, kTinyGoal);
    QVERIFY(mediumResult.has_value());
    const Picture mediumPicture = mediumResult.value_or(Picture{});
    QCOMPARE(LongSide(mediumPicture), 1024);
}

void NotesPictureTest::ColourSpaceBecomesSrgb() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QColor adobe(40, 160, 60);
    QImage image(kSolidImageSize, kSolidImageSize, QImage::Format_RGB32);
    image.fill(adobe);
    image.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));
    const QString path = SaveImage(dir, QStringLiteral("adobe.png"), image, "PNG");

    const QColor expected =
        QColorSpace(QColorSpace::AdobeRgb).transformationToColorSpace(QColorSpace(QColorSpace::SRgb)).map(adobe);
    QVERIFY(std::abs(expected.red() - adobe.red()) > 2 * kJpegTolerance);

    const auto result = CompressPicture(path, kHugeGoal);
    QVERIFY(result.has_value());
    const QColor pixel = DecodeJpeg(result.value_or(Picture{}).jpeg).pixelColor(kSolidImageSize / 2, kSolidImageSize / 2);
    QVERIFY2(std::abs(pixel.red() - expected.red()) <= kJpegTolerance &&
                 std::abs(pixel.green() - expected.green()) <= kJpegTolerance &&
                 std::abs(pixel.blue() - expected.blue()) <= kJpegTolerance,
             qPrintable(QStringLiteral("got %1, want %2").arg(pixel.name(), expected.name())));
}

void NotesPictureTest::ALargeJpegDecodesScaled() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage image(kLargeJpegSize, QImage::Format_RGB32);
    image.fill(Qt::gray);
    const QString path = SaveImage(dir, QStringLiteral("large.jpg"), image, "JPG");
    QVERIFY(!path.isEmpty());

    const int oldLimit = QImageReader::allocationLimit();
    QImageReader::setAllocationLimit(kLowAllocationLimitMb);
    const auto result = CompressPicture(path, kHugeGoal);
    QImageReader::setAllocationLimit(oldLimit);
    QVERIFY(result.has_value());
    QCOMPARE(LongSide(result.value_or(Picture{})), 1920);
}

void NotesPictureTest::AHugeLowBitImageIsRefused() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage image(kHugeMonoSide, kHugeMonoSide, QImage::Format_Mono);
    image.fill(0);
    const QString path = SaveImage(dir, QStringLiteral("mono.pbm"), image, "PBM");
    QVERIFY(!path.isEmpty());
    QVERIFY(!CompressPicture(path, kHugeGoal).has_value());
}

void NotesPictureTest::AFileThatDoesNotDecode() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString badPath = dir.filePath(QStringLiteral("bad.png"));
    QFile badFile(badPath);
    QVERIFY(badFile.open(QIODevice::WriteOnly));
    badFile.write(QByteArray::fromHex("89504E470D0A1A0A"));
    badFile.write("not a real png");
    badFile.close();
    QVERIFY(!CompressPicture(badPath, kHugeGoal).has_value());

    const QString emptyPath = dir.filePath(QStringLiteral("empty.png"));
    QFile emptyFile(emptyPath);
    QVERIFY(emptyFile.open(QIODevice::WriteOnly));
    emptyFile.close();
    QVERIFY(!CompressPicture(emptyPath, kHugeGoal).has_value());
}

QTEST_GUILESS_MAIN(NotesPictureTest)
#include "notes_picture_test.moc"
