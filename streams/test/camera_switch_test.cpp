
#include "../common/camera_switch.h"

#include <cstdio>

using namespace haoma::streams;

static int fails = 0;
#define EXPECT(cond, msg) do {                                                  \
  if (!(cond)) { std::fprintf(stderr, "FAIL: %s\n", msg); fails++; }            \
} while (0)

namespace {

void TestOffAndOn() {
  CameraSwitch s;
  s.Opened(true);
  EXPECT(s.Next(true, false) == CameraAction::None, "on and open: nothing");
  EXPECT(s.Next(false, false) == CameraAction::Close, "mute: close");
  s.Closed();
  EXPECT(s.Next(false, false) == CameraAction::None, "muted and closed: nothing");
  EXPECT(s.Next(true, true) == CameraAction::Open, "unmute: open");
  s.Opened(true);
  EXPECT(s.Next(true, false) == CameraAction::None, "open after unmute: nothing more");
}

void TestMutedBeforeFirstOpen() {
  CameraSwitch s;
  EXPECT(s.Next(false, false) == CameraAction::None, "muted at start: no open");
  EXPECT(s.Next(true, true) == CameraAction::Open, "muted at start, unmute: open");
}

void TestFailedOpen() {
  CameraSwitch s;
  EXPECT(s.Next(true, true) == CameraAction::Open, "fail: first try");
  s.Opened(false);
  EXPECT(s.Next(true, false) == CameraAction::None, "fail: no retry without unmute");
  EXPECT(s.Next(false, false) == CameraAction::None, "fail: mute closes nothing");
  EXPECT(s.Next(true, true) == CameraAction::Open, "fail: unmute tries again");
}

}  

int main() {
  TestOffAndOn();
  TestMutedBeforeFirstOpen();
  TestFailedOpen();
  if (fails) {
    std::fprintf(stderr, "camera_switch_test: %d failure(s)\n", fails);
    return 1;
  }
  std::printf("camera_switch_test: OK\n");
  return 0;
}
