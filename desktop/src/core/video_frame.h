
#pragma once

#include <QHash>
#include <QImage>
#include <QSet>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>

namespace haoma::desktop {
struct ClockSample;
}

namespace haoma::desktop::video {

inline constexpr int kWidth = 480;
inline constexpr int kHeight = 640;
inline constexpr std::size_t kHeaderBytes = 8;
inline constexpr std::size_t kFrameBytes = std::size_t{kWidth} * kHeight * 3 / 2;
inline constexpr std::size_t kWireBytes = kHeaderBytes + kFrameBytes;

using ReadFn = std::function<std::ptrdiff_t(std::span<std::uint8_t>)>;

enum class ReadEnd { Frame, Closed, Short, Failed };

[[nodiscard]] ReadEnd ReadFrame(const ReadFn& read, std::span<std::uint8_t> buffer);

[[nodiscard]] QImage ToImage(std::span<const std::uint8_t> i420);

[[nodiscard]] std::int64_t PtsOf(std::span<const std::uint8_t> frame);

inline constexpr std::size_t kRingFrames = 30;

class FrameSlot {
   public:
    explicit FrameSlot(std::size_t capacity = 1);
    void Put(QImage image, std::int64_t ptsNs);
    [[nodiscard]] std::optional<QImage> TakeNewer(std::uint64_t& seen);
    [[nodiscard]] std::optional<QImage> Pick(std::int64_t targetNs, std::uint64_t& seen);
    [[nodiscard]] std::optional<std::int64_t> NewestPts();

   private:
    struct Frame {
        QImage image;
        std::int64_t ptsNs = 0;
        std::uint64_t sequence = 0;
    };

    std::mutex mutex_;
    std::size_t capacity_;
    std::deque<Frame> ring_;
    std::uint64_t sequence_ = 0;
};

class Sync {
   public:
    static constexpr std::int64_t kStaleNs = 5'000'000'000;
    static constexpr std::int64_t kSnapNs = 500'000'000;
    static constexpr std::int64_t kRestartNs = 5'000'000'000;

    void Reset(const QString& shortId);
    [[nodiscard]] std::optional<QImage> Next(FrameSlot& slot, const ClockSample* sample, std::int64_t nowNs);
    void PassOver(FrameSlot& slot);
    [[nodiscard]] bool Syncing() const { return syncing_; }

   private:
    void Mark(bool syncing, const char* reason);

    QString shortId_;
    std::uint64_t seen_ = 0;
    std::optional<std::int64_t> lastTargetNs_;
    bool syncing_ = true;
    bool snapped_ = false;
    bool held_ = false;
};

using Frames = QHash<QString, std::shared_ptr<FrameSlot>>;

void DropCameraOff(const Frames& peer, const QSet<QString>& cameraOff);

struct CallFrames {
    Frames peer;
    Frames own;
};

}  
