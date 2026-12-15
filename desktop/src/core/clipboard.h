
#pragma once

#include <QImage>
#include <QString>

#include <chrono>

#include "src/core/store.h"

namespace haoma::desktop::clipboard {

inline constexpr std::chrono::seconds kClearAfter{30};

struct Copy {
    QString text;
    QString html;
    QImage image;
};
bool Take(Store& store, const Copy& copy);
bool TimerRan(Store& store);
bool TakeLock(Store& store);

}  
