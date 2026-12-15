
#pragma once

#include <QImage>
#include <QString>

#include "src/ui/messenger/in_window_popup.h"

namespace haoma::desktop {

class ImageViewer final : public InWindowPopup {
    Q_OBJECT

   public:
    struct At {
        QString chatId;
        QString msgId;
    };
    ImageViewer(const At& at, const theme::Theme& theme, QWidget* parent);

    [[nodiscard]] const At& Row() const { return at_; }
    void ShowImage(const QImage& image);
    void ShowFailed();

   protected:
    [[nodiscard]] QSize PanelSize(const QSize& page) const override;
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

   private:
    At at_;
    QImage image_;
    QString words_;
};

}  
