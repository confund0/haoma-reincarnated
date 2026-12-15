
#include "src/app/video_reader.h"

namespace haoma::desktop {

std::unique_ptr<VideoReader> VideoReader::Start(const QString&  , const QString&  ,
                                                VideoSide  , std::shared_ptr<video::FrameSlot>  ) {
    return nullptr;
}

}  
