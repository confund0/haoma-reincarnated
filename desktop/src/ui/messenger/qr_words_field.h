
#pragma once

#include <QLatin1StringView>
#include <QPointer>
#include <QString>
#include <QWidget>

class QFileDialog;
class QImage;
class QLabel;
class QLineEdit;
class QToolButton;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class QrWordsField final : public QWidget {
    Q_OBJECT

   public:
    QrWordsField(QLatin1StringView name, const QString& placeholder, QWidget* parent = nullptr);

    void SetText(const QString& text);
    [[nodiscard]] QString Text() const;
    void SetOpen(bool open);
    void SetTheme(const theme::Theme& theme);
    void CloseForLock();
    [[nodiscard]] QLineEdit* Line() const { return words_; }

   signals:
    void Edited(const QString& text);
    void Submitted();
    void CopyWanted(const QString& text);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void OpenFile();
    void ReadFile(const QString& path);
    void ReadClipboard();
    void Take(const QImage& picture);
    void ShowError(const char* line);

    QString name_;
    QLineEdit* words_;
    QToolButton* readQr_;
    QLabel* error_;
    QPointer<QFileDialog> dialog_;
};

}  
