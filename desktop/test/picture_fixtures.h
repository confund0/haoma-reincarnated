
#pragma once

#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QString>
#include <QTemporaryDir>
#include <QtGlobal>

namespace haoma::desktop::notes::fixtures {

constexpr int kColorChannelMax = 255;
constexpr int kStripeImageWidth = 40;
constexpr int kStripeImageHeight = 20;

inline QByteArray ExifBlock() {
    QByteArray block;
    block += QByteArray::fromHex("FFE10040");                    
    block += QByteArray::fromHex("457869660000");                
    block += QByteArray::fromHex("4D4D002A00000008");            
    block += QByteArray::fromHex("0002");                        
    block += QByteArray::fromHex("011200030000000100060000");    
    block += QByteArray::fromHex("882500040000000100000026");    
    block += QByteArray::fromHex("00000000");                    
    block += QByteArray::fromHex("0001");                        
    block += QByteArray::fromHex("00010002000000024E000000");    
    block += QByteArray::fromHex("00000000");                    
    return block;
}

inline QString MakeExifJpeg(const QTemporaryDir& dir, const QString& name) {
    QImage image(kStripeImageWidth, kStripeImageHeight, QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            image.setPixel(x, y,
                            x < kStripeImageWidth / 2 ? qRgb(kColorChannelMax, 0, 0) : qRgb(0, 0, kColorChannelMax));
        }
    }
    const QString plainPath = dir.filePath(QStringLiteral("plain.jpg"));
    if (!image.save(plainPath, "JPG")) {
        return {};
    }

    QFile plainFile(plainPath);
    if (!plainFile.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray plainBytes = plainFile.readAll();
    plainFile.close();

    if (!plainBytes.startsWith(QByteArray::fromHex("FFD8"))) {
        return {};
    }
    const QByteArray withExif = plainBytes.left(2) + ExifBlock() + plainBytes.mid(2);

    const QString exifPath = dir.filePath(name);
    QFile exifFile(exifPath);
    if (!exifFile.open(QIODevice::WriteOnly) || exifFile.write(withExif) != withExif.size()) {
        return {};
    }
    exifFile.close();
    return exifPath;
}

}  
