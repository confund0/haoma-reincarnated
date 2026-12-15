#pragma once

#include <cstdint>

namespace haoma::streams {

enum class PixelFormat { I420, NV12, YUY2, RGB, BGR, RGBx, BGRx };

struct SourceFrame {
  PixelFormat format;
  int width;
  int height;
  const uint8_t* planes[3];
  int strides[3];
};

bool ConvertToI420(const SourceFrame& src, int out_w, int out_h, uint8_t* dst);

}  
