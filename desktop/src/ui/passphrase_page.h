
#pragma once

#include <QList>
#include <QStringView>
#include <QWidget>

#include <chrono>
#include <cstdint>
#include <functional>
#include <string_view>

#include "src/core/secret_text.h"
#include "src/core/store.h"

class QAction;
class QKeyEvent;
class QLabel;
class QMenu;
class QPushButton;
class QTimer;
class QWheelEvent;

namespace haoma::desktop {

class PassphraseField;

class PassphrasePage final : public QWidget {
    Q_OBJECT

   public:
    struct Sends {
        std::function<void(std::string_view action)> person;
        std::function<void(std::string_view event)> system;
        std::function<QString(std::string_view verb, const SecretText& secret)> secret;
    };

    static constexpr std::chrono::seconds kWait{5};
    static constexpr std::chrono::seconds kRestoreRead{20};

    PassphrasePage(const Store* store, Sends sends, QWidget* parent = nullptr);

    void Follow();
    [[nodiscard]] const QList<QMenu*>& Menus() const { return menus_; }

   protected:
    void keyPressEvent(QKeyEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

   private:
    void BuildMenus();
    void BuildLayout();
    void Open();
    void Leave();
    void Submit(const SecretText& passphrase, bool byDefault);
    void ShowRefusal(const QString& code);
    void ShowError(QStringView sentence);
    void SetZoom(double zoom);
    void FollowUnlockButton();

    const Store* store_;
    Sends sends_;
    QList<QMenu*> menus_;
    QAction* zoomIn_ = nullptr;
    QAction* zoomOut_ = nullptr;
    QAction* resetZoom_ = nullptr;
    QLabel* heading_ = nullptr;
    QLabel* createsVault_ = nullptr;
    PassphraseField* field_ = nullptr;
    QPushButton* unlock_ = nullptr;
    QLabel* busy_ = nullptr;
    QLabel* error_ = nullptr;
    QLabel* restorePending_ = nullptr;
    QPushButton* useDefault_ = nullptr;
    QTimer* wait_;
    bool open_ = false;
    bool unlocking_ = false;
    bool restoreShown_ = false;
    bool byDefault_ = false;
    std::uint64_t refusalsSeen_ = 0;
    double zoom_ = 1.0;
    int wheelDelta_ = 0;
};

}  
