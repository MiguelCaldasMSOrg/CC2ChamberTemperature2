#pragma once
#include "cstdint"

struct TwoWire {
  uint8_t data[5]{};
  int count = 0;
  int index = 0;

  void begin(int, int, uint32_t) {
  }

  void beginTransmission(uint8_t) {
  }

  int endTransmission(bool = true) {
    return 0;
  }

  void write(uint8_t) {
  }

  int requestFrom(int, int) {
    index = 0;
    return count;
  }

  int read() {
    return data[index++];
  }
};

extern TwoWire Wire;
extern TwoWire Wire1;
