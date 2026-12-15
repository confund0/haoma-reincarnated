
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <functional>

#include "src/core/clipboard.h"

class QMimeData;

namespace haoma::desktop {

void MarkHidden(QMimeData& data);

class ClipboardOwner final : public QObject {
    Q_OBJECT

   public:
    ClipboardOwner(std::chrono::milliseconds clearAfter, std::function<void()> timerRan);

    void Put(const clipboard::Copy& copy);
    void Clear();
    static void ClearSelection();

   private:
    QTimer timer_;
    std::function<void()> timerRan_;
    const QMimeData* put_ = nullptr;
    std::uint64_t serial_ = 0;
};

}  
