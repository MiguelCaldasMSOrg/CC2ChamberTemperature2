#pragma once
#include "cstdint"
typedef int esp_err_t;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_ERR_INVALID_STATE = 1;
constexpr esp_err_t ESP_ERR_NO_MEM = 2;

inline const char *esp_err_to_name(esp_err_t) {
  return "stub";
}

typedef void *esp_timer_handle_t;
constexpr int ESP_TIMER_TASK = 0;

struct esp_timer_create_args_t {
  void (*callback)(void *);
  int dispatch_method;
  const char *name;
  bool skip_unhandled_events;
};

inline uint64_t stubMicros = 0;

inline int64_t esp_timer_get_time() {
  return stubMicros;
}

inline esp_err_t esp_timer_create(const esp_timer_create_args_t *, esp_timer_handle_t *p) {
  *p = (void *)1;
  return ESP_OK;
}

inline esp_err_t esp_timer_start_periodic(esp_timer_handle_t, uint64_t) {
  return ESP_OK;
}

inline esp_err_t esp_timer_stop(esp_timer_handle_t) {
  return ESP_OK;
}
