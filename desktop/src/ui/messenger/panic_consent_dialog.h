
#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QString>

#include <functional>
#include <string_view>

class QHideEvent;
class QLabel;
class QPushButton;

namespace haoma::desktop {

struct Store;
class PassphraseField;
class SecretText;

class PanicConsentDialog final : public QDialog {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;
    using SendPin = std::function<QString(const SecretText& pin)>;

    PanicConsentDialog(const Store* store, Send send, SendPin sendPin, QWidget* parent = nullptr);

    void Follow();
    void CloseQuietly();

    [[nodiscard]] PassphraseField* PinField() const { return pin_; }
    [[nodiscard]] QPushButton* TurnOnButton() const { return turnOn_; }
    [[nodiscard]] QPushButton* CancelButton() const { return cancel_; }
    [[nodiscard]] QString Note() const;

    void reject() override;

   protected:
    void hideEvent(QHideEvent* event) override;

   private:
    void Press();

    const Store* store_;
    Send send_;
    SendPin sendPin_;
    PassphraseField* pin_ = nullptr;
    QPushButton* turnOn_ = nullptr;
    QPushButton* cancel_ = nullptr;
    QLabel* note_ = nullptr;
    bool quiet_ = false;
};

}  
