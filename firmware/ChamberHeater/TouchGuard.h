#pragma once
#include <stdint.h>

enum class TouchStatus: uint8_t {ERROR, RELEASED, PRESSED};

// Start inhibited and recover from read errors only after a confirmed release.
// This prevents a finger held across startup or an I2C glitch from becoming a
// fresh START, RESET or pairing action.
class TouchGuard {
public:
  bool pressed(TouchStatus status) {
    newContact_ = false;
    if (status == TouchStatus::ERROR) {
      blocked_ = true;
      return false;
    }
    if (status == TouchStatus::RELEASED) {
      blocked_ = false;
      contactActive_ = false;
      return false;
    }
    if (blocked_) {
      return false;
    }
    newContact_ = !contactActive_;
    contactActive_ = true;
    return true;
  }

  bool newContact() const {
    return newContact_;
  }

private:
  bool blocked_ = true;
  bool contactActive_ = false;
  bool newContact_ = false;
};
