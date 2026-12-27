#pragma once
#include "cstdint"
#define MSBFIRST 1
#define SPI_MODE1 1
#define FSPI 0
#define HSPI 1

struct SPISettings {
  SPISettings(uint32_t, int, int) {
  }
};

struct SPIClass {
  SPIClass(int = 0) {
  }

  void begin(int, int, int, int) {
  }

  void beginTransaction(const SPISettings &) {
  }

  void endTransaction() {
  }

  uint8_t transfer(uint8_t) {
    return 0;
  }
};

extern SPIClass SPI;
