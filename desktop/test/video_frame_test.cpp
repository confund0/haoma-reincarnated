
#include <QtTest/QtTest>

#include <QByteArray>
#include <QColor>
#include <QImage>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "src/core/store_calls.h"
#include "src/core/video_frame.h"

namespace {

namespace video = haoma::desktop::video;

struct Yuv {
    std::uint8_t y;
    std::uint8_t u;
    std::uint8_t v;
};

constexpr Yuv kRed{.y = 81, .u = 90, .v = 240};
constexpr Yuv kWhite{.y = 235, .u = 128, .v = 128};
constexpr Yuv kGreen{.y = 145, .u = 54, .v = 34};
constexpr Yuv kGrey{.y = 126, .u = 128, .v = 128};
constexpr QRgb kRedRgb = 0xFFFF0000;
constexpr QRgb kWhiteRgb = 0xFFFFFEFF;
constexpr QRgb kGreenRgb = 0xFF01FF02;
constexpr QRgb kGreyRgb = 0xFF818081;

constexpr int kHalfWidth = video::kWidth / 2;
constexpr int kHalfHeight = video::kHeight / 2;
constexpr int kLastColumn = video::kWidth - 1;
constexpr int kLastRow = video::kHeight - 1;
constexpr std::size_t kChunk = 1000;
constexpr std::size_t kSomeBytes = 100;
constexpr std::uint8_t kPtsByte = 7;

struct Areas {
    Yuv topLeft;
    Yuv topRight;
    Yuv bottom;
};

struct Spot {
    int row;
    int column;
};

const Yuv& AreaOf(const Areas& areas, Spot spot) {
    if (spot.row >= kHalfHeight) {
        return areas.bottom;
    }
    return spot.column < kHalfWidth ? areas.topLeft : areas.topRight;
}

std::vector<std::uint8_t> Picture(const Areas& areas) {
    std::vector<std::uint8_t> bytes(video::kFrameBytes);
    const std::size_t lumaSize = std::size_t{video::kWidth} * video::kHeight;
    const std::size_t chromaSize = lumaSize / 4;
    for (int row = 0; row < video::kHeight; ++row) {
        for (int column = 0; column < video::kWidth; ++column) {
            bytes[(static_cast<std::size_t>(row) * video::kWidth) + static_cast<std::size_t>(column)] =
                AreaOf(areas, {.row = row, .column = column}).y;
        }
    }
    for (int row = 0; row < kHalfHeight; ++row) {
        for (int column = 0; column < kHalfWidth; ++column) {
            const Yuv& area = AreaOf(areas, {.row = row * 2, .column = column * 2});
            const std::size_t at = (static_cast<std::size_t>(row) * kHalfWidth) + static_cast<std::size_t>(column);
            bytes[lumaSize + at] = area.u;
            bytes[lumaSize + chromaSize + at] = area.v;
        }
    }
    return bytes;
}

std::vector<std::uint8_t> Flat(const Yuv& colour) { return Picture({colour, colour, colour}); }

QByteArray Wire(const std::vector<std::uint8_t>& picture) {
    QByteArray bytes(static_cast<qsizetype>(video::kHeaderBytes), '\0');
    bytes[static_cast<qsizetype>(video::kHeaderBytes) - 1] = static_cast<char>(kPtsByte);
    bytes.append(reinterpret_cast<const char*>(picture.data()), static_cast<qsizetype>(picture.size()));
    return bytes;
}

class Feed {
   public:
    explicit Feed(QByteArray bytes, std::optional<std::size_t> failAt = std::nullopt)
        : bytes_(std::move(bytes)), failAt_(failAt) {}

    std::ptrdiff_t operator()(std::span<std::uint8_t> into) {
        if (failAt_.has_value() && sent_ >= failAt_.value_or(0)) {
            return -1;
        }
        const std::size_t left = static_cast<std::size_t>(bytes_.size()) - sent_;
        const std::size_t count = std::min({into.size(), left, kChunk});
        const std::span<const char> all(bytes_.constData(), static_cast<std::size_t>(bytes_.size()));
        std::memcpy(into.data(), all.subspan(sent_, count).data(), count);
        sent_ += count;
        return static_cast<std::ptrdiff_t>(count);
    }

