
#pragma once

#include <QString>

#include <memory>

#include "src/core/video_frame.h"

namespace haoma::desktop {

enum class VideoSide { Peer, Own };

class VideoReader {
   public:
    static std::unique_ptr<VideoReader> Start(const QString& callId, const QString& name, VideoSide side,
                                              std::shared_ptr<video::FrameSlot> slot);

    virtual ~VideoReader() = default;
    VideoReader(const VideoReader&) = delete;
    VideoReader& operator=(const VideoReader&) = delete;
    VideoReader(VideoReader&&) = delete;
    VideoReader& operator=(VideoReader&&) = delete;

   protected:
    VideoReader() = default;
};

std::unique_ptr<VideoReader> ReadSocket(const QString& callId, int fd, VideoSide side,
                                        std::shared_ptr<video::FrameSlot> slot);

}  
