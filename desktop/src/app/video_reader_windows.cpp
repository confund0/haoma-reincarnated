
#include "src/app/video_reader.h"

namespace haoma::desktop {

std::unique_ptr<VideoReader> VideoReader::Start(const QString&  , const QString&  ,
                                                std::shared_ptr<video::FrameSlot>  ) {
    return nullptr;
}

}  