   private:
    QByteArray bytes_;
    std::optional<std::size_t> failAt_;
    std::size_t sent_ = 0;
};

QImage ImageOf(const Yuv& colour) { return video::ToImage(Flat(colour)); }

constexpr std::int64_t kMs = 1'000'000;
constexpr std::int64_t kSecond = 1000 * kMs;
constexpr std::int64_t kNow = 3600 * kSecond;
constexpr std::int64_t k10Ms = 10 * kMs;
constexpr std::int64_t k40Ms = 40 * kMs;
constexpr std::int64_t k50Ms = 50 * kMs;
constexpr std::int64_t k60Ms = 60 * kMs;
constexpr std::int64_t k100Ms = 100 * kMs;
constexpr std::int64_t k150Ms = 150 * kMs;
constexpr std::int64_t k200Ms = 200 * kMs;
constexpr std::int64_t k220Ms = 220 * kMs;
constexpr std::int64_t k230Ms = 230 * kMs;
constexpr std::int64_t k240Ms = 240 * kMs;
constexpr std::int64_t k250Ms = 250 * kMs;
constexpr std::int64_t k300Ms = 300 * kMs;
constexpr std::int64_t k800Ms = 800 * kMs;
constexpr std::int64_t k10S = 10 * kSecond;
constexpr std::int64_t k20S = 20 * kSecond;
constexpr std::size_t kSmallRing = 2;
constexpr std::int64_t kRestartPts = kSecond;
constexpr QRgb kNone = 0;

QRgb PixelOf(const std::optional<QImage>& picked) {
    const QImage image = picked.value_or(QImage());
    return image.isNull() ? kNone : image.pixel(0, 0);
}

haoma::desktop::ClockSample SampleAt(std::int64_t target) {
    return {.localNs = kNow - (k10Ms), .senderPtsNs = target - (k10Ms), .receivedNs = kNow};
}

}  

class VideoFrameTest : public QObject {
    Q_OBJECT

   private slots:
    void ReadFrameWhole();
    void ReadFrameTwoBackToBack();
    void ReadFrameClosedAtABoundary();
    void ReadFrameShortInsideAFrame();
    void ReadFrameFailedRead();
    void ToImageFlatColours();
    void ToImagePlanesAndHalves();
    void SlotGivesTheNewestOnce();
    void PtsOfReadsBigEndian();
    void PickGivesTheLargestPtsAtOrBelowTheTarget();
    void FullRingDropsTheOldest();
    void PtsGoingBackDropsTheRing();
    void NullImageEndsTheRing();
    void SyncWithoutAFreshSampleGivesTheNewest();
    void SyncAgesByTheReceiveTime();
    void SyncTakesAFutureLocalTime();
    void SyncResetForgetsTheTarget();
    void DropCameraOffEndsTheirRings();
    void SyncSaturatesAHostilePts();
    void SyncPicksByTheVoicesClock();
    void SyncSnapsWhenThePicturesRunAhead();
    void SyncHoldsASmallRewind();
    void SyncTakesALargeStepBackAsARestart();
    void SyncPassOverSkipsThePicturesSoFar();
};

void VideoFrameTest::ReadFrameWhole() {
    const QByteArray wire = Wire(Flat(kRed));
    Feed feed(wire);
    std::vector<std::uint8_t> buffer(video::kWireBytes);
    QCOMPARE(video::ReadFrame(std::ref(feed), buffer), video::ReadEnd::Frame);
    QVERIFY(std::memcmp(buffer.data(), wire.constData(), video::kWireBytes) == 0);
}

void VideoFrameTest::ReadFrameTwoBackToBack() {
    const QByteArray second = Wire(Flat(kGreen));
    Feed feed(Wire(Flat(kRed)) + second);
    std::vector<std::uint8_t> buffer(video::kWireBytes);
    QCOMPARE(video::ReadFrame(std::ref(feed), buffer), video::ReadEnd::Frame);
    QCOMPARE(video::ReadFrame(std::ref(feed), buffer), video::ReadEnd::Frame);
    QVERIFY(std::memcmp(buffer.data(), second.constData(), video::kWireBytes) == 0);
    QCOMPARE(video::ReadFrame(std::ref(feed), buffer), video::ReadEnd::Closed);
}

