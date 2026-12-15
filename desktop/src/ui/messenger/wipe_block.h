
#pragma once

#include <QJsonObject>
#include <QString>
#include <QWidget>

#include <functional>
#include <string_view>

class QHideEvent;
class QLabel;
class QLineEdit;
class QPushButton;

namespace haoma::desktop {

struct Store;
class PassphraseField;
class SecretText;

class WipeBlock final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;
    using SendPin = std::function<QString(const SecretText& pin)>;

    WipeBlock(const Store* store, Send send, SendPin sendPin, int indent, QWidget* parent = nullptr);

    void Follow();

    [[nodiscard]] PassphraseField* PinField() const { return pin_; }
    [[nodiscard]] QLineEdit* WordField() const { return word_; }
    [[nodiscard]] QPushButton* Button() const { return button_; }
    [[nodiscard]] QString Note() const;

   protected:
    void hideEvent(QHideEvent* event) override;

   private:
    void Press();
    void ClearFields();

    const Store* store_;
    Send send_;
    SendPin sendPin_;
    PassphraseField* pin_ = nullptr;
    QLineEdit* word_ = nullptr;
    QPushButton* button_ = nullptr;
    QLabel* note_ = nullptr;
};

}  
