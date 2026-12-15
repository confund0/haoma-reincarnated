
#include <QtTest/QtTest>

#include <QBuffer>
#include <QByteArray>
#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QRandomGenerator>
#include <QTemporaryDir>

#include "src/ui/messenger/paste_dir.h"

namespace {

namespace paste_dir = haoma::desktop::paste_dir;

constexpr qint64 kRoomyCap = 1048576;
constexpr int kSide = 8;
constexpr QRgb kFill = 0xff3366ccU;
constexpr int kNoiseSide = 64;
constexpr quint32 kSeed = 7;
constexpr qsizetype kCapShare = 4;
constexpr QFile::Permissions kOwnerAll = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
constexpr QFile::Permissions kOthers = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther |
                                       QFile::WriteOther | QFile::ExeOther;

QImage Small() {
    QImage image(kSide, kSide, QImage::Format_RGB32);
    image.fill(kFill);
    return image;
}

QImage Noise() {
    QImage image(kNoiseSide, kNoiseSide, QImage::Format_RGB32);
    QRandomGenerator random(kSeed);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            image.setPixel(x, y, random.generate());
        }
    }
    return image;
}

QByteArray PngOf(const QImage& image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QByteArray ReadAll(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList Entries(const QString& dir) {
    return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

bool OwnerOnly(const QString& path) {
    const QFile::Permissions perms = QFile::permissions(path);
    return (perms & kOwnerAll) == kOwnerAll && (perms & kOthers) == QFile::Permissions();
}

}  

class PasteDirTest : public QObject {
    Q_OBJECT

   private slots:
    void cleanup();
    void WriteMakesAPrivateRootAndOneSubdirPerPaste();
    void AnExistingRootIsMadePrivate();
    void SymlinkRootWritesNothing();
    void PngHasPixelsOnly();
    void BigImageIsScaledUnderTheCap();
    void HoldsOnlyItsOwnPaths();
    void EmptyRemovesEveryPasteAndKeepsTheRoot();
    void InitAtEmptiesOldPastes();
};

void PasteDirTest::cleanup() { paste_dir::InitAt(QString()); }

void PasteDirTest::WriteMakesAPrivateRootAndOneSubdirPerPaste() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString root = tmp.filePath(QStringLiteral("paste"));
    paste_dir::InitAt(root);
    const QString first = paste_dir::Write(Small(), kRoomyCap);
    const QString second = paste_dir::Write(Small(), kRoomyCap);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());
    QVERIFY(OwnerOnly(root));
    const QFileInfo firstInfo(first);
    const QFileInfo secondInfo(second);
    QCOMPARE(firstInfo.fileName(), QStringLiteral("image.png"));
    QCOMPARE(secondInfo.fileName(), QStringLiteral("image.png"));
    QVERIFY(firstInfo.absolutePath() != secondInfo.absolutePath());
    QCOMPARE(QFileInfo(firstInfo.absolutePath()).absolutePath(), QFileInfo(root).absoluteFilePath());
    QCOMPARE(QFileInfo(secondInfo.absolutePath()).absolutePath(), QFileInfo(root).absoluteFilePath());
    QCOMPARE(Entries(root).size(), 2);
}

void PasteDirTest::AnExistingRootIsMadePrivate() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString root = tmp.filePath(QStringLiteral("paste"));
    QVERIFY(QDir().mkdir(root, kOwnerAll | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther));
    QVERIFY(!OwnerOnly(root));
    paste_dir::InitAt(root);
    QVERIFY(!paste_dir::Write(Small(), kRoomyCap).isEmpty());
    QVERIFY(OwnerOnly(root));
}

void PasteDirTest::SymlinkRootWritesNothing() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString target = tmp.filePath(QStringLiteral("target"));
    const QString link = tmp.filePath(QStringLiteral("paste"));
    QVERIFY(QDir().mkdir(target));
    QVERIFY(QFile::link(target, link));
    paste_dir::InitAt(link);
    QVERIFY(paste_dir::Write(Small(), kRoomyCap).isEmpty());
    QVERIFY(!paste_dir::Any());
    QVERIFY(Entries(target).isEmpty());
}

void PasteDirTest::PngHasPixelsOnly() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    paste_dir::InitAt(tmp.filePath(QStringLiteral("paste")));
    QImage tagged = Small();
    tagged.setText(QStringLiteral("Comment"), QStringLiteral("Quokka-secret"));
    tagged.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));
    const QByteArray plain = PngOf(tagged);
    QVERIFY(plain.contains("tEXt"));
    QVERIFY(plain.contains("iCCP"));
    const QString path = paste_dir::Write(tagged, kRoomyCap);
    QVERIFY(!path.isEmpty());
    const QByteArray bytes = ReadAll(path);
    QVERIFY(!bytes.isEmpty());
    for (const char* chunk : {"tEXt", "zTXt", "iTXt", "iCCP", "Quokka-secret"}) {
        QVERIFY2(!bytes.contains(chunk), chunk);
    }
    const QImage back(path);
    QVERIFY(!back.isNull());
    QVERIFY(back.textKeys().isEmpty());
    QCOMPARE(back.size(), tagged.size());
}

void PasteDirTest::BigImageIsScaledUnderTheCap() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    paste_dir::InitAt(tmp.filePath(QStringLiteral("paste")));
    const QImage noise = Noise();
    const qint64 cap = PngOf(noise).size() / kCapShare;
    const QString path = paste_dir::Write(noise, cap);
    QVERIFY(!path.isEmpty());
    QVERIFY(QFileInfo(path).size() <= cap);
    const QImage back(path);
    QVERIFY(!back.isNull());
    QVERIFY(back.width() < noise.width());
    QVERIFY(back.height() < noise.height());
}

void PasteDirTest::HoldsOnlyItsOwnPaths() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString root = tmp.filePath(QStringLiteral("paste"));
    paste_dir::InitAt(root);
    const QString path = paste_dir::Write(Small(), kRoomyCap);
    QVERIFY(paste_dir::Holds(path));
    QVERIFY(!paste_dir::Holds(root + QStringLiteral("x/abc/image.png")));
    QVERIFY(!paste_dir::Holds(root));
    QVERIFY(!paste_dir::Holds(QString()));
}

void PasteDirTest::EmptyRemovesEveryPasteAndKeepsTheRoot() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString root = tmp.filePath(QStringLiteral("paste"));
    paste_dir::InitAt(root);
    QVERIFY(!paste_dir::Any());
    QVERIFY(!paste_dir::Write(Small(), kRoomyCap).isEmpty());
    QVERIFY(!paste_dir::Write(Small(), kRoomyCap).isEmpty());
    QVERIFY(paste_dir::Any());
    paste_dir::Empty();
    QVERIFY(!paste_dir::Any());
    QVERIFY(QFileInfo(root).isDir());
    QVERIFY(Entries(root).isEmpty());
}

void PasteDirTest::InitAtEmptiesOldPastes() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString root = tmp.filePath(QStringLiteral("paste"));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/old1")));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/old2")));
    QFile file(root + QStringLiteral("/old1/image.png"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(PngOf(Small())) > 0);
    file.close();
    paste_dir::InitAt(root);
    QVERIFY(QFileInfo(root).isDir());
    QVERIFY(Entries(root).isEmpty());
    QVERIFY(!paste_dir::Any());
}

QTEST_GUILESS_MAIN(PasteDirTest)

#include "paste_dir_test.moc"
