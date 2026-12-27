#pragma once

namespace ChamberUi {
constexpr uint32_t background = 0x101a22;
constexpr uint32_t surface = 0x1e303b;
constexpr uint32_t text = 0xf3f7f5;
constexpr uint32_t muted = 0xaabdc1;
constexpr uint32_t accent = 0x7ed7c5;
constexpr uint32_t warning = 0xffc66d;
constexpr uint32_t danger = 0xff8178;

// A partial RGB565 buffer limits RAM use; LVGL flushes it to the shared SPI
// display before the buffer can be reused.
alignas(4) uint16_t drawBuffer[SCR_W * 24];
lv_display_t *display = nullptr;
lv_obj_t *temperature;
lv_obj_t *target;
lv_obj_t *status;
lv_obj_t *power;
lv_obj_t *pairing;
lv_obj_t *sd;
lv_obj_t *minusButton;
lv_obj_t *plusButton;
lv_obj_t *runButton;
lv_obj_t *runLabel;
lv_obj_t *pairButton;
TouchGuard touchGuard;
uint32_t pairErrorUntil = 0;

bool setText(lv_obj_t *object, const char *value) {
  if (!strcmp(lv_label_get_text(object), value)) {
    return false;
  }
  lv_label_set_text(object, value);
  return true;
}

void setTextColor(lv_obj_t *object, uint32_t color) {
  if ((lv_color_to_u32(lv_obj_get_style_text_color(object, 0)) & 0xffffff) != color) {
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
  }
}

lv_obj_t *label(lv_obj_t *parent, const char *value, int x, int y, const lv_font_t *font, uint32_t color) {
  lv_obj_t *result = lv_label_create(parent);
  lv_label_set_text(result, value);
  lv_obj_set_pos(result, x, y);
  lv_obj_set_style_text_font(result, font, 0);
  lv_obj_set_style_text_color(result, lv_color_hex(color), 0);
  return result;
}

void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *pixels) {
  gfx->draw16bitRGBBitmap(area->x1, area->y1, reinterpret_cast<uint16_t *>(pixels), area->x2 - area->x1 + 1, area->y2 - area->y1 + 1);
  lv_display_flush_ready(disp);
}

void readTouch(lv_indev_t *, lv_indev_data_t *data) {
  int16_t x = 0;
  int16_t y = 0;
  const TouchStatus sample = touchRead(x, y);
  const bool pressed = touchGuard.pressed(sample);
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  if (pressed) {
    data->point.x = x;
    data->point.y = y;
  }
}

void action(lv_event_t *event) {
  const lv_event_code_t code = lv_event_get_code(event);
  lv_obj_t *button = static_cast<lv_obj_t *>(lv_event_get_target(event));
  if (code != LV_EVENT_PRESSED && code != LV_EVENT_LONG_PRESSED_REPEAT) {
    return;
  }
  // Setpoint adjustment may repeat while held. Run/reset and pairing require
  // a fresh contact so a long press cannot repeat a consequential action.
  if (button == minusButton) {
    performUiAction(UiAction::DECREASE);
  } else if (button == plusButton) {
    performUiAction(UiAction::INCREASE);
  } else if (code == LV_EVENT_PRESSED && touchGuard.newContact() && button == runButton) {
    performUiAction(UiAction::RUN);
  } else if (code == LV_EVENT_PRESSED && touchGuard.newContact() && button == pairButton) {
    if (!bleService.openPairing(millis())) {
      pairErrorUntil = millis() + 3000;
      Serial.println("ERROR: BLE not ready");
    }
  }
}

