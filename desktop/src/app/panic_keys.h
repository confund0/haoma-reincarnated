
#pragma once

#include <QElapsedTimer>
#include <QObject>

#include <array>
#include <chrono>
#include <functional>

class QCoreApplication;
class QEvent;
class QKeyEvent;

namespace haoma::desktop {

class PanicKeys : public QObject {
   public:
    static constexpr std::chrono::milliseconds kEscapeWindow{1500};

    PanicKeys(QCoreApplication& app, std::function<void()> panic);
    ~PanicKeys() override;
    PanicKeys(const PanicKeys&) = delete;
    PanicKeys& operator=(const PanicKeys&) = delete;
    PanicKeys(PanicKeys&&) = delete;
    PanicKeys& operator=(PanicKeys&&) = delete;

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void OnPress(const QKeyEvent& key);
    void CountEscape();
    void Panic();

    QCoreApplication& app_;
    std::function<void()> panic_;
    QElapsedTimer clock_;
    std::array<qint64, 2> escapes_{};
    int counted_ = 0;
};

}  
