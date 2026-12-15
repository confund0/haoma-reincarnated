
#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <optional>

namespace haoma::desktop::notes {

inline constexpr qint64 kPictureGoalBytes = 500'000;

struct Picture {
    QByteArray jpeg{};
    int quality = 0;   
    int longSide = 0;  
};

[[nodiscard]] std::optional<Picture> CompressPicture(const QString& source, qint64 goal);

}  