void VideoFrameTest::ReadFrameClosedAtABoundary() {
    Feed feed{QByteArray()};
    std::vector<std::uint8_t> buffer(video::kWireBytes);
    QCOMPARE(video::ReadFrame(std::ref(feed), buffer), video::ReadEnd::Closed);
}

void VideoFrameTest::ReadFrameShortInsideAFrame() {
    Feed header(Wire(Flat(kRed)).first(static_cast<qsizetype>(video::kHeaderBytes)));
    std::vector<std::uint8_t> buffer(video::kWireBytes);
    QCOMPARE(video::ReadFrame(std::ref(header), buffer), video::ReadEnd::Short);
    Feed some(Wire(Flat(kRed)).first(static_cast<qsizetype>(kSomeBytes)));
    QCOMPARE(video::ReadFrame(std::ref(some), buffer), video::ReadEnd::Short);
}

void VideoFrameTest::ReadFrameFailedRead() {
    Feed feed(Wire(Flat(kRed)), kChunk);
    std::vector<std::uint8_t> buffer(video::kWireBytes);
    QCOMPARE(video::ReadFrame(std::ref(feed), buffer), video::ReadEnd::Failed);
}

void VideoFrameTest::ToImageFlatColours() {
    const QImage red = ImageOf(kRed);
    QCOMPARE(red.size(), QSize(video::kWidth, video::kHeight));
    QCOMPARE(red.format(), QImage::Format_RGB32);
    QCOMPARE(red.pixel(0, 0), kRedRgb);
    QCOMPARE(ImageOf(kWhite).pixel(kLastColumn, kLastRow), kWhiteRgb);
    QCOMPARE(ImageOf(kGreen).pixel(kHalfWidth, kHalfHeight), kGreenRgb);
    QCOMPARE(ImageOf(kGrey).pixel(1, 1), kGreyRgb);
}

void VideoFrameTest::ToImagePlanesAndHalves() {
    const QImage image = video::ToImage(Picture({.topLeft = kRed, .topRight = kGreen, .bottom = kGrey}));
    QCOMPARE(image.pixel(0, 0), kRedRgb);
    QCOMPARE(image.pixel(kHalfWidth - 1, kHalfHeight - 1), kRedRgb);
    QCOMPARE(image.pixel(kHalfWidth, 0), kGreenRgb);
    QCOMPARE(image.pixel(kLastColumn, kHalfHeight - 1), kGreenRgb);
    QCOMPARE(image.pixel(0, kHalfHeight), kGreyRgb);
    QCOMPARE(image.pixel(kLastColumn, kLastRow), kGreyRgb);
}

void VideoFrameTest::SlotGivesTheNewestOnce() {
    video::FrameSlot slot;
    std::uint64_t seen = 0;
    QVERIFY(!slot.TakeNewer(seen).has_value());
    slot.Put(ImageOf(kRed), kMs);
    QCOMPARE(slot.TakeNewer(seen).value_or(QImage()).pixel(0, 0), kRedRgb);
    QVERIFY(!slot.TakeNewer(seen).has_value());
    slot.Put(ImageOf(kGreen), 2 * kMs);
    slot.Put(ImageOf(kGrey), 3 * kMs);
    QCOMPARE(slot.TakeNewer(seen).value_or(QImage()).pixel(0, 0), kGreyRgb);
    QVERIFY(!slot.TakeNewer(seen).has_value());
    seen = 0;
    QCOMPARE(slot.TakeNewer(seen).value_or(QImage()).pixel(0, 0), kGreyRgb);
}

void VideoFrameTest::PtsOfReadsBigEndian() {
    const std::vector<std::uint8_t> header{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    QCOMPARE(video::PtsOf(header), std::int64_t{0x0102030405060708});
    const QByteArray wire = Wire(Flat(kRed));
    QCOMPARE(video::PtsOf(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(wire.constData()),
                                                        video::kWireBytes)),
             std::int64_t{kPtsByte});
}

