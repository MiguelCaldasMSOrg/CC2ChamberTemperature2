#pragma once
#include "cstdint"
#define MAX31865_3WIRE 1

struct Adafruit_MAX31865 {
  Adafruit_MAX31865(int) {
  }

  bool begin(int) {
    return true;
  }

  void enable50Hz(bool) {
  }

  float temperature(float, float) {
    return 0;
  }

  uint8_t readFault() {
    return 0;
  }

  void clearFault() {
  }
};
