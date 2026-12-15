#pragma once

#include "video_convert.h"

#include <cstdint>

namespace haoma::streams {

struct PlaneData {
  const uint8_t* data;
  uint32_t offset;
  int32_t stride;
  uint32_t maxsize;
};

bool FillSourceFrame(PixelFormat fmt, int width, int height,
                     const PlaneData* blocks, int n, SourceFrame* out);

class FrameGate {
 public:
  explicit FrameGate(int fps);
  bool Pass(int64_t now_ns);

 private:
  int64_t period_ns_;
  int64_t next_ns_ = 0;
  bool any_ = false;
};

}  