void VideoFrameTest::PickGivesTheLargestPtsAtOrBelowTheTarget() {
    video::FrameSlot slot(video::kRingFrames);
    std::uint64_t seen = 0;
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    slot.Put(ImageOf(kGrey), k300Ms);
    QCOMPARE(slot.NewestPts().value_or(0), k300Ms);
    QCOMPARE(PixelOf(slot.Pick(k50Ms, seen)), kNone);
    QCOMPARE(PixelOf(slot.Pick(k250Ms, seen)), kGreenRgb);
    QCOMPARE(PixelOf(slot.Pick(k250Ms, seen)), kNone);
    QCOMPARE(PixelOf(slot.Pick(k150Ms, seen)), kNone);
    QCOMPARE(PixelOf(slot.Pick(k300Ms, seen)), kGreyRgb);
}

void VideoFrameTest::FullRingDropsTheOldest() {
    video::FrameSlot slot(kSmallRing);
    std::uint64_t seen = 0;
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    slot.Put(ImageOf(kGrey), k300Ms);
    QCOMPARE(PixelOf(slot.Pick(k150Ms, seen)), kNone);
    QCOMPARE(PixelOf(slot.Pick(k250Ms, seen)), kGreenRgb);
}

void VideoFrameTest::PtsGoingBackDropsTheRing() {
    video::FrameSlot slot(video::kRingFrames);
    std::uint64_t seen = 0;
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    slot.Put(ImageOf(kGrey), k50Ms);
    QCOMPARE(slot.NewestPts().value_or(0), k50Ms);
    QCOMPARE(PixelOf(slot.Pick(std::numeric_limits<std::int64_t>::max(), seen)), kGreyRgb);
    QCOMPARE(PixelOf(slot.Pick(std::numeric_limits<std::int64_t>::max(), seen)), kNone);
}

void VideoFrameTest::NullImageEndsTheRing() {
    video::FrameSlot slot(video::kRingFrames);
    std::uint64_t seen = 0;
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(QImage(), 0);
    QVERIFY(!slot.NewestPts().has_value());
    const std::optional<QImage> picked = slot.Pick(std::numeric_limits<std::int64_t>::min(), seen);
    QVERIFY(picked.has_value());
    QVERIFY(picked.value_or(ImageOf(kRed)).isNull());
}

void VideoFrameTest::SyncWithoutAFreshSampleGivesTheNewest() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    QCOMPARE(PixelOf(sync.Next(slot, nullptr, kNow)), kGreenRgb);
    QVERIFY(sync.Syncing());
    slot.Put(ImageOf(kGrey), k300Ms);
    haoma::desktop::ClockSample stale = SampleAt(k150Ms);
    stale.receivedNs = kNow - video::Sync::kStaleNs - kMs;
    QCOMPARE(PixelOf(sync.Next(slot, &stale, kNow)), kGreyRgb);
    QVERIFY(sync.Syncing());
}

void VideoFrameTest::SyncAgesByTheReceiveTime() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k20S);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample old{
        .localNs = kNow - (k10S), .senderPtsNs = k100Ms, .receivedNs = kNow};
    QCOMPARE(PixelOf(sync.Next(slot, &old, kNow)), kGreenRgb);
    QVERIFY(!sync.Syncing());
}

void VideoFrameTest::SyncTakesAFutureLocalTime() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample ahead{
        .localNs = kNow + (k40Ms), .senderPtsNs = k230Ms, .receivedNs = kNow};
    QCOMPARE(PixelOf(sync.Next(slot, &ahead, kNow)), kRedRgb);
    QVERIFY(!sync.Syncing());
}

void VideoFrameTest::SyncResetForgetsTheTarget() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample later = SampleAt(k250Ms);
    QCOMPARE(PixelOf(sync.Next(slot, &later, kNow)), kGreenRgb);
    sync.Reset(QStringLiteral("abcd"));
    QVERIFY(sync.Syncing());
    const haoma::desktop::ClockSample earlier = SampleAt(k150Ms);
    QCOMPARE(PixelOf(sync.Next(slot, &earlier, kNow)), kRedRgb);
}

