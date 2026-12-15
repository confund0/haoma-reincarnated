
#include "../common/video_capture_helpers.h"

#include <cstdio>
#include <vector>

using namespace haoma::streams;

static int fails = 0;
#define EXPECT(cond, msg) do {                                                  \
  if (!(cond)) { std::fprintf(stderr, "FAIL: %s\n", msg); fails++; }            \
} while (0)

namespace {

constexpr int kW = 8;
constexpr int kH = 4;
constexpr int64_t kMs = 1000000;

PlaneData Block(const std::vector<uint8_t>& buf, uint32_t offset, int32_t stride) {
  return PlaneData{buf.data(), offset, stride, (uint32_t)buf.size()};
}

void TestI420OneBlockStrideZero() {
  std::vector<uint8_t> buf(16 + kW * kH * 3 / 2);
  PlaneData b = Block(buf, 16, 0);
  SourceFrame f{};
  EXPECT(FillSourceFrame(PixelFormat::I420, kW, kH, &b, 1, &f), "i420-one: ok");
  const uint8_t* base = buf.data() + 16;
  EXPECT(f.planes[0] == base, "i420-one: Y start");
  EXPECT(f.planes[1] == base + kW * kH, "i420-one: U after Y");
  EXPECT(f.planes[2] == base + kW * kH + (kW / 2) * (kH / 2), "i420-one: V after U");
  EXPECT(f.strides[0] == kW && f.strides[1] == kW / 2 && f.strides[2] == kW / 2,
         "i420-one: computed strides");
}

void TestI420OneBlockPadded() {
  const int s = 16;
  std::vector<uint8_t> buf((size_t)s * kH + (size_t)(s / 2) * (kH / 2) * 2);
  PlaneData b = Block(buf, 0, s);
  SourceFrame f{};
  EXPECT(FillSourceFrame(PixelFormat::I420, kW, kH, &b, 1, &f), "i420-pad: ok");
  EXPECT(f.planes[1] == buf.data() + s * kH, "i420-pad: U after stride*height");
  EXPECT(f.planes[2] == buf.data() + s * kH + (s / 2) * (kH / 2), "i420-pad: V at stride/2");
  EXPECT(f.strides[1] == s / 2 && f.strides[2] == s / 2, "i420-pad: chroma stride/2");
}

void TestNV12OneBlock() {
  std::vector<uint8_t> buf(kW * kH * 3 / 2);
  PlaneData b = Block(buf, 0, 0);
  SourceFrame f{};
  EXPECT(FillSourceFrame(PixelFormat::NV12, kW, kH, &b, 1, &f), "nv12-one: ok");
  EXPECT(f.planes[1] == buf.data() + kW * kH, "nv12-one: UV after Y");
  EXPECT(f.strides[1] == kW, "nv12-one: UV stride is width");
}

void TestNV12TwoBlocks() {
  std::vector<uint8_t> y(64 + 12 * kH);
  std::vector<uint8_t> uv(8 + 12 * (kH / 2));
  PlaneData b[2] = {Block(y, 64, 12), Block(uv, 8, 12)};
  SourceFrame f{};
  EXPECT(FillSourceFrame(PixelFormat::NV12, kW, kH, b, 2, &f), "nv12-two: ok");
  EXPECT(f.planes[0] == y.data() + 64 && f.planes[1] == uv.data() + 8,
         "nv12-two: each block's own offset");
  EXPECT(f.strides[0] == 12 && f.strides[1] == 12, "nv12-two: each block's own stride");
}

void TestI420ThreeBlocks() {
  std::vector<uint8_t> y(32 + 16 * kH);
  std::vector<uint8_t> u(4 + 8 * (kH / 2));
  std::vector<uint8_t> v(8 * (kH / 2));
  PlaneData b[3] = {Block(y, 32, 16), Block(u, 4, 8), Block(v, 0, 0)};
  SourceFrame f{};
  EXPECT(FillSourceFrame(PixelFormat::I420, kW, kH, b, 3, &f), "i420-three: ok");
  EXPECT(f.planes[0] == y.data() + 32 && f.planes[1] == u.data() + 4 && f.planes[2] == v.data(),
         "i420-three: each block's own offset");
  EXPECT(f.strides[0] == 16 && f.strides[1] == 8 && f.strides[2] == kW / 2,
         "i420-three: own strides, V's 0 computed as width/2");

  std::vector<uint8_t> v_short(kW / 2 * (kH / 2) - 1);
  b[2] = Block(v_short, 0, 0);
  EXPECT(!FillSourceFrame(PixelFormat::I420, kW, kH, b, 3, &f), "i420-three: short V refused");
}

void TestPackedStrideZero() {
  std::vector<uint8_t> yuy2(kW * 2 * kH);
  PlaneData b = Block(yuy2, 0, 0);
  SourceFrame f{};
  EXPECT(FillSourceFrame(PixelFormat::YUY2, kW, kH, &b, 1, &f) && f.strides[0] == kW * 2,
         "yuy2: stride width*2");
  std::vector<uint8_t> rgbx(kW * 4 * kH);
  b = Block(rgbx, 0, 0);
  EXPECT(FillSourceFrame(PixelFormat::RGBx, kW, kH, &b, 1, &f) && f.strides[0] == kW * 4,
         "rgbx: stride width*4");
  std::vector<uint8_t> rgb(kW * 3 * kH);
  b = Block(rgb, 0, 0);
  EXPECT(FillSourceFrame(PixelFormat::RGB, kW, kH, &b, 1, &f) && f.strides[0] == kW * 3,
         "rgb: stride width*3");
}

void TestRefused() {
  std::vector<uint8_t> buf(kW * kH * 3 / 2);
  SourceFrame f{};
  PlaneData b = Block(buf, 0, 0);
  b.data = nullptr;
  EXPECT(!FillSourceFrame(PixelFormat::I420, kW, kH, &b, 1, &f), "refused: unmapped");
  b = Block(buf, 1, 0);
  EXPECT(!FillSourceFrame(PixelFormat::I420, kW, kH, &b, 1, &f), "refused: V past maxsize");
  b = Block(buf, 0, kW - 1);
  EXPECT(!FillSourceFrame(PixelFormat::I420, kW, kH, &b, 1, &f), "refused: stride below row");
  PlaneData two[2] = {Block(buf, 0, 0), Block(buf, 0, 0)};
  EXPECT(!FillSourceFrame(PixelFormat::I420, kW, kH, two, 2, &f), "refused: 2 blocks for I420");
  PlaneData nv[2] = {Block(buf, 0, 0), Block(buf, 0, 0)};
  nv[1].data = nullptr;
  EXPECT(!FillSourceFrame(PixelFormat::NV12, kW, kH, nv, 2, &f), "refused: unmapped UV block");
}

int CountPassed(int fps, double gap_ms, double jitter_ms) {
  FrameGate g(fps);
  int passed = 0;
  int i = 0;
  for (double t = 0; t < 1000.0; t += gap_ms, i++) {
    double j = (i % 2) ? -jitter_ms : jitter_ms;
    if (g.Pass((int64_t)((t + j) * kMs))) passed++;
  }
  return passed;
}

void TestGate() {
  int n30 = CountPassed(15, 1000.0 / 30, 3);
  EXPECT(n30 >= 14 && n30 <= 16, "gate: 30 fps camera gives 15");
  int n15 = CountPassed(15, 1000.0 / 15, 5);
  EXPECT(n15 >= 14 && n15 <= 16, "gate: jittery 15 fps camera loses no frame");
  int n20 = CountPassed(15, 50, 0);
  EXPECT(n20 <= 16, "gate: 20 fps camera stays at 15");

  FrameGate g(15);
  EXPECT(g.Pass(0), "gate: first frame passes");
  EXPECT(g.Pass(2000 * kMs), "gate: frame after a pause passes");
  EXPECT(!g.Pass(2033 * kMs), "gate: no burst after a pause");
}

}  

int main() {
  TestI420OneBlockStrideZero();
  TestI420OneBlockPadded();
  TestNV12OneBlock();
  TestNV12TwoBlocks();
  TestI420ThreeBlocks();
  TestPackedStrideZero();
  TestRefused();
  TestGate();
  if (fails) {
    std::fprintf(stderr, "video_capture_helpers_test: %d failure(s)\n", fails);
    return 1;
  }
  std::printf("video_capture_helpers_test: OK\n");
  return 0;
}
