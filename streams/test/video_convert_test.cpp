
#include "../common/video_convert.h"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace haoma::streams;

static int fails = 0;
#define EXPECT(cond, msg) do {                                                  \
  if (!(cond)) { std::fprintf(stderr, "FAIL: %s\n", msg); fails++; }            \
} while (0)

namespace {

constexpr int kOutW = 480;
constexpr int kOutH = 640;
constexpr size_t kOutSize = (size_t)kOutW * kOutH * 3 / 2;
constexpr uint8_t kGuard = 0x5A;

std::vector<uint8_t> MakeOutBuf() {
  return std::vector<uint8_t>(kOutSize + 1, kGuard);
}

bool AllPlanesEqual(const std::vector<uint8_t>& buf, uint8_t y, uint8_t u, uint8_t v) {
  size_t y_size = (size_t)kOutW * kOutH;
  size_t c_size = (size_t)(kOutW / 2) * (kOutH / 2);
  for (size_t i = 0; i < y_size; i++) if (buf[i] != y) return false;
  for (size_t i = 0; i < c_size; i++) if (buf[y_size + i] != u) return false;
  for (size_t i = 0; i < c_size; i++) if (buf[y_size + c_size + i] != v) return false;
  return true;
}

struct FlatSource {
  std::vector<uint8_t> y, u, v, uv, yuy2;
  SourceFrame frame{};
};

FlatSource MakeFlat(PixelFormat fmt, int w, int h, uint8_t yv, uint8_t uv, uint8_t vv,
                     bool pad_y = false) {
  FlatSource s;
  s.frame.format = fmt;
  s.frame.width = w;
  s.frame.height = h;
  int y_stride = pad_y ? w + 64 : w;
  if (fmt == PixelFormat::I420) {
    s.y.assign((size_t)y_stride * h, 0xEE);
    for (int r = 0; r < h; r++)
      std::memset(&s.y[(size_t)r * y_stride], yv, w);
    s.u.assign((size_t)(w / 2) * (h / 2), uv);
    s.v.assign((size_t)(w / 2) * (h / 2), vv);
    s.frame.planes[0] = s.y.data();
    s.frame.planes[1] = s.u.data();
    s.frame.planes[2] = s.v.data();
    s.frame.strides[0] = y_stride;
    s.frame.strides[1] = w / 2;
    s.frame.strides[2] = w / 2;
  } else if (fmt == PixelFormat::NV12) {
    s.y.assign((size_t)y_stride * h, 0xEE);
    for (int r = 0; r < h; r++)
      std::memset(&s.y[(size_t)r * y_stride], yv, w);
    s.uv.resize((size_t)w * (h / 2));
    for (size_t i = 0; i < s.uv.size(); i += 2) { s.uv[i] = uv; s.uv[i + 1] = vv; }
    s.frame.planes[0] = s.y.data();
    s.frame.planes[1] = s.uv.data();
    s.frame.strides[0] = y_stride;
    s.frame.strides[1] = w;
  } else {  
    int stride = pad_y ? w * 2 + 64 : w * 2;
    s.yuy2.assign((size_t)stride * h, 0xEE);
    for (int r = 0; r < h; r++) {
      uint8_t* row = &s.yuy2[(size_t)r * stride];
      for (int g = 0; g < w / 2; g++) {
        row[g * 4 + 0] = yv;
        row[g * 4 + 1] = uv;
        row[g * 4 + 2] = yv;
        row[g * 4 + 3] = vv;
      }
    }
    s.frame.planes[0] = s.yuy2.data();
    s.frame.strides[0] = stride;
  }
  return s;
}

void TestFlatColour(PixelFormat fmt, const char* name) {
  FlatSource s = MakeFlat(fmt, 640, 480, 81, 90, 240);
  auto buf = MakeOutBuf();
  bool ok = ConvertToI420(s.frame, kOutW, kOutH, buf.data());
  char msg[128];
  std::snprintf(msg, sizeof(msg), "%s: flat colour converts", name);
  EXPECT(ok, msg);
  std::snprintf(msg, sizeof(msg), "%s: flat colour, every plane byte matches", name);
  EXPECT(AllPlanesEqual(buf, 81, 90, 240), msg);
  std::snprintf(msg, sizeof(msg), "%s: guard byte untouched", name);
  EXPECT(buf[kOutSize] == kGuard, msg);
}

void TestCropWidth() {
  FlatSource s = MakeFlat(PixelFormat::I420, 640, 480, 0, 90, 240);
  for (int r = 0; r < 480; r++) {
    std::memset(&s.y[(size_t)r * 640 + 140], 200, 360);
  }
  auto buf = MakeOutBuf();
  bool ok = ConvertToI420(s.frame, kOutW, kOutH, buf.data());
  EXPECT(ok, "crop width: converts");
  size_t y_size = (size_t)kOutW * kOutH;
  bool all200 = true;
  for (size_t i = 0; i < y_size; i++) if (buf[i] != 200) { all200 = false; break; }
  EXPECT(all200, "crop width: every output Y byte is 200 (side columns cropped away)");
}

void TestCropHeight() {
  FlatSource s = MakeFlat(PixelFormat::I420, 360, 640, 0, 90, 240);
  for (int r = 80; r < 560; r++) {
    std::memset(&s.y[(size_t)r * 360], 200, 360);
  }
  auto buf = MakeOutBuf();
  bool ok = ConvertToI420(s.frame, kOutW, kOutH, buf.data());
  EXPECT(ok, "crop height: converts");
  size_t y_size = (size_t)kOutW * kOutH;
  bool all200 = true;
  for (size_t i = 0; i < y_size; i++) if (buf[i] != 200) { all200 = false; break; }
  EXPECT(all200, "crop height: every output Y byte is 200 (top/bottom rows cropped away)");
}

void TestStridePadding() {
  FlatSource packed = MakeFlat(PixelFormat::I420, 640, 480, 81, 90, 240, false);
  FlatSource padded = MakeFlat(PixelFormat::I420, 640, 480, 81, 90, 240, true);
  auto buf_packed = MakeOutBuf();
  auto buf_padded = MakeOutBuf();
  bool ok1 = ConvertToI420(packed.frame, kOutW, kOutH, buf_packed.data());
  bool ok2 = ConvertToI420(padded.frame, kOutW, kOutH, buf_padded.data());
  EXPECT(ok1 && ok2, "stride padding: both conversions succeed");
  EXPECT(std::memcmp(buf_packed.data(), buf_padded.data(), kOutSize) == 0,
         "stride padding: padded source gives the same output as packed");
}

void TestRamp() {
  int w = 640, h = 480;
  FlatSource s = MakeFlat(PixelFormat::I420, w, h, 0, 90, 240);
  for (int r = 0; r < h; r++) {
    for (int c = 0; c < w; c++) {
      s.y[(size_t)r * w + c] = (uint8_t)(c * 250 / (w - 1));
    }
  }
  int out_w = 480, out_h = 360;
  std::vector<uint8_t> buf((size_t)out_w * out_h * 3 / 2, 0);
  bool ok = ConvertToI420(s.frame, out_w, out_h, buf.data());
  EXPECT(ok, "ramp: converts");
  int left = buf[(size_t)(out_h / 2) * out_w + 0];
  int right = buf[(size_t)(out_h / 2) * out_w + out_w - 1];
  EXPECT(left < right, "ramp: Y rises left to right");
  int mid_out = buf[(size_t)(out_h / 2) * out_w + out_w / 2];
  int mid_src = s.y[(size_t)(h / 2) * w + w / 2];
  int diff = mid_out > mid_src ? mid_out - mid_src : mid_src - mid_out;
  EXPECT(diff <= 2, "ramp: centre column within 2 of the source centre value");
}

void TestBadArgs() {
  FlatSource s = MakeFlat(PixelFormat::I420, 640, 480, 81, 90, 240);
  auto check = [&](const SourceFrame& f, int ow, int oh, const char* msg) {
    auto buf = MakeOutBuf();
    std::fill(buf.begin(), buf.end(), kGuard);
    bool ok = ConvertToI420(f, ow, oh, buf.data());
    EXPECT(!ok, msg);
    bool untouched = true;
    for (auto b : buf) if (b != kGuard) { untouched = false; break; }
    char m2[160];
    std::snprintf(m2, sizeof(m2), "%s: dst left untouched", msg);
    EXPECT(untouched, m2);
  };

  EXPECT(!ConvertToI420(s.frame, kOutW, kOutH, nullptr), "null dst returns false");

  SourceFrame nullplane = s.frame;
  nullplane.planes[1] = nullptr;
  check(nullplane, kOutW, kOutH, "null needed plane");

  SourceFrame badw = s.frame;
  badw.width = 0;
  check(badw, kOutW, kOutH, "width <= 0");

  SourceFrame badh = s.frame;
  badh.height = -2;
  check(badh, kOutW, kOutH, "height <= 0");

  check(s.frame, 0, kOutH, "out_w <= 0");
  check(s.frame, kOutW, -4, "out_h <= 0");

  SourceFrame oddw = s.frame;
  oddw.width = 641;
  check(oddw, kOutW, kOutH, "odd src width");

  SourceFrame oddh = s.frame;
  oddh.height = 481;
  check(oddh, kOutW, kOutH, "odd src height");

  check(s.frame, 481, kOutH, "odd out_w");
  check(s.frame, kOutW, 641, "odd out_h");

  SourceFrame shortstride = s.frame;
  shortstride.strides[0] = 639;
  check(shortstride, kOutW, kOutH, "stride smaller than the row it holds");
}

struct FlatRgbSource {
  std::vector<uint8_t> buf;
  SourceFrame frame{};
};

FlatRgbSource MakeFlatRgb(PixelFormat fmt, int w, int h, uint8_t r, uint8_t g, uint8_t b,
                          bool pad = false) {
  FlatRgbSource s;
  s.frame.format = fmt;
  s.frame.width = w;
  s.frame.height = h;
  int bpp = (fmt == PixelFormat::RGB || fmt == PixelFormat::BGR) ? 3 : 4;
  int stride = pad ? w * bpp + 64 : w * bpp;
  s.buf.assign((size_t)stride * h, 0xEE);
  for (int row = 0; row < h; row++) {
    uint8_t* rp = &s.buf[(size_t)row * stride];
    for (int c = 0; c < w; c++) {
      uint8_t* px = rp + c * bpp;
      if (fmt == PixelFormat::RGB || fmt == PixelFormat::RGBx) {
        px[0] = r; px[1] = g; px[2] = b;
      } else {
        px[0] = b; px[1] = g; px[2] = r;
      }
      if (bpp == 4) px[3] = 0;
    }
  }
  s.frame.planes[0] = s.buf.data();
  s.frame.strides[0] = stride;
  return s;
}

void TestRgbFlat(PixelFormat fmt, const char* name, uint8_t r, uint8_t g, uint8_t b,
                  int ey, int eu, int ev) {
  FlatRgbSource s = MakeFlatRgb(fmt, 640, 480, r, g, b);
  auto buf = MakeOutBuf();
  bool ok = ConvertToI420(s.frame, kOutW, kOutH, buf.data());
  char msg[128];
  std::snprintf(msg, sizeof(msg), "%s: flat colour converts", name);
  EXPECT(ok, msg);
  std::snprintf(msg, sizeof(msg), "%s: flat colour, every plane byte matches", name);
  EXPECT(AllPlanesEqual(buf, (uint8_t)ey, (uint8_t)eu, (uint8_t)ev), msg);
  std::snprintf(msg, sizeof(msg), "%s: guard byte untouched", name);
  EXPECT(buf[kOutSize] == kGuard, msg);
}

void TestRgbOrder() {
  int w = 640, h = 480;
  std::vector<uint8_t> buf((size_t)w * 3 * h);
  for (int i = 0; i < w * h; i++) { buf[(size_t)i * 3 + 0] = 255; buf[(size_t)i * 3 + 1] = 0; buf[(size_t)i * 3 + 2] = 0; }
  SourceFrame f{};
  f.width = w;
  f.height = h;
  f.planes[0] = buf.data();
  f.strides[0] = w * 3;

  f.format = PixelFormat::RGB;
  auto out_rgb = MakeOutBuf();
  EXPECT(ConvertToI420(f, kOutW, kOutH, out_rgb.data()), "RGB order: converts");
  EXPECT(AllPlanesEqual(out_rgb, 82, 90, 240), "RGB order: red decodes to Y82/U90/V240");

  f.format = PixelFormat::BGR;
  auto out_bgr = MakeOutBuf();
  EXPECT(ConvertToI420(f, kOutW, kOutH, out_bgr.data()), "BGR order: converts");
  EXPECT(AllPlanesEqual(out_bgr, 41, 240, 110), "BGR order: same bytes decode to blue, Y41/U240/V110");

  size_t y_size = (size_t)kOutW * kOutH;
  size_t c_size = (size_t)(kOutW / 2) * (kOutH / 2);
  EXPECT(out_rgb[y_size + c_size] != out_bgr[y_size + c_size],
         "RGB vs BGR: same bytes give a different V (the byte order bites)");
}

void TestRgbStridePadding() {
  FlatRgbSource packed = MakeFlatRgb(PixelFormat::RGBx, 640, 480, 81, 120, 200, false);
  FlatRgbSource padded = MakeFlatRgb(PixelFormat::RGBx, 640, 480, 81, 120, 200, true);
  auto buf_packed = MakeOutBuf();
  auto buf_padded = MakeOutBuf();
  bool ok1 = ConvertToI420(packed.frame, kOutW, kOutH, buf_packed.data());
  bool ok2 = ConvertToI420(padded.frame, kOutW, kOutH, buf_padded.data());
  EXPECT(ok1 && ok2, "RGBx stride padding: both conversions succeed");
  EXPECT(std::memcmp(buf_packed.data(), buf_padded.data(), kOutSize) == 0,
         "RGBx stride padding: padded source gives the same output as packed");
}

void TestChromaCrop(PixelFormat fmt, const char* name) {
  const int w = 640, h = 480, cw = w / 2;
  FlatSource s = MakeFlat(fmt, w, h, 100, 128, 128);
  const int rows = fmt == PixelFormat::YUY2 ? h : h / 2;
  for (int r = 0; r < rows; r++) {
    for (int c = 70; c < 250; c++) {
      uint8_t u = c < 160 ? 60 : 200;
      if (fmt == PixelFormat::I420) s.u[(size_t)r * cw + c] = u;
      else if (fmt == PixelFormat::NV12) s.uv[(size_t)r * w + c * 2] = u;
      else s.yuy2[(size_t)r * w * 2 + c * 4 + 1] = u;
    }
  }
  auto buf = MakeOutBuf();
  char msg[128];
  std::snprintf(msg, sizeof(msg), "%s chroma crop: converts", name);
  EXPECT(ConvertToI420(s.frame, kOutW, kOutH, buf.data()), msg);
  const size_t u0 = (size_t)kOutW * kOutH;
  const size_t mid_row = (size_t)(kOutH / 4) * (kOutW / 2);
  std::snprintf(msg, sizeof(msg), "%s chroma crop: left quarter U from the left half", name);
  EXPECT(buf[u0 + mid_row + kOutW / 8] == 60, msg);
  std::snprintf(msg, sizeof(msg), "%s chroma crop: right quarter U from the right half", name);
  EXPECT(buf[u0 + mid_row + kOutW * 3 / 8] == 200, msg);
}

void TestRgbCrop() {
  FlatRgbSource s = MakeFlatRgb(PixelFormat::RGB, 640, 480, 0, 0, 0);
  for (int r = 0; r < 480; r++) {
    for (int c = 140; c < 500; c++) {
      uint8_t g = c < 320 ? 50 : 200;
      std::memset(&s.buf[((size_t)r * 640 + c) * 3], g, 3);
    }
  }
  auto buf = MakeOutBuf();
  EXPECT(ConvertToI420(s.frame, kOutW, kOutH, buf.data()), "RGB crop: converts");
  const size_t row = (size_t)(kOutH / 2) * kOutW;
  EXPECT(buf[row + kOutW * 3 / 4] > buf[row + kOutW / 4],
         "RGB crop: right quarter brighter than left quarter");
}

void TestRgbBadStride() {
  FlatRgbSource s = MakeFlatRgb(PixelFormat::RGB, 640, 480, 81, 90, 240);
  SourceFrame bad = s.frame;
  bad.strides[0] = 640 * 3 - 1;
  auto buf = MakeOutBuf();
  std::fill(buf.begin(), buf.end(), kGuard);
  bool ok = ConvertToI420(bad, kOutW, kOutH, buf.data());
  EXPECT(!ok, "RGB bad stride (< width*3) returns false");
  bool untouched = true;
  for (auto b : buf) if (b != kGuard) { untouched = false; break; }
  EXPECT(untouched, "RGB bad stride: dst left untouched");
}

}  

