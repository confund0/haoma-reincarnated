
#include <QtTest/QtTest>

#include <QImage>
#include <QString>

#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "src/app/video_reader.h"
#include "src/core/video_frame.h"

namespace {

namespace video = haoma::desktop::video;

constexpr std::chrono::milliseconds kWithin{2000};
constexpr std::chrono::milliseconds kPoll{5};
constexpr std::uint8_t kWhiteY = 235;
constexpr std::uint8_t kBlackY = 16;
constexpr std::uint8_t kCentre = 128;
constexpr QRgb kWhiteRgb = 0xFFFFFEFF;
constexpr QRgb kBlackRgb = 0xFF010001;

QString CallId() { return QStringLiteral("call-video-reader"); }

constexpr std::uint64_t kFirstPts = 5'000'000;
constexpr std::uint64_t kSecondPts = 9'000'000;
constexpr std::int64_t kBetween = 6'000'000;
constexpr int kByteBits = 8;
constexpr std::uint64_t kByteMask = 0xFF;

std::vector<std::uint8_t> Frame(std::uint8_t luma) {
    std::vector<std::uint8_t> bytes(video::kWireBytes, kCentre);
    const std::size_t lumaSize = std::size_t{video::kWidth} * video::kHeight;
    std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(video::kHeaderBytes), lumaSize, luma);
    return bytes;
}

std::vector<std::uint8_t> WithPts(std::vector<std::uint8_t> frame, std::uint64_t pts) {
    for (std::size_t at = 0; at < video::kHeaderBytes; ++at) {
        frame[video::kHeaderBytes - 1 - at] = static_cast<std::uint8_t>((pts >> (kByteBits * at)) & kByteMask);
    }
    return frame;
}

bool WriteAll(int fd, const std::vector<std::uint8_t>& bytes) {
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        const ssize_t count = ::write(fd, &bytes.at(sent), bytes.size() - sent);
        if (count <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(count);
    }
    return true;
}

QRgb NewestPixel(video::FrameSlot& slot, std::uint64_t& seen) {
    const auto until = std::chrono::steady_clock::now() + kWithin;
    while (std::chrono::steady_clock::now() < until) {
        if (const std::optional<QImage> image = slot.TakeNewer(seen)) {
            return image.value_or(QImage()).pixel(0, 0);
        }
        std::this_thread::sleep_for(kPoll);
    }
    return 0;
}

}  

class VideoReaderTest : public QObject {
    Q_OBJECT

   private slots:
    void FramesReachTheSlot();
    void FramesKeepTheirPts();
    void StopEndsABlockedRead();
    void HelperEndThenStop();
};

void VideoReaderTest::FramesReachTheSlot() {
    std::array<int, 2> pair{};
    QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair.data()), 0);
    auto slot = std::make_shared<video::FrameSlot>();
    std::unique_ptr<haoma::desktop::VideoReader> reader =
        haoma::desktop::ReadSocket(CallId(), pair[0], haoma::desktop::VideoSide::Peer, slot);
    std::uint64_t seen = 0;
    QVERIFY(WriteAll(pair[1], Frame(kWhiteY)));
    QCOMPARE(NewestPixel(*slot, seen), kWhiteRgb);
    QVERIFY(WriteAll(pair[1], Frame(kBlackY)));
    QCOMPARE(NewestPixel(*slot, seen), kBlackRgb);
    reader.reset();
    ::close(pair[1]);
}

void VideoReaderTest::FramesKeepTheirPts() {
    std::array<int, 2> pair{};
    QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair.data()), 0);
    auto slot = std::make_shared<video::FrameSlot>(video::kRingFrames);
    std::unique_ptr<haoma::desktop::VideoReader> reader =
        haoma::desktop::ReadSocket(CallId(), pair[0], haoma::desktop::VideoSide::Peer, slot);
    QVERIFY(WriteAll(pair[1], WithPts(Frame(kWhiteY), kFirstPts)));
    QVERIFY(WriteAll(pair[1], WithPts(Frame(kBlackY), kSecondPts)));
    const auto until = std::chrono::steady_clock::now() + kWithin;
    while (slot->NewestPts().value_or(0) != static_cast<std::int64_t>(kSecondPts) &&
           std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(kPoll);
    }
    QCOMPARE(slot->NewestPts().value_or(0), static_cast<std::int64_t>(kSecondPts));
    std::uint64_t seen = 0;
    QCOMPARE(slot->Pick(kBetween, seen).value_or(QImage()).pixel(0, 0), kWhiteRgb);
    reader.reset();
    ::close(pair[1]);
}

void VideoReaderTest::StopEndsABlockedRead() {
    std::array<int, 2> pair{};
    QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair.data()), 0);
    auto slot = std::make_shared<video::FrameSlot>();
    std::unique_ptr<haoma::desktop::VideoReader> reader =
        haoma::desktop::ReadSocket(CallId(), pair[0], haoma::desktop::VideoSide::Own, slot);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^video reader own call \\S+ stopped$")));
    std::vector<std::uint8_t> half = Frame(kWhiteY);
    half.resize(video::kWireBytes / 2);
    QVERIFY(WriteAll(pair[1], half));
    std::this_thread::sleep_for(kPoll);
    const auto before = std::chrono::steady_clock::now();
    reader.reset();
    QVERIFY(std::chrono::steady_clock::now() - before < kWithin);
    std::uint64_t seen = 0;
    QVERIFY(!slot->TakeNewer(seen).has_value());
    ::close(pair[1]);
}

void VideoReaderTest::HelperEndThenStop() {
    std::array<int, 2> pair{};
    QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair.data()), 0);
    auto slot = std::make_shared<video::FrameSlot>();
    std::unique_ptr<haoma::desktop::VideoReader> reader =
        haoma::desktop::ReadSocket(CallId(), pair[0], haoma::desktop::VideoSide::Peer, slot);
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("^video reader peer call \\S+ : the helper ended the stream$")));
    std::uint64_t seen = 0;
    QVERIFY(WriteAll(pair[1], Frame(kWhiteY)));
    QCOMPARE(NewestPixel(*slot, seen), kWhiteRgb);
    ::close(pair[1]);
    QVERIFY(QTest::qWaitFor(
        [&slot, &seen] { return slot->TakeNewer(seen).value_or(QImage(1, 1, QImage::Format_RGB32)).isNull(); },
        static_cast<int>(kWithin.count())));
    const auto before = std::chrono::steady_clock::now();
    reader.reset();
    QVERIFY(std::chrono::steady_clock::now() - before < kWithin);
}

QTEST_GUILESS_MAIN(VideoReaderTest)
#include "video_reader_test.moc"
