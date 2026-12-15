
#pragma once

#include <QIcon>
#include <QObject>
#include <QTimer>

#include <chrono>
#include <functional>

#include "src/core/secret_text.h"

class QAction;
class QColor;
class QKeyEvent;
class QLineEdit;

namespace haoma::desktop {

class ArmedSearch final : public QObject {
    Q_OBJECT

   public:
    struct Hooks {
        std::function<void()> leave;
        std::function<void(const SecretText& pin)> submit;
    };

    static constexpr std::chrono::seconds kDisarmAfter{5};

    ArmedSearch(QLineEdit* field, Hooks hooks, QObject* parent = nullptr);

    void Arm(const QColor& colour);
    void Disarm();
    [[nodiscard]] bool Armed() const { return armed_; }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void TakeKey(const QKeyEvent& key);
    void Submit();
    void Leave();

    QLineEdit* field_;
    Hooks hooks_;
    QAction* glass_;
    QIcon plainGlass_;
    QTimer idle_{this};
    SecretText pin_{SecretText::kPinBytes};
    Qt::InputMethodHints hints_;
    QMetaObject::Connection focusWatch_;
    bool armed_ = false;
    bool submitting_ = false;
};

}  
