
#pragma once

#include <QMessageBox>
#include <QString>

namespace haoma::desktop {

class ForgetfulFileDialog;

inline constexpr bool kConfirmOpen = true;

class OpenQuestion final : public QMessageBox {
    Q_OBJECT

   public:
    struct Ask {
        QString chatId;
        QString msgId;
        QString declaredMime;
        QString sniffedMime;
        bool mismatch = false;
    };
    OpenQuestion(const Ask& ask, QWidget* parent);
    [[nodiscard]] const QString& ChatId() const { return chatId_; }
    [[nodiscard]] const QString& MsgId() const { return msgId_; }
    [[nodiscard]] static QString MismatchWords(const Ask& ask);

   signals:
    void OpenConfirmed();
    void OpenCancelled();

   private:
    QString chatId_;
    QString msgId_;
};

struct SaveStart {
    QString folder;
    QString name;
};
ForgetfulFileDialog* NewSaveDialog(const SaveStart& start, QWidget* parent);

}  
