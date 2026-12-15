#include "video_capture_helpers.h"

namespace haoma::streams {

namespace {

int PlaneCount(PixelFormat fmt) {
  switch (fmt) {
    case PixelFormat::I420: return 3;
    case PixelFormat::NV12: return 2;
    default: return 1;
  }
}

int64_t RowBytes(PixelFormat fmt, int width, int p) {
  if (p > 0) return fmt == PixelFormat::I420 ? width / 2 : width;
  switch (fmt) {
    case PixelFormat::YUY2: return (int64_t)width * 2;
    case PixelFormat::RGB:
    case PixelFormat::BGR: return (int64_t)width * 3;
    case PixelFormat::RGBx:
    case PixelFormat::BGRx: return (int64_t)width * 4;
    default: return width;
  }
}

bool Fits(int64_t start, int64_t stride, int64_t rows, int64_t row, uint32_t maxsize) {
  if (stride < row) return false;
  return start + (rows - 1) * stride + row <= (int64_t)maxsize;
}

}  

bool FillSourceFrame(PixelFormat fmt, int width, int height,
                     const PlaneData* blocks, int n, SourceFrame* out) {
  if (!blocks || !out || width <= 0 || height <= 0) return false;
  const int planes = PlaneCount(fmt);
  if (n != 1 && n != planes) return false;

  SourceFrame f{};
  f.format = fmt;
  f.width = width;
  f.height = height;

  if (n == planes) {
    for (int p = 0; p < planes; p++) {
      const PlaneData& b = blocks[p];
      if (!b.data || b.stride < 0) return false;
      const int64_t row = RowBytes(fmt, width, p);
      const int64_t stride = b.stride ? b.stride : row;
      const int64_t rows = p ? height / 2 : height;
      if (!Fits(b.offset, stride, rows, row, b.maxsize)) return false;
      f.planes[p] = b.data + b.offset;
      f.strides[p] = (int)stride;
    }
    *out = f;
    return true;
  }

  const PlaneData& b = blocks[0];
  if (!b.data || b.stride < 0) return false;
  const int64_t row0 = RowBytes(fmt, width, 0);
  const int64_t s0 = b.stride ? b.stride : row0;
  if (!Fits(b.offset, s0, height, row0, b.maxsize)) return false;
  f.planes[0] = b.data + b.offset;
  f.strides[0] = (int)s0;

  int64_t start = (int64_t)b.offset + s0 * height;
  for (int p = 1; p < planes; p++) {
    const int64_t row = RowBytes(fmt, width, p);
    const int64_t stride = fmt == PixelFormat::I420 ? s0 / 2 : s0;
    const int64_t rows = height / 2;
    if (!Fits(start, stride, rows, row, b.maxsize)) return false;
    f.planes[p] = b.data + start;
    f.strides[p] = (int)stride;
    start += stride * rows;
  }
  *out = f;
  return true;
}

FrameGate::FrameGate(int fps)
    : period_ns_(fps > 0 ? 1000000000LL / fps : 0) {}

bool FrameGate::Pass(int64_t now_ns) {
  if (any_ && now_ns < next_ns_ - period_ns_ / 4) return false;
  next_ns_ = any_ ? next_ns_ + period_ns_ : now_ns + period_ns_;
  if (next_ns_ < now_ns) next_ns_ = now_ns + period_ns_;
  any_ = true;
  return true;
}

}  
