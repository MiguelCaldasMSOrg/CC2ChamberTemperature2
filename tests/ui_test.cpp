#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <lvgl.h>
#include "../firmware/ChamberHeater/TouchGuard.h"
#include "../firmware/ChamberHeater/UiAction.h"
using std::isnan;

constexpr int SCR_W = 320;
constexpr int SCR_H = 240;
uint32_t clockMs = 0;

uint32_t millis() {
  return clockMs;
}

struct TestDisplay {
  uint16_t pixels[SCR_W * SCR_H] = {};

  void draw16bitRGBBitmap(int x, int y, uint16_t *source, int width, int height) {
    for (int row = 0; row < height; ++row) {
      for (int col = 0; col < width; ++col) {
        pixels[(y + row) * SCR_W + x + col] = source[row * width + col];
      }
    }
  }
} testDisplay;
TestDisplay *gfx = &testDisplay;

struct TestSerial {
  void println(const char *) {
  }
} Serial;

struct TestBle {
  unsigned opens = 0;
  bool showPasskey = false;

  bool openPairing(uint32_t) {
    ++opens;
    return true;
  }

  bool pairingDisplay(uint32_t, uint32_t &key, bool &passkey) {
    key = 123456;
    passkey = showPasskey;
    return showPasskey;
  }
} bleService;

enum class Fault: uint8_t {NONE, SENSOR, OVERTEMP, RUNAWAY, SWITCH, SYSTEM};
Fault fault = Fault::NONE;
float tempC = 45;
float setpoint = 45;
float duty = 0;
bool enabled = false;
bool sdOk = false;
bool externalPowerVerified = false;
bool systemFailure = false;
bool ready = true;
unsigned runActions = 0;
unsigned plusActions = 0;

bool sensorReady(uint32_t) {
  return ready;
}

const char *faultText() {
  return "FAULT: sensor";
}

const char *loadText() {
  return "";
}

void performUiAction(UiAction action) {
  if (action == UiAction::RUN) {
    ++runActions;
    if (fault != Fault::NONE) {
      fault = Fault::NONE;
    } else if (enabled) {
      enabled = false;
    } else if (externalPowerVerified && ready && !systemFailure) {
      enabled = true;
    }
  } else if (action == UiAction::INCREASE) {
    ++plusActions;
  }
}

TouchStatus sample = TouchStatus::RELEASED;
int16_t sampleX = 0;
int16_t sampleY = 0;

TouchStatus touchRead(int16_t &x, int16_t &y) {
  x = sampleX;
  y = sampleY;
  return sample;
}

#include "../firmware/ChamberHeater/ChamberUi.h"

void input(TouchStatus value, int16_t x, int16_t y, uint32_t elapsed = 40) {
  sample = value;
  sampleX = x;
  sampleY = y;
  clockMs += elapsed;
  lv_indev_read(lv_indev_get_next(nullptr));
  lv_timer_handler();
}

int main(int argc, char **argv) {
  uiBegin();
  if (!ChamberUi::display || !lv_obj_has_state(ChamberUi::runButton, LV_STATE_DISABLED) || strcmp(lv_label_get_text(ChamberUi::runLabel), "LOCKED") || strcmp(lv_label_get_text(ChamberUi::power), "POWER PATH NOT VERIFIED")) {
    return 1;
  }
  input(TouchStatus::RELEASED, 0, 0);
  if (argc > 1) {
    FILE *image = fopen(argv[1], "wb");
    if (!image) {
      return 10;
    }
    fprintf(image, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (uint16_t pixel: testDisplay.pixels) {
      fputc(((pixel >> 11) & 31) * 255 / 31, image);
      fputc(((pixel >> 5) & 63) * 255 / 63, image);
      fputc((pixel & 31) * 255 / 31, image);
    }
    if (fclose(image)) {
      return 11;
    }
  }
  input(TouchStatus::PRESSED, 200, 200);
  if (runActions || enabled) {
    return 2;
  }
  input(TouchStatus::RELEASED, 0, 0);

  fault = Fault::SENSOR;
  uiUpdate();
  if (strcmp(lv_label_get_text(ChamberUi::status), "FAULT: sensor") || strcmp(lv_label_get_text(ChamberUi::runLabel), "RESET")) {
    return 12;
  }
  input(TouchStatus::PRESSED, 200, 200);
  if (fault != Fault::NONE || runActions != 1 || enabled) {
    return 3;
  }
  uiUpdate();
  for (int i = 0; i < 10; ++i) {
    input(TouchStatus::PRESSED, 200, 200, 200);
  }
  if (runActions != 1 || enabled) {
    return 4;
  }
  input(TouchStatus::ERROR, 200, 200);
  externalPowerVerified = true;
  uiUpdate();
  input(TouchStatus::PRESSED, 200, 200);
  if (runActions != 1 || enabled) {
    return 5;
  }
  input(TouchStatus::RELEASED, 0, 0);
  input(TouchStatus::PRESSED, 200, 200);
  if (runActions != 2 || !enabled) {
    return 6;
  }
  input(TouchStatus::RELEASED, 0, 0);
  input(TouchStatus::PRESSED, 200, 200);
  if (runActions != 3 || enabled) {
    return 7;
  }
  input(TouchStatus::RELEASED, 0, 0);
  input(TouchStatus::PRESSED, 95, 200);
  input(TouchStatus::PRESSED, 200, 200);
  if (runActions != 3 || enabled) {
    return 15;
  }
  input(TouchStatus::PRESSED, 280, 20);
  if (bleService.opens) {
    return 16;
  }
  input(TouchStatus::RELEASED, 0, 0);
  input(TouchStatus::PRESSED, 280, 20);
  for (int i = 0; i < 10; ++i) {
    input(TouchStatus::PRESSED, 280, 20, 200);
  }
  if (bleService.opens != 1) {
    return 8;
  }
  bleService.showPasskey = true;
  uiUpdate();
  if (strcmp(lv_label_get_text(ChamberUi::pairing), "BLE PASSKEY  123456")) {
    return 17;
  }
  input(TouchStatus::RELEASED, 0, 0);
  input(TouchStatus::PRESSED, 95, 200);
  for (int i = 0; i < 10; ++i) {
    input(TouchStatus::PRESSED, 95, 200, 200);
  }
  if (plusActions < 2) {
    return 9;
  }
  input(TouchStatus::RELEASED, 0, 0);
  externalPowerVerified = false;
  enabled = true;
  uiUpdate();
  if (lv_obj_has_state(ChamberUi::runButton, LV_STATE_DISABLED) || strcmp(lv_label_get_text(ChamberUi::runLabel), "STOP")) {
    return 13;
  }
  input(TouchStatus::PRESSED, 200, 200);
  if (enabled || runActions != 4) {
    return 14;
  }
  return 0;
}
