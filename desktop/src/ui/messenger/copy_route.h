
#pragma once

#include <QImage>
#include <QObject>
#include <QPlainTextEdit>
#include <QString>

class QLineEdit;
class QMimeData;

namespace haoma::desktop {

class CopyRoute final : public QObject {
    Q_OBJECT

   public:
    static CopyRoute* Install(QLineEdit* field);
    static CopyRoute* Install(QPlainTextEdit* field);
    [[nodiscard]] static CopyRoute* Of(QWidget* widget);

    void Copy();
    void Cut();

   signals:
    void Wanted(const QString& text);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    CopyRoute(QWidget* field, QLineEdit* line, QPlainTextEdit* box);
    [[nodiscard]] QString Selected() const;
    void ShowMenu(const QPoint& globalPos);

    QLineEdit* line_;
    QPlainTextEdit* box_;
};

class MarkedTextBox final : public QPlainTextEdit {
    Q_OBJECT

   public:
    using QPlainTextEdit::QPlainTextEdit;

   signals:
    void FilePasted(const QString& path);
    void ImagePasted(const QImage& image);

   protected:
    [[nodiscard]] QMimeData* createMimeDataFromSelection() const override;
    [[nodiscard]] bool canInsertFromMimeData(const QMimeData* source) const override;
    void insertFromMimeData(const QMimeData* source) override;
    void dropEvent(QDropEvent* event) override;

   private:
    bool TakeFile(const QMimeData& source);
};

}  