int main() {
  TestFlatColour(PixelFormat::I420, "I420");
  TestFlatColour(PixelFormat::NV12, "NV12");
  TestFlatColour(PixelFormat::YUY2, "YUY2");
  TestCropWidth();
  TestCropHeight();
  TestStridePadding();
  TestRamp();
  TestBadArgs();
  TestRgbFlat(PixelFormat::RGB,  "RGB-white",  255, 255, 255, 235, 128, 128);
  TestRgbFlat(PixelFormat::BGR,  "BGR-white",  255, 255, 255, 235, 128, 128);
  TestRgbFlat(PixelFormat::RGBx, "RGBx-white", 255, 255, 255, 235, 128, 128);
  TestRgbFlat(PixelFormat::BGRx, "BGRx-white", 255, 255, 255, 235, 128, 128);
  TestRgbOrder();
  TestRgbStridePadding();
  TestRgbBadStride();
  TestChromaCrop(PixelFormat::I420, "I420");
  TestChromaCrop(PixelFormat::NV12, "NV12");
  TestChromaCrop(PixelFormat::YUY2, "YUY2");
  TestRgbCrop();

  if (fails) {
    std::fprintf(stderr, "%d failures\n", fails);
    return 1;
  }
  std::fprintf(stderr, "all passed\n");
  return 0;
}
