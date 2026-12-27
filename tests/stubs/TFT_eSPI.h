#pragma once
#include "cstdint"
#define TFT_BLACK 0
#define TFT_WHITE 1
#define TFT_ORANGE 2
#define TFT_RED 3
#define TFT_LIGHTGREY 4
#define MC_DATUM 4
#define ML_DATUM 3
#define TL_DATUM 0
#define TR_DATUM 2
#define TFT_GREEN 5
#define TFT_DARKGREY 6

struct TFT_eSPI {
  void init() {
  }

  void setRotation(int) {
  }

  void fillScreen(int) {
  }

  void fillRect(int, int, int, int, int) {
  }

  void drawRect(int, int, int, int, int) {
  }

  void fillRoundRect(int, int, int, int, int, int) {
  }

  void drawRoundRect(int, int, int, int, int, int) {
  }

  void setTextColor(int, int) {
  }

  void setTextDatum(int) {
  }

  void setTextPadding(int) {
  }

  void drawString(const char *, int, int, int) {
  }
};
