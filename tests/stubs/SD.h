#pragma once
#include "SPI.h"
#define FILE_APPEND "a"

struct File {
  explicit operator bool() {
    return true;
  }

  void println(const char *) {
  }

  template <class... A> void printf(const char *, A...) {
  }

  void close() {
  }
};

struct SDC {
  bool begin(int, SPIClass &, unsigned long) {
    return true;
  }

  File open(const char *, const char *) {
    return File();
  }
};

extern SDC SD;
