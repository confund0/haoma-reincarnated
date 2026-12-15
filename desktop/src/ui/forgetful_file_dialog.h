
#pragma once

#include <QDir>
#include <QFileDialog>
#include <QList>
#include <QString>
#include <QUrl>

namespace haoma::desktop {

class ForgetfulFileDialog final : public QFileDialog {
   public:
    ForgetfulFileDialog(QWidget* parent, const QString& caption, const QString& directory)
        : QFileDialog(parent, caption, directory), sidebar_(sidebarUrls()) {}
    ~ForgetfulFileDialog() override {
        setHistory({});
        setSidebarUrls(sidebar_);
        setDirectory(QDir::homePath());
    }
    ForgetfulFileDialog(const ForgetfulFileDialog&) = delete;
    ForgetfulFileDialog& operator=(const ForgetfulFileDialog&) = delete;
    ForgetfulFileDialog(ForgetfulFileDialog&&) = delete;
    ForgetfulFileDialog& operator=(ForgetfulFileDialog&&) = delete;

   private:
    QList<QUrl> sidebar_;
};

}  
