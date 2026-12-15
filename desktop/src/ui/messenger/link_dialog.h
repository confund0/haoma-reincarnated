
#pragma once

#include <QDialog>
#include <QString>

class QCloseEvent;

namespace haoma::desktop {

class LinkDialog final : public QDialog {
    Q_OBJECT

   public:
    LinkDialog(const QString& url, bool torBrowser, QWidget* parent);

    [[nodiscard]] const QString& Url() const { return url_; }

   signals:
    void OpenWanted(const QString& url, const QString& browser);
    void CopyWanted(const QString& url);
    void CloseWanted(const QString& url);

   public slots:
    void reject() override;

   protected:
    void closeEvent(QCloseEvent* event) override;

   private:
    QString url_;
};

}  
