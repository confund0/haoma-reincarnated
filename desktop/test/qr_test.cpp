
#include <QColor>
#include <QImage>
#include <QPainter>
#include <QTest>
#include <QTransform>

#include <ZXing/ImageView.h>
#include <ZXing/ReadBarcode.h>

#include <optional>
#include <string>

#include "src/ui/qr.h"

namespace qr = haoma::desktop::qr;

class QrTest final : public QObject {
    Q_OBJECT

   private slots:
    void CodeReadsBackAsTheWords();
    void CodeHasItsQuietZone();
    void TurnedOrLightOnDarkReadsToo();
    void NoCodeGivesNothing();
    void TransparentBackgroundReadsAsWhite();
    void PictureTooBigIsNotRead();
};

namespace {

QString SevenWords() { return QStringLiteral("acid bolt cleat dent fable gown junky"); }

QImage Shown(const QImage& code) {
    constexpr int kScale = 6;
    return code.scaled(code.size() * kScale, Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

}  

void QrTest::CodeReadsBackAsTheWords() {
    const QImage code = qr::Encode(SevenWords());
    QVERIFY(!code.isNull());
    QCOMPARE(code.width(), code.height());
    QCOMPARE(qr::Decode(Shown(code)), std::optional<QString>(SevenWords()));
    const QImage grey = Shown(code).convertToFormat(QImage::Format_Grayscale8);
    const ZXing::ImageView view(grey.constBits(), grey.width(), grey.height(), ZXing::ImageFormat::Lum,
                                static_cast<int>(grey.bytesPerLine()));
    QCOMPARE(ZXing::ReadBarcode(view).ecLevel(), std::string("M"));
}

void QrTest::CodeHasItsQuietZone() {
    const QImage code = qr::Encode(SevenWords());
    QVERIFY(code.width() >= 21 + (2 * qr::kQuietZone));
    for (int i = 0; i < code.width(); ++i) {
        for (int band = 0; band < qr::kQuietZone; ++band) {
            QCOMPARE(QColor(code.pixel(i, band)), QColor(Qt::white));
            QCOMPARE(QColor(code.pixel(band, i)), QColor(Qt::white));
            QCOMPARE(QColor(code.pixel(i, code.height() - 1 - band)), QColor(Qt::white));
            QCOMPARE(QColor(code.pixel(code.width() - 1 - band, i)), QColor(Qt::white));
        }
    }
    QCOMPARE(QColor(code.pixel(qr::kQuietZone, qr::kQuietZone)), QColor(Qt::black));
}

void QrTest::TurnedOrLightOnDarkReadsToo() {
    const QImage shown = Shown(qr::Encode(SevenWords()));
    constexpr int kQuarter = 90;
    const QImage turned = shown.transformed(QTransform().rotate(kQuarter));
    QCOMPARE(qr::Decode(turned), std::optional<QString>(SevenWords()));
    QImage inverted = shown.convertToFormat(QImage::Format_RGB32);
    inverted.invertPixels();
    QCOMPARE(qr::Decode(inverted), std::optional<QString>(SevenWords()));
}

void QrTest::NoCodeGivesNothing() {
    constexpr int kSide = 200;
    QImage blank(kSide, kSide, QImage::Format_RGB32);
    blank.fill(Qt::white);
    QPainter painter(&blank);
    painter.drawText(blank.rect(), Qt::AlignCenter, SevenWords());
    painter.end();
    QVERIFY(!qr::Decode(blank).has_value());
    QVERIFY(!qr::Decode(QImage()).has_value());
}

void QrTest::TransparentBackgroundReadsAsWhite() {
    const QImage shown = Shown(qr::Encode(SevenWords())).convertToFormat(QImage::Format_ARGB32);
    QImage cut(shown.size(), QImage::Format_ARGB32);
    cut.fill(Qt::transparent);
    constexpr int kMidGrey = 128;
    for (int y = 0; y < shown.height(); ++y) {
        for (int x = 0; x < shown.width(); ++x) {
            if (qGray(shown.pixel(x, y)) < kMidGrey) {
                cut.setPixel(x, y, shown.pixel(x, y));
            }
        }
    }
    QCOMPARE(qr::Decode(cut), std::optional<QString>(SevenWords()));
}

void QrTest::PictureTooBigIsNotRead() {
    constexpr int kWide = 70000;
    QImage wide(kWide, 1, QImage::Format_Grayscale8);
    wide.fill(0);
    QVERIFY(!qr::Fits(wide.size()));
    QVERIFY(!qr::Decode(wide).has_value());
    QVERIFY(qr::Fits(QSize(3840, 2160)));
    QVERIFY(!qr::Fits(QSize(qr::kMaxSide + 1, 1)));
    QVERIFY(!qr::Fits(QSize(5000, 5000)));
    QVERIFY(!qr::Fits(QSize()));
}

QTEST_MAIN(QrTest)
#include "qr_test.moc"
