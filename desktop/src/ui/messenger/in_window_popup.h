
#pragma once

#include <QPointer>
#include <QWidget>

class QPushButton;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class InWindowPopup : public QWidget {
    Q_OBJECT

   public:
    InWindowPopup(const theme::Theme& theme, QWidget* parent);

    [[nodiscard]] QWidget* Panel() const { return panel_; }
    void SetTheme(const theme::Theme& theme);
    void Open(QWidget* focus = nullptr);
    void Close();
    [[nodiscard]] bool IsClosed() const { return closed_; }
    void SetDefaultButton(QPushButton* button);
    [[nodiscard]] static bool Covers(const QWidget* widget);
    [[nodiscard]] const theme::Theme& Theme() const { return *theme_; }

   signals:
    void Closed();

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool focusNextPrevChild(bool next) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    [[nodiscard]] virtual QSize PanelSize(const QSize& page) const;
    void Place();

   private:
    const theme::Theme* theme_;
    QWidget* panel_;
    QPointer<QWidget> focusBack_;
    QPointer<QPushButton> default_;
    bool closed_ = false;
};

}  
