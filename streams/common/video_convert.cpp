#include "video_convert.h"

#include <cstddef>

namespace haoma::streams {

namespace {

template <typename Fetch>
int BilinearSample(Fetch fetch, int min_x, int max_x, int min_y, int max_y, double x, double y) {
  if (x < min_x) x = min_x;
  if (y < min_y) y = min_y;
  if (x > max_x) x = max_x;
  if (y > max_y) y = max_y;
  int x0 = (int)x;
  int y0 = (int)y;
  int x1 = x0 < max_x ? x0 + 1 : x0;
  int y1 = y0 < max_y ? y0 + 1 : y0;
  double fx = x - x0;
  double fy = y - y0;
  double v00 = fetch(x0, y0);
  double v10 = fetch(x1, y0);
  double v01 = fetch(x0, y1);
  double v11 = fetch(x1, y1);
  double top = v00 + (v10 - v00) * fx;
  double bot = v01 + (v11 - v01) * fx;
  double v = top + (bot - top) * fy;
  int r = (int)(v + 0.5);
  if (r < 0) r = 0;
  if (r > 255) r = 255;
  return r;
}

uint8_t GetY(const SourceFrame& s, int x, int y) {
  if (s.format == PixelFormat::YUY2) {
    return s.planes[0][(size_t)y * s.strides[0] + (x / 2) * 4 + (x % 2) * 2];
  }
  return s.planes[0][(size_t)y * s.strides[0] + x];
}

uint8_t GetU(const SourceFrame& s, int cx, int cy) {
  switch (s.format) {
    case PixelFormat::I420:
      return s.planes[1][(size_t)cy * s.strides[1] + cx];
    case PixelFormat::NV12:
      return s.planes[1][(size_t)cy * s.strides[1] + cx * 2];
    case PixelFormat::YUY2:
      return s.planes[0][(size_t)cy * s.strides[0] + cx * 4 + 1];
    default:
      return 0;  
  }
}

uint8_t GetV(const SourceFrame& s, int cx, int cy) {
  switch (s.format) {
    case PixelFormat::I420:
      return s.planes[2][(size_t)cy * s.strides[2] + cx];
    case PixelFormat::NV12:
      return s.planes[1][(size_t)cy * s.strides[1] + cx * 2 + 1];
    case PixelFormat::YUY2:
      return s.planes[0][(size_t)cy * s.strides[0] + cx * 4 + 3];
    default:
      return 0;  
  }
}

bool ValidPlanes(const SourceFrame& src) {
  switch (src.format) {
    case PixelFormat::I420:
      if (!src.planes[0] || !src.planes[1] || !src.planes[2]) return false;
      return src.strides[0] >= src.width &&
             src.strides[1] >= src.width / 2 &&
             src.strides[2] >= src.width / 2;
    case PixelFormat::NV12:
      if (!src.planes[0] || !src.planes[1]) return false;
      return src.strides[0] >= src.width && src.strides[1] >= src.width;
    case PixelFormat::YUY2:
      if (!src.planes[0]) return false;
      return src.strides[0] >= src.width * 2;
    case PixelFormat::RGB:
    case PixelFormat::BGR:
      if (!src.planes[0]) return false;
      return src.strides[0] >= src.width * 3;
    case PixelFormat::RGBx:
    case PixelFormat::BGRx:
      if (!src.planes[0]) return false;
      return src.strides[0] >= src.width * 4;
  }
  return false;
}

bool IsRgbFormat(PixelFormat f) {
  return f == PixelFormat::RGB || f == PixelFormat::BGR ||
         f == PixelFormat::RGBx || f == PixelFormat::BGRx;
}

int BytesPerRgbPixel(PixelFormat f) {
  return (f == PixelFormat::RGB || f == PixelFormat::BGR) ? 3 : 4;
}

uint8_t GetR(const SourceFrame& s, int x, int y) {
  int bpp = BytesPerRgbPixel(s.format);
  int off = (s.format == PixelFormat::BGR || s.format == PixelFormat::BGRx) ? 2 : 0;
  return s.planes[0][(size_t)y * s.strides[0] + (size_t)x * bpp + off];
}

uint8_t GetG(const SourceFrame& s, int x, int y) {
  int bpp = BytesPerRgbPixel(s.format);
  return s.planes[0][(size_t)y * s.strides[0] + (size_t)x * bpp + 1];
}

uint8_t GetB(const SourceFrame& s, int x, int y) {
  int bpp = BytesPerRgbPixel(s.format);
  int off = (s.format == PixelFormat::RGB || s.format == PixelFormat::RGBx) ? 2 : 0;
  return s.planes[0][(size_t)y * s.strides[0] + (size_t)x * bpp + off];
}

struct YuvSample { int y, u, v; };

int ClampByte(int v) {
  if (v < 0) return 0;
  if (v > 255) return 255;
  return v;
}

YuvSample RgbToYuv(int r, int g, int b) {
  YuvSample out;
  out.y = ClampByte(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
  out.u = ClampByte(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
  out.v = ClampByte(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
  return out;
}

}  

bool ConvertToI420(const SourceFrame& src, int out_w, int out_h, uint8_t* dst) {
  if (!dst) return false;
  if (src.width <= 0 || src.height <= 0 || out_w <= 0 || out_h <= 0) return false;
  if ((src.width % 2) || (src.height % 2) || (out_w % 2) || (out_h % 2)) return false;
  if (!ValidPlanes(src)) return false;

  int crop_w, crop_h;
  int cand_w = (int)((int64_t)src.height * out_w / out_h);
  if (cand_w <= src.width) {
    crop_h = src.height;
    crop_w = cand_w;
  } else {
    crop_w = src.width;
    crop_h = (int)((int64_t)src.width * out_h / out_w);
  }
  crop_w &= ~1;
  crop_h &= ~1;
  if (crop_w <= 0 || crop_h <= 0) return false;

  int offset_x = ((src.width - crop_w) / 2) & ~1;
  int offset_y = ((src.height - crop_h) / 2) & ~1;

  uint8_t* dst_y = dst;
  uint8_t* dst_u = dst_y + (size_t)out_w * out_h;
  uint8_t* dst_v = dst_u + (size_t)(out_w / 2) * (out_h / 2);

  double x_ratio = (double)crop_w / out_w;
  double y_ratio = (double)crop_h / out_h;
  int min_x = offset_x;
  int max_x = offset_x + crop_w - 1;
  int min_y = offset_y;
  int max_y = offset_y + crop_h - 1;

  if (IsRgbFormat(src.format)) {
    int out_cw = out_w / 2;
    int out_ch = out_h / 2;

    for (int oy = 0; oy < out_h; oy++) {
      double sy = offset_y + (oy + 0.5) * y_ratio - 0.5;
      for (int ox = 0; ox < out_w; ox++) {
        double sx = offset_x + (ox + 0.5) * x_ratio - 0.5;
        int r = BilinearSample([&](int x, int y) { return GetR(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
        int g = BilinearSample([&](int x, int y) { return GetG(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
        int b = BilinearSample([&](int x, int y) { return GetB(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
        dst_y[(size_t)oy * out_w + ox] = (uint8_t)RgbToYuv(r, g, b).y;
      }
    }

    for (int oy = 0; oy < out_ch; oy++) {
      double full_oy = 2.0 * oy + 1.0;
      double sy = offset_y + full_oy * y_ratio - 0.5;
      for (int ox = 0; ox < out_cw; ox++) {
        double full_ox = 2.0 * ox + 1.0;
        double sx = offset_x + full_ox * x_ratio - 0.5;
        int r = BilinearSample([&](int x, int y) { return GetR(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
        int g = BilinearSample([&](int x, int y) { return GetG(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
        int b = BilinearSample([&](int x, int y) { return GetB(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
        YuvSample yuv = RgbToYuv(r, g, b);
        dst_u[(size_t)oy * out_cw + ox] = (uint8_t)yuv.u;
        dst_v[(size_t)oy * out_cw + ox] = (uint8_t)yuv.v;
      }
    }
    return true;
  }

  for (int oy = 0; oy < out_h; oy++) {
    double sy = offset_y + (oy + 0.5) * y_ratio - 0.5;
    for (int ox = 0; ox < out_w; ox++) {
      double sx = offset_x + (ox + 0.5) * x_ratio - 0.5;
      int v = BilinearSample(
          [&](int x, int y) { return GetY(src, x, y); }, min_x, max_x, min_y, max_y, sx, sy);
      dst_y[(size_t)oy * out_w + ox] = (uint8_t)v;
    }
  }

  int crop_cw, crop_ch, coff_x, coff_y;
  crop_cw = crop_w / 2;
  coff_x = offset_x / 2;
  if (src.format == PixelFormat::YUY2) {
    crop_ch = crop_h;
    coff_y = offset_y;
  } else {
    crop_ch = crop_h / 2;
    coff_y = offset_y / 2;
  }

  int out_cw = out_w / 2;
  int out_ch = out_h / 2;
  double cx_ratio = (double)crop_cw / out_cw;
  double cy_ratio = (double)crop_ch / out_ch;
  int min_cx = coff_x;
  int max_cx = coff_x + crop_cw - 1;
  int min_cy = coff_y;
  int max_cy = coff_y + crop_ch - 1;
  for (int oy = 0; oy < out_ch; oy++) {
    double sy = coff_y + (oy + 0.5) * cy_ratio - 0.5;
    for (int ox = 0; ox < out_cw; ox++) {
      double sx = coff_x + (ox + 0.5) * cx_ratio - 0.5;
      int u = BilinearSample(
          [&](int x, int y) { return GetU(src, x, y); }, min_cx, max_cx, min_cy, max_cy, sx, sy);
      int w = BilinearSample(
          [&](int x, int y) { return GetV(src, x, y); }, min_cx, max_cx, min_cy, max_cy, sx, sy);
      dst_u[(size_t)oy * out_cw + ox] = (uint8_t)u;
      dst_v[(size_t)oy * out_cw + ox] = (uint8_t)w;
    }
  }

  return true;
}

}  
