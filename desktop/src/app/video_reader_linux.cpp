
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <QLoggingCategory>

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "src/app/video_reader.h"
#include "src/core/contacts.h"

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcVideo, "haoma.video")

const char* SideWord(VideoSide side) { return side == VideoSide::Own ? "own" : "peer"; }

class SocketReader final : public VideoReader {
   public:
    SocketReader(const QString& callId, int fd, VideoSide side, std::shared_ptr<video::FrameSlot> slot)
        : shortId_(contacts::ShortId(callId)), side_(SideWord(side)), fd_(fd) {
        thread_ = std::thread([this, held = std::move(slot)] { Loop(*held); });
    }

    ~SocketReader() override {
        stopping_ = true;
        ::shutdown(fd_, SHUT_RDWR);
        thread_.join();
        ::close(fd_);
        qCInfo(lcVideo).noquote() << "video reader" << side_ << "call" << shortId_ << "stopped";
    }

    SocketReader(const SocketReader&) = delete;
    SocketReader& operator=(const SocketReader&) = delete;
    SocketReader(SocketReader&&) = delete;
    SocketReader& operator=(SocketReader&&) = delete;

   private:
    std::ptrdiff_t Read(std::span<std::uint8_t> into) const {
        for (;;) {
            const ssize_t got = ::read(fd_, into.data(), into.size());
            if (got >= 0 || errno != EINTR) {
                return got;
            }
        }
    }

    void Loop(video::FrameSlot& slot) const {
        std::vector<std::uint8_t> buffer(video::kWireBytes);
        const video::ReadFn read = [this](std::span<std::uint8_t> into) { return Read(into); };
        std::uint64_t frames = 0;
        video::ReadEnd end = video::ReadFrame(read, buffer);
        while (end == video::ReadEnd::Frame) {
            const std::span<const std::uint8_t> frame(buffer);
            slot.Put(video::ToImage(frame.subspan(video::kHeaderBytes)), video::PtsOf(frame));
            ++frames;
            end = video::ReadFrame(read, buffer);
        }
        const int error = errno;
        ::explicit_bzero(buffer.data(), buffer.size());
        qCDebug(lcVideo).noquote() << "video reader" << side_ << "call" << shortId_ << "read" << frames << "frames";
        if (stopping_) {
            return;
        }
        slot.Put(QImage(), 0);
        if (end == video::ReadEnd::Closed) {
            qCInfo(lcVideo).noquote() << "video reader" << side_ << "call" << shortId_
                                      << ": the helper ended the stream";
        } else if (end == video::ReadEnd::Short) {
            qCWarning(lcVideo).noquote() << "video reader" << side_ << "call" << shortId_
                                         << ": the stream ended inside a frame";
        } else {
            qCWarning(lcVideo).noquote() << "video reader" << side_ << "call" << shortId_
                                         << ": read failed:" << std::strerror(error);
        }
    }

    QString shortId_;
    const char* side_;
    int fd_;
    std::atomic<bool> stopping_ = false;
    std::thread thread_;
};

}  

std::unique_ptr<VideoReader> ReadSocket(const QString& callId, int fd, VideoSide side,
                                        std::shared_ptr<video::FrameSlot> slot) {
    return std::make_unique<SocketReader>(callId, fd, side, std::move(slot));
}

std::unique_ptr<VideoReader> VideoReader::Start(const QString& callId, const QString& name, VideoSide side,
                                                std::shared_ptr<video::FrameSlot> slot) {
    const QString shortId = contacts::ShortId(callId);
    const char* word = SideWord(side);
    const QByteArray raw = name.toUtf8();
    sockaddr_un address{};
    if (raw.isEmpty() || static_cast<std::size_t>(raw.size()) + 1 > sizeof(address.sun_path)) {
        qCWarning(lcVideo).noquote() << "video reader" << word << "call" << shortId << ": the socket name is not usable";
        return nullptr;
    }
    address.sun_family = AF_UNIX;
    std::memcpy(std::span(address.sun_path).subspan(1).data(), raw.constData(), static_cast<std::size_t>(raw.size()));
    const auto length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + static_cast<std::size_t>(raw.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        qCWarning(lcVideo).noquote() << "video reader" << word << "call" << shortId << ": no socket:"
                                     << std::strerror(errno);
        return nullptr;
    }
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), length) != 0) {
        qCWarning(lcVideo).noquote() << "video reader" << word << "call" << shortId << ": connect failed:"
                                     << std::strerror(errno);
        qCDebug(lcVideo) << "video reader" << word << "call" << callId << "socket" << name;
        ::close(fd);
        return nullptr;
    }
    qCInfo(lcVideo).noquote() << "video reader" << word << "call" << shortId << "started";
    return ReadSocket(callId, fd, side, std::move(slot));
}

}  
