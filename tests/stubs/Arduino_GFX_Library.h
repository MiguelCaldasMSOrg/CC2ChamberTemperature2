#pragma once
#include "cstdint"
#include "SPI.h"
#define GFX_NOT_DEFINED -1

struct Arduino_DataBus {};

struct Arduino_HWSPI: Arduino_DataBus {
  Arduino_HWSPI(int, int, int, int, int, SPIClass *, bool) {
  }
};

struct Arduino_GFX {
  bool begin(int32_t = 0) {
    return true;
  }

  void fillScreen(uint16_t) {
  }

  void fillRect(int, int, int, int, uint16_t) {
  }

  void drawRect(int, int, int, int, uint16_t) {
  }

  void fillRoundRect(int, int, int, int, int, uint16_t) {
  }

  void drawRoundRect(int, int, int, int, int, uint16_t) {
  }

  void setTextSize(uint8_t) {
  }

  void setTextColor(uint16_t, uint16_t) {
  }

  void setCursor(int, int) {
  }

  void print(const char *) {
  }
};

struct Arduino_ST7789: Arduino_GFX {
  Arduino_ST7789(Arduino_DataBus *, int, int, bool, int, int) {
  }
};
