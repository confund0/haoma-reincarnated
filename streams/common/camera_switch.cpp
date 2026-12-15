#include "camera_switch.h"

namespace haoma::streams {

CameraAction CameraSwitch::Next(bool want_on, bool unmute_seen) {
  if (unmute_seen) failed_ = false;
  if (want_on && !open_ && !failed_) return CameraAction::Open;
  if (!want_on && open_) return CameraAction::Close;
  return CameraAction::None;
}

void CameraSwitch::Opened(bool ok) {
  open_ = ok;
  failed_ = !ok;
}

void CameraSwitch::Closed() {
  open_ = false;
}

}  
