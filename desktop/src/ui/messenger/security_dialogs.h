
#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QKeyCombination>
#include <QKeySequence>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <string_view>

class QDialogButtonBox;
class QEvent;
class QFocusEvent;
class QKeyEvent;
class QLabel;
class QPushButton;
class QStackedLayout;

namespace haoma::desktop {

Q_DECLARE_LOGGING_CATEGORY(lcSecurity)

class PassphraseField;
class SecretText;
struct Store;

struct SecuritySends {
    std::function<void(std::string_view action, const QJsonObject& args)> action;
    std::function<QString(std::string_view verb, const SecretText& current, const SecretText& next)> change;
    std::function<QString(std::string_view verb, const QJsonObject& args)> keeper;
    std::function<QString(std::string_view verb, const SecretText& secret)> secret;
    std::function<QString(const SecretText& pin)> wipePin;
    std::function<QString(const SecretText& pin)> consentPin;
};

[[nodiscard]] QKeySequence ArmKeys(const QString& saved);

class SecurityDialog : public QDialog {
    Q_OBJECT

   public:
    void Follow(const Store& store);

   public slots:
    void reject() override;

   protected:
    SecurityDialog(SecuritySends sends, QWidget* parent);

    void Finish(QWidget* body);
    virtual QString Send() = 0;
    [[nodiscard]] virtual bool Ready() const = 0;
    [[nodiscard]] virtual QString Reason(const QString& code) const = 0;
    virtual bool Done(const Store& store);
    virtual void SetControlsEnabled(bool enabled) = 0;
    [[nodiscard]] virtual QStringList Messages() const = 0;

    void FollowReady(const QString& line = {});
    void ShowReason(const QString& reason);
    void ShowDoneOnly();

    SecuritySends sends_;

   private:
    void Save();

    QStackedLayout* messageLine_ = nullptr;
    QLabel* reason_ = nullptr;
    QLabel* saving_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
    QPushButton* save_ = nullptr;
    QPushButton* cancel_ = nullptr;
    QString waiting_;
};

class CredentialDialog final : public SecurityDialog {
    Q_OBJECT

   public:
    enum class Kind { Pin, Passphrase };
    CredentialDialog(Kind kind, SecuritySends sends, QWidget* parent);

   protected:
    QString Send() override;
    [[nodiscard]] bool Ready() const override;
    [[nodiscard]] QString Reason(const QString& code) const override;
    bool Done(const Store& store) override;
    void SetControlsEnabled(bool enabled) override;
    [[nodiscard]] QStringList Messages() const override;

   private:
    [[nodiscard]] bool Matching() const;
    [[nodiscard]] QString Mismatch() const;
    [[nodiscard]] static QString VaultCopyNotUpdated();
    void Changed();

    Kind kind_;
    PassphraseField* current_ = nullptr;
    PassphraseField* next_ = nullptr;
    PassphraseField* repeat_ = nullptr;
};

class TorPasswordDialog final : public SecurityDialog {
    Q_OBJECT

   public:
    TorPasswordDialog(SecuritySends sends, QWidget* parent);

   protected:
    QString Send() override;
    [[nodiscard]] bool Ready() const override;
    [[nodiscard]] QString Reason(const QString& code) const override;
    void SetControlsEnabled(bool enabled) override;
    [[nodiscard]] QStringList Messages() const override;

   private:
    PassphraseField* password_ = nullptr;
};

class KeysField final : public QLineEdit {
    Q_OBJECT

   public:
    KeysField(const QKeySequence& keys, QWidget* parent);

    [[nodiscard]] const QKeySequence& Keys() const { return keys_; }
    void SetKeys(const QKeySequence& keys);

   signals:
    void KeysChanged();

   protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;

   private:
    [[nodiscard]] static std::optional<QKeyCombination> Taken(const QKeyEvent& event);

    QKeySequence keys_;
};

class UnlockKeysDialog final : public SecurityDialog {
    Q_OBJECT

   public:
    UnlockKeysDialog(const QString& saved, SecuritySends sends, QWidget* parent);

   protected:
    QString Send() override;
    [[nodiscard]] bool Ready() const override;
    [[nodiscard]] QString Reason(const QString& code) const override;
    void SetControlsEnabled(bool enabled) override;
    [[nodiscard]] QStringList Messages() const override;

   private:
    [[nodiscard]] QString Refusal() const;
    [[nodiscard]] QString TakenBy(const QKeySequence& keys) const;
    void KeysChanged();

    QKeySequence saved_;
    KeysField* edit_ = nullptr;
    QString refusal_;
};

}  
