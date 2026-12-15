
#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QSize>
#include <QString>
#include <QToolButton>

#include <chrono>
#include <functional>
#include <optional>

#include "src/core/notices.h"
#include "src/core/status.h"

class QContextMenuEvent;
class QPaintEvent;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class StatusLight final : public QToolButton {
    Q_OBJECT

   public:
    using Lamp = status::Lamp;
    using ShownPeer = std::function<QString()>;

    static constexpr std::chrono::seconds kLocalFresh{15};
    static constexpr std::chrono::seconds kLocalStale{60};
    static constexpr std::chrono::seconds kTick{10};

    explicit StatusLight(const StatusPart* status, QWidget* parent = nullptr);

    [[nodiscard]] static Lamp LocalLamp(const StatusPart& status, std::optional<std::chrono::seconds> age);
    [[nodiscard]] Lamp Local() const;
    [[nodiscard]] Lamp Top() const;
    [[nodiscard]] Lamp Middle() const;
    void SetShownPeer(ShownPeer shownPeer);

    void Follow();
    void SetTheme(const theme::Theme& theme);
    [[nodiscard]] QSize sizeHint() const override;

   signals:
    void ResetTorWanted();

   protected:
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

   private:
    [[nodiscard]] QColor Colour(Lamp lamp) const;

    const StatusPart* status_;
    const theme::Theme* theme_;
    quint64 seenPushes_;
    QElapsedTimer age_;
    ShownPeer shownPeer_;
    Lamp drawnTop_ = Lamp::Expired;
    Lamp drawnMiddle_ = Lamp::Expired;
    std::optional<notices::Severity> drawnOutline_;
};

}  