void VideoFrameTest::SyncSaturatesAHostilePts() {
    constexpr std::int64_t kTop = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t kBottom = std::numeric_limits<std::int64_t>::min();
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), kBottom + 1);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample top{.localNs = kNow - kSecond, .senderPtsNs = kTop, .receivedNs = kNow};
    QCOMPARE(PixelOf(sync.Next(slot, &top, kNow)), kRedRgb);
    slot.Put(ImageOf(kGreen), kTop);
    const haoma::desktop::ClockSample bottom{.localNs = kNow + kSecond, .senderPtsNs = kBottom, .receivedNs = kNow};
    QCOMPARE(PixelOf(sync.Next(slot, &bottom, kNow)), kGreenRgb);
}

void VideoFrameTest::DropCameraOffEndsTheirRings() {
    video::Frames peer;
    auto off = std::make_shared<video::FrameSlot>(video::kRingFrames);
    auto on = std::make_shared<video::FrameSlot>(video::kRingFrames);
    peer.insert(QStringLiteral("k-off"), off);
    peer.insert(QStringLiteral("k-on"), on);
    off->Put(ImageOf(kRed), k100Ms);
    on->Put(ImageOf(kGreen), k100Ms);
    video::DropCameraOff(peer, {QStringLiteral("k-off"), QStringLiteral("k-gone")});
    QVERIFY(!off->NewestPts().has_value());
    std::uint64_t seen = 0;
    QVERIFY(off->Pick(std::numeric_limits<std::int64_t>::max(), seen).value_or(ImageOf(kRed)).isNull());
    QCOMPARE(on->NewestPts().value_or(0), k100Ms);
}

void VideoFrameTest::SyncPicksByTheVoicesClock() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    slot.Put(ImageOf(kGrey), k300Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample sample = SampleAt(k150Ms);
    QCOMPARE(PixelOf(sync.Next(slot, &sample, kNow)), kRedRgb);
    QVERIFY(!sync.Syncing());
    QCOMPARE(PixelOf(sync.Next(slot, &sample, kNow + (k60Ms))), kGreenRgb);
}

void VideoFrameTest::SyncSnapsWhenThePicturesRunAhead() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k800Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample sample = SampleAt(k200Ms);
    QCOMPARE(PixelOf(sync.Next(slot, &sample, kNow)), kGreenRgb);
}

void VideoFrameTest::SyncHoldsASmallRewind() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    slot.Put(ImageOf(kGreen), k200Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample first = SampleAt(k250Ms);
    QCOMPARE(PixelOf(sync.Next(slot, &first, kNow)), kGreenRgb);
    slot.Put(ImageOf(kGrey), k240Ms);
    const haoma::desktop::ClockSample back = SampleAt(k220Ms);
    QCOMPARE(PixelOf(sync.Next(slot, &back, kNow)), kGreyRgb);
}

void VideoFrameTest::SyncTakesALargeStepBackAsARestart() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k10S);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    const haoma::desktop::ClockSample before = SampleAt((k10S) + (k100Ms));
    QCOMPARE(PixelOf(sync.Next(slot, &before, kNow)), kRedRgb);
    slot.Put(ImageOf(kGreen), kRestartPts);
    slot.Put(ImageOf(kGrey), kRestartPts + (k200Ms));
    const haoma::desktop::ClockSample after = SampleAt(kRestartPts + (k50Ms));
    QCOMPARE(PixelOf(sync.Next(slot, &after, kNow)), kGreenRgb);
}

void VideoFrameTest::SyncPassOverSkipsThePicturesSoFar() {
    video::FrameSlot slot(video::kRingFrames);
    slot.Put(ImageOf(kRed), k100Ms);
    video::Sync sync;
    sync.Reset(QStringLiteral("abcd"));
    sync.PassOver(slot);
    QCOMPARE(PixelOf(sync.Next(slot, nullptr, kNow)), kNone);
    slot.Put(ImageOf(kGreen), k200Ms);
    QCOMPARE(PixelOf(sync.Next(slot, nullptr, kNow)), kGreenRgb);
}

QTEST_GUILESS_MAIN(VideoFrameTest)
#include "video_frame_test.moc"
