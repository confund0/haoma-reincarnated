
#include "src/core/video_frame.h"

#include <QLoggingCategory>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "src/core/store_calls.h"

namespace haoma::desktop::video {

namespace {

Q_LOGGING_CATEGORY(lcSync, "haoma.video.sync")

constexpr int kByteBits = 8;
constexpr std::uint64_t kNsPerMs = 1'000'000;

std::int64_t SaturatedAdd(std::int64_t a, std::int64_t b) {
    if (b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return a + b;
}

std::uint64_t Gap(std::int64_t high, std::int64_t low) {
    return static_cast<std::uint64_t>(high) - static_cast<std::uint64_t>(low);
}

constexpr float kLumaScale = 1.1643F;
constexpr float kLumaFloor = 0.0625F;
constexpr float kChromaCentre = 0.5F;
constexpr float kRedV = 1.5958F;
constexpr float kGreenU = 0.39173F;
constexpr float kGreenV = 0.81290F;
constexpr float kBlueU = 2.017F;
constexpr float kFull = 255.0F;
constexpr int kTop = 255;

int Channel(float value) { return std::clamp(static_cast<int>(std::lround(value * kFull)), 0, kTop); }

}  

ReadEnd ReadFrame(const ReadFn& read, std::span<std::uint8_t> buffer) {
    std::size_t got = 0;
    while (got < kWireBytes) {
        const std::ptrdiff_t count = read(buffer.subspan(got, kWireBytes - got));
        if (count < 0) {
            return ReadEnd::Failed;
        }
        if (count == 0) {
            return got == 0 ? ReadEnd::Closed : ReadEnd::Short;
        }
        got += static_cast<std::size_t>(count);
    }
    return ReadEnd::Frame;
}

QImage ToImage(std::span<const std::uint8_t> i420) {
    constexpr std::size_t kWide = kWidth;
    constexpr std::size_t kHalf = kWide / 2;
    const std::span<const std::uint8_t> luma = i420.first(kWide * kHeight);
    const std::span<const std::uint8_t> blue = i420.subspan(luma.size(), luma.size() / 4);
    const std::span<const std::uint8_t> red = i420.subspan(luma.size() + blue.size(), blue.size());
    QImage image(kWidth, kHeight, QImage::Format_RGB32);
    for (int row = 0; row < kHeight; ++row) {
        const auto line = std::span<QRgb>(reinterpret_cast<QRgb*>(image.scanLine(row)), kWide);
        const std::size_t top = static_cast<std::size_t>(row) * kWide;
        const std::size_t half = static_cast<std::size_t>(row / 2) * kHalf;
        for (std::size_t col = 0; col < kWide; ++col) {
            const float y = kLumaScale * ((static_cast<float>(luma[top + col]) / kFull) - kLumaFloor);
            const float u = (static_cast<float>(blue[half + (col / 2)]) / kFull) - kChromaCentre;
            const float v = (static_cast<float>(red[half + (col / 2)]) / kFull) - kChromaCentre;
            line[col] = qRgb(Channel(y + (kRedV * v)), Channel(y - (kGreenU * u) - (kGreenV * v)),
                             Channel(y + (kBlueU * u)));
        }
    }
    return image;
}

std::int64_t PtsOf(std::span<const std::uint8_t> frame) {
    std::uint64_t pts = 0;
    for (const std::uint8_t byte : frame.first(kHeaderBytes)) {
        pts = (pts << kByteBits) | byte;
    }
    return static_cast<std::int64_t>(pts);
}

FrameSlot::FrameSlot(std::size_t capacity) : capacity_(std::max<std::size_t>(capacity, 1)) {}

void FrameSlot::Put(QImage image, std::int64_t ptsNs) {
    const std::scoped_lock lock(mutex_);
    const bool ended = image.isNull();
    if (ended || (!ring_.empty() && ptsNs < ring_.back().ptsNs)) {
        ring_.clear();
    }
    if (ring_.size() == capacity_) {
        ring_.pop_front();
    }
    ++sequence_;
    ring_.push_back(Frame{std::move(image), ended ? std::numeric_limits<std::int64_t>::min() : ptsNs, sequence_});
}

std::optional<QImage> FrameSlot::TakeNewer(std::uint64_t& seen) {
    const std::scoped_lock lock(mutex_);
    if (ring_.empty() || ring_.back().sequence == seen) {
        return std::nullopt;
    }
    seen = ring_.back().sequence;
    return ring_.back().image;
}

std::optional<QImage> FrameSlot::Pick(std::int64_t targetNs, std::uint64_t& seen) {
    const std::scoped_lock lock(mutex_);
    const auto best = std::find_if(ring_.crbegin(), ring_.crend(),
                                   [targetNs](const Frame& frame) { return frame.ptsNs <= targetNs; });
    if (best == ring_.crend() || best->sequence <= seen) {
        return std::nullopt;
    }
    seen = best->sequence;
    return best->image;
}

std::optional<std::int64_t> FrameSlot::NewestPts() {
    const std::scoped_lock lock(mutex_);
    if (ring_.empty() || ring_.back().image.isNull()) {
        return std::nullopt;
    }
    return ring_.back().ptsNs;
}

void DropCameraOff(const Frames& peer, const QSet<QString>& cameraOff) {
    for (const QString& callId : cameraOff) {
        if (const std::shared_ptr<FrameSlot> slot = peer.value(callId)) {
            slot->Put(QImage(), 0);
        }
    }
}

void Sync::Reset(const QString& shortId) {
    shortId_ = shortId;
    seen_ = 0;
    lastTargetNs_.reset();
    syncing_ = true;
    snapped_ = false;
    held_ = false;
}

std::optional<QImage> Sync::Next(FrameSlot& slot, const ClockSample* sample, std::int64_t nowNs) {
    if (sample == nullptr || nowNs - sample->receivedNs > kStaleNs) {
        Mark(true, sample == nullptr ? "no sample" : "stale sample");
        return slot.Pick(std::numeric_limits<std::int64_t>::max(), seen_);
    }
    std::int64_t target = SaturatedAdd(sample->senderPtsNs, nowNs - sample->localNs);
    const std::optional<std::int64_t> newest = slot.NewestPts();
    const bool snap = newest.has_value() && newest.value_or(0) > SaturatedAdd(target, kSnapNs);
    if (snap && !snapped_) {
        qCDebug(lcSync).noquote() << "video sync call" << shortId_ << "snapped"
                                  << Gap(newest.value_or(0), target) / kNsPerMs << "ms ahead";
    }
    snapped_ = snap;
    if (snap) {
        target = newest.value_or(0);
    }
    bool held = false;
    if (lastTargetNs_.has_value() && target < lastTargetNs_.value_or(0)) {
        const std::uint64_t back = Gap(lastTargetNs_.value_or(0), target);
        if (back > static_cast<std::uint64_t>(kRestartNs)) {
            qCInfo(lcSync).noquote() << "video sync call" << shortId_ << "sender restart" << back / kNsPerMs << "ms";
        } else {
            held = true;
            target = lastTargetNs_.value_or(0);
        }
        if (held && !held_) {
            qCDebug(lcSync).noquote() << "video sync call" << shortId_ << "rewind held" << back / kNsPerMs << "ms";
        }
    }
    held_ = held;
    lastTargetNs_ = target;
    Mark(false, "sample");
    return slot.Pick(target, seen_);
}

void Sync::PassOver(FrameSlot& slot) {
    seen_ = 0;
    static_cast<void>(slot.TakeNewer(seen_));
}

void Sync::Mark(bool syncing, const char* reason) {
    if (syncing != syncing_) {
        qCInfo(lcSync).noquote() << "video sync call" << shortId_ << (syncing ? "syncing:" : "live:") << reason;
    }
    syncing_ = syncing;
}

}  
