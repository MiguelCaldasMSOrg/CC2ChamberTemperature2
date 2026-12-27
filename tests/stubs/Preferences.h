#pragma once

struct Preferences {
  bool begin(const char *, bool) {
    return true;
  }

  float getFloat(const char *, float d) {
    return d;
  }

  unsigned long putFloat(const char *, float) {
    return sizeof(float);
  }

  void end() {
  }
};
