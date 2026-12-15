
#pragma once

#include <QWidget>

#include <optional>

#include "src/core/store_calls.h"

class QMouseEvent;
class QPaintEvent;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class CallLevels final : public QWidget {
    Q_OBJECT

   public:
    explicit CallLevels(QWidget* parent = nullptr);

    void SetTheme(const theme::Theme& theme);
    void SetStreams(const std::optional<StreamVolume>& spk, const std::optional<StreamVolume>& mic);
    void ShowPeaks(const AudioPeaks& peaks);

    [[nodiscard]] QSize sizeHint() const override;

   signals:
    void VolumeWanted(const QString& stream, double volume);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

   private:
    [[nodiscard]] int LineAt(int y) const;
    [[nodiscard]] QRect BarRect(int line) const;
    void SetAt(int x);

    const theme::Theme* theme_;
    std::optional<StreamVolume> spk_;
    std::optional<StreamVolume> mic_;
    float shownMic_ = 0;
    float shownSpk_ = 0;
    int dragged_ = 0;
};

}  
