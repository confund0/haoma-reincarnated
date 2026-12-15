
#pragma once

#include <QLoggingCategory>
#include <QString>
#include <QVariant>
#include <QWidget>

#include <cstddef>
#include <functional>
#include <vector>

#include "src/core/secret_text.h"

class QFocusEvent;
class QKeyEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QToolButton;

namespace haoma::desktop {

Q_DECLARE_LOGGING_CATEGORY(lcPassphraseField)

class PassphraseField final : public QWidget {
    Q_OBJECT

   public:
    struct Hooks {
        std::function<void()> changed;
        std::function<void(const SecretText& passphrase)> submit;
        std::function<void()> showToggled;
    };

    struct Options {
        bool pin = false;
        QString placeholder;
    };

    explicit PassphraseField(Hooks hooks, QWidget* parent = nullptr);
    PassphraseField(Hooks hooks, Options options, QWidget* parent = nullptr);

    void Clear();
    [[nodiscard]] const SecretText& Text() const { return text_; }
    void Submit();
    [[nodiscard]] bool IsEmpty() const;
    void SetShown(bool shown);

    [[nodiscard]] QSize sizeHint() const override;

   protected:
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    [[nodiscard]] QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

   private:
    [[nodiscard]] int TextRoom() const;
    [[nodiscard]] std::vector<int> CaretStops() const;
    void KeepCaretInView(const std::vector<int>& stops);
    [[nodiscard]] bool InsertAtCaret(QStringView text);
    void Changed();
    bool MoveCaret(const QKeyEvent& event);

    [[nodiscard]] bool Takes(const QString& text) const;
    [[nodiscard]] std::size_t Capacity() const {
        return options_.pin ? SecretText::kPinBytes : SecretText::kPassphraseBytes;
    }

    Hooks hooks_;
    Options options_;
    SecretText text_;
    QToolButton* show_;
    bool shown_ = false;
    std::size_t caret_ = 0;
    int scroll_ = 0;
};

}  
