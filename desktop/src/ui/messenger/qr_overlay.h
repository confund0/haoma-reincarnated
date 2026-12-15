
#pragma once

#include <QPoint>
#include <QString>
#include <QTimer>
#include <QWidget>

class QLabel;
class QPushButton;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class QrOverlay final : public QWidget {
    Q_OBJECT

   public:
    explicit QrOverlay(QWidget* parent);

    void SetTheme(const theme::Theme& theme);

    struct Shown {
        QString handleId;
        QString words;
        QPoint topLeft;
    };

    void Open(const Shown& shown);
    [[nodiscard]] const QString& HandleId() const { return handleId_; }

    static constexpr int kShownMs = 60000;
    static constexpr int kCodeSide = 280;

   protected:
    void hideEvent(QHideEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

   private:
    const theme::Theme* theme_;
    QString handleId_;
    QTimer clock_;
    QLabel* code_;
    QLabel* words_;
    QPushButton* hide_;
};

}  
