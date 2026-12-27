#pragma once

#include <Arduino.h>
#include <esp_wifi.h>
#include <esp_bt.h>
#include <nimble/nimble_port.h>
#include <freertos/idf_additions.h>

namespace RadioPlacement {
// Keep radio work on core 1, away from the core-0 sensor task. This placement
// reduces contention but does not establish a hardware timing guarantee.
constexpr BaseType_t kCore = 1;
static_assert(CONFIG_FREERTOS_NUMBER_OF_CORES > kCore, "Radio core is unavailable");

inline esp_err_t initWifi() {
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  // Match Arduino WiFiGeneric's default dynamic-buffer configuration.
  cfg.static_tx_buf_num = 0;
  cfg.dynamic_tx_buf_num = 32;
  cfg.tx_buf_type = 1;
  cfg.cache_tx_buf_num = 4;
  cfg.static_rx_buf_num = 4;
  cfg.dynamic_rx_buf_num = 32;
  cfg.wifi_task_core_id = kCore;
  return esp_wifi_init(&cfg);
}

inline void reportTask(const char *label, const char *taskName) {
  TaskHandle_t task = xTaskGetHandle(taskName);
  if (!task) {
    Serial.printf("RADIO %s: task not found\n", label);
    return;
  }
  const BaseType_t core = xTaskGetCoreID(task);
  if (core == tskNO_AFFINITY) {
    Serial.printf("WARN RADIO %s: unpinned\n", label);
  } else if (core != kCore) {
    Serial.printf("WARN RADIO %s: core %ld\n", label, (long)core);
  } else {
    Serial.printf("RADIO %s: core %ld\n", label, (long)core);
  }
}

inline void report() {
  reportTask("Wi-Fi", "wifi");
  reportTask("NimBLE host", "nimble_host");
  reportTask("BT controller", "btController");
}

// Use instead of nimble_port_init(), which constructs the controller with
// the core baked into the installed libraries.
inline esp_err_t initBle() {
  if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) {
    return ESP_ERR_INVALID_STATE;
  }
  esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  cfg.controller_task_run_cpu = kCore;
  esp_err_t err = esp_bt_controller_init(&cfg);
  if (err != ESP_OK) {
    return err;
  }
  err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if (err != ESP_OK) {
    if (esp_bt_controller_deinit() != ESP_OK) {
      Serial.println("ERROR: BT controller cleanup failed");
    }
    return err;
  }
  err = esp_nimble_init();
  if (err != ESP_OK) {
    if (esp_bt_controller_disable() != ESP_OK) {
      Serial.println("ERROR: BT controller disable failed");
    }
    if (esp_bt_controller_deinit() != ESP_OK) {
      Serial.println("ERROR: BT controller cleanup failed");
    }
    return err;
  }
  reportTask("BT controller", "btController");
  return ESP_OK;
}

// The caller initializes security and supplies the host loop before starting it.
inline bool startBleHost(TaskFunction_t hostTask, void *context, TaskHandle_t *handle) {
  if (!hostTask || !handle) {
    return false;
  }
  if (xTaskCreatePinnedToCore(hostTask, "nimble_host", NIMBLE_HS_STACK_SIZE, context, configMAX_PRIORITIES - 4, handle, kCore) != pdPASS) {
    return false;
  }
  reportTask("NimBLE host", "nimble_host");
  return true;
}
}
