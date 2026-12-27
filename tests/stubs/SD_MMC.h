#pragma once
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

struct SDMMCC {
  bool setPins(int, int, int) {
    return true;
  }

  bool begin(const char *, bool) {
    return true;
  }

  File open(const char *, const char *) {
    return File();
  }
};

extern SDMMCC SD_MMC;
