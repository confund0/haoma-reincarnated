
#pragma once

#include <QImage>
#include <QString>
#include <QWidget>

#include <cstdint>

#include "src/core/video_frame.h"

class QKeyEvent;
class QPainter;
class QTimer;

namespace haoma::desktop {

class GlyphButton;
struct CallsPart;

namespace theme {
struct Theme;
}

class VideoCallView final : public QWidget {
    Q_OBJECT

   public:
    static constexpr int kTickMs = 33;

    explicit VideoCallView(const CallsPart* calls, QWidget* parent = nullptr);

    void SetFrames(const video::CallFrames* frames) { frames_ = frames; }
    void SetTheme(const theme::Theme& theme);
    void Show(const QString& callId);
    [[nodiscard]] const QString& CallId() const { return callId_; }
    [[nodiscard]] QString Overlay() const;
    [[nodiscard]] QString OwnWords() const;
    [[nodiscard]] QRect OwnBox() const;

   signals:
    void MinimizeWanted();

   protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

   private:
    void Tick();
    bool TickOwn();
    void PaintOwn(QPainter& painter) const;
    void Clear();

    const CallsPart* calls_;
    const video::CallFrames* frames_ = nullptr;
    const theme::Theme* theme_;
    GlyphButton* minimize_;
    QTimer* tick_;
    QString callId_;
    QImage image_;
    video::Sync sync_;
    bool connecting_ = true;
    bool cameraOff_ = false;
    QImage ownImage_;
    std::uint64_t ownSeen_ = 0;
    QString ownWords_;
};

}  