lv_obj_t *button(lv_obj_t *parent, int x, int y, int width, int height, const char *title, const lv_font_t *font, uint32_t color, lv_obj_t **titleLabel = nullptr) {
  lv_obj_t *result = lv_button_create(parent);
  lv_obj_remove_style_all(result);
  lv_obj_set_pos(result, x, y);
  lv_obj_set_size(result, width, height);
  lv_obj_set_style_radius(result, 10, 0);
  lv_obj_set_style_bg_opa(result, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(result, lv_color_hex(color), 0);
  lv_obj_set_style_bg_color(result, lv_color_hex(0x39505a), LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(result, lv_color_hex(0x283740), LV_STATE_DISABLED);
  lv_obj_add_event_cb(result, action, LV_EVENT_ALL, nullptr);
  lv_obj_t *caption = label(result, title, 0, 0, font, text);
  lv_obj_center(caption);
  if (titleLabel) {
    *titleLabel = caption;
  }
  return result;
}
} // namespace ChamberUi

void uiUpdate() {
  using namespace ChamberUi;
  if (!display) {
    return;
  }
  char buf[64];
  if (isnan(tempC)) {
    snprintf(buf, sizeof(buf), "--.-");
  } else {
    snprintf(buf, sizeof(buf), "%.1f", tempC);
  }
  setText(temperature, buf);
  snprintf(buf, sizeof(buf), "%.0f C", setpoint);
  setText(target, buf);
  setText(sd, sdOk ? "SD ACTIVE" : "NO SD");
  setTextColor(sd, sdOk ? accent : muted);

  if (fault != Fault::NONE) {
    setText(status, faultText());
    setTextColor(status, danger);
  } else if (enabled) {
    snprintf(buf, sizeof(buf), "HEATING  %d%%  %s", (int)(duty * 100 + 0.5f), loadText());
    setText(status, buf);
    setTextColor(status, warning);
  } else {
    setText(status, sensorReady(millis()) ? "IDLE" : "SENSOR NOT READY");
    setTextColor(status, muted);
  }
  setText(power, externalPowerVerified ? "POWER PATH VERIFIED" : "POWER PATH NOT VERIFIED");
  setTextColor(power, externalPowerVerified ? accent : danger);

  uint32_t passkey = 0;
  bool showPasskey = false;
  const bool pairingOpen = bleService.pairingDisplay(millis(), passkey, showPasskey);
  if (showPasskey) {
    snprintf(buf, sizeof(buf), "BLE PASSKEY  %06lu", (unsigned long)passkey);
  } else if (pairingOpen) {
    snprintf(buf, sizeof(buf), "BLE PAIRING OPEN");
  } else if (pairErrorUntil && static_cast<int32_t>(pairErrorUntil - millis()) > 0) {
    snprintf(buf, sizeof(buf), "BLE NOT READY");
  } else {
    pairErrorUntil = 0;
    snprintf(buf, sizeof(buf), "BLE PAIRING CLOSED");
  }
  setText(pairing, buf);

  // This is presentation of the controller guards, not an alternative to
  // checking them again when the action is executed.
  const bool canReset = !systemFailure && fault != Fault::SYSTEM && sensorReady(millis());
  const bool canStart = externalPowerVerified && !systemFailure && sensorReady(millis());
  const bool canRun = fault != Fault::NONE ? canReset : (enabled || canStart);
  if (setText(runLabel, fault != Fault::NONE ? "RESET" : (enabled ? "STOP" : (canStart ? "START" : "LOCKED")))) {
    lv_obj_center(runLabel);
  }
  static uint32_t runColor = 0;
  const uint32_t newRunColor = fault != Fault::NONE || enabled ? 0x8e3837 : 0x246e60;
  if (runColor != newRunColor) {
    runColor = newRunColor;
    lv_obj_set_style_bg_color(runButton, lv_color_hex(runColor), 0);
  }
  if (canRun) {
    lv_obj_remove_state(runButton, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(runButton, LV_STATE_DISABLED);
  }
}

void uiBegin() {
  using namespace ChamberUi;
  lv_init();
  lv_tick_set_cb([]() -> uint32_t {
    return millis();
  });
  display = lv_display_create(SCR_W, SCR_H);
  if (!display) {
    Serial.println("ERROR: LVGL display allocation failed");
    return;
  }
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(display, drawBuffer, nullptr, sizeof(drawBuffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flush);
  lv_indev_t *input = lv_indev_create();
  if (!input) {
    Serial.println("ERROR: LVGL touch allocation failed");
    lv_display_delete(display);
    display = nullptr;
    return;
  }
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, readTouch);
  lv_indev_set_display(input, display);
  lv_indev_set_long_press_time(input, 500);

  lv_obj_t *screen = lv_screen_active();
  lv_obj_remove_style_all(screen);
  lv_obj_set_style_bg_color(screen, lv_color_hex(background), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  label(screen, "CHAMBER", 12, 12, &lv_font_montserrat_14, accent);
  sd = label(screen, "NO SD", 147, 12, &lv_font_montserrat_14, muted);
  pairButton = button(screen, 247, 2, 65, 42, "PAIR", &lv_font_montserrat_14, surface);
  label(screen, "TEMPERATURE", 12, 40, &lv_font_montserrat_14, muted);
  temperature = label(screen, "--.-", 10, 56, &lv_font_montserrat_48, text);
  label(screen, "C", 181, 75, &lv_font_montserrat_20, muted);
  label(screen, "TARGET", 221, 43, &lv_font_montserrat_14, muted);
  target = label(screen, "45 C", 220, 65, &lv_font_montserrat_20, accent);
  status = label(screen, "SENSOR NOT READY", 12, 115, &lv_font_montserrat_14, muted);
  power = label(screen, "POWER PATH NOT VERIFIED", 12, 137, &lv_font_montserrat_14, danger);
  pairing = label(screen, "BLE PAIRING CLOSED", 12, 158, &lv_font_montserrat_14, muted);
  minusButton = button(screen, 8, 184, 56, 48, "-", &lv_font_montserrat_28, surface);
  plusButton = button(screen, 70, 184, 56, 48, "+", &lv_font_montserrat_28, surface);
  runButton = button(screen, 134, 184, 178, 48, "START", &lv_font_montserrat_20, surface, &runLabel);
  uiUpdate();
}

void uiTick() {
  if (ChamberUi::display) {
    lv_timer_handler();
  }
}
