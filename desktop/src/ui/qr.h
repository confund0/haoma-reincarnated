
#pragma once

#include <QImage>
#include <QSize>
#include <QString>

#include <optional>

namespace haoma::desktop::qr {

inline constexpr int kQuietZone = 4;
inline constexpr qint64 kMaxPictureBytes = 20LL * 1024 * 1024;
inline constexpr int kMaxSide = 8192;
inline constexpr qint64 kMaxPixels = 4096LL * 4096;

[[nodiscard]] bool Fits(QSize size);

[[nodiscard]] QImage Encode(const QString& text);

[[nodiscard]] std::optional<QString> Decode(const QImage& picture);

}  
