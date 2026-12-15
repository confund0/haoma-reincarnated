#pragma once

namespace haoma::streams {

enum class CameraAction { None, Open, Close };

class CameraSwitch {
 public:
  CameraAction Next(bool want_on, bool unmute_seen);

  void Opened(bool ok);
  void Closed();

 private:
  bool open_ = false;
  bool failed_ = false;
};

}  
