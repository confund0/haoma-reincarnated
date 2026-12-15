
#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

namespace haoma::desktop::image_decode {

inline constexpr qint64 kMaxDecodePixels = 40'000'000;
inline constexpr qint64 kMaxDecodePixelsUnscaled = 16'000'000;
inline constexpr int kAllocationLimitMb = 128;

[[nodiscard]] QImage Decode(const QByteArray& bytes, const QString& sniffedMime, int maxSide);

[[nodiscard]] QImage PixelsOnly(const QImage& image);

void Start();

}  
