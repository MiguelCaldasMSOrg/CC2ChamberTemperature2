#pragma once

inline unsigned long strlen(const char *s) {
  unsigned long n = 0;
  while (s[n]) {
    n++;
  }
  return n;
}

#include "cstdint"
constexpr float NAN = __builtin_nanf("");

inline bool isnan(float x) {
  return x != x;
}

inline char *strcpy(char *d, const char *) {
  return d;
}

extern "C" int vsnprintf(char *, __SIZE_TYPE__, const char *, __builtin_va_list);

inline int snprintf(char *dst, __SIZE_TYPE__ n, const char *fmt, ...) {
  __builtin_va_list args;
  __builtin_va_start(args, fmt);
  int result = vsnprintf(dst, n, fmt, args);
  __builtin_va_end(args);
  return result;
}

template <class T> T min(T a, T b) {
  return a < b ? a : b;
}

template <class T> T max(T a, T b) {
  return a > b ? a : b;
}

#define IRAM_ATTR
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0
#define INPUT_PULLDOWN 2
#define CHANGE 3
#define ESP_ARDUINO_VERSION_MAJOR 3

inline void pinMode(int, int) {
}

inline void digitalWrite(int, int) {
}

inline int digitalRead(int) {
  return 0;
}

inline uint32_t stubMillis = 0;

inline uint32_t millis() {
  return stubMillis;
}

inline uint32_t micros() {
  return 0;
}

inline float sqrtf(float x) {
  if (x < 0) {
    return NAN;
  }
  if (x == 0) {
    return 0;
  }
  float r = x > 1 ? x : 1;
  for (int i = 0; i < 32; i++) {
    r = (r + x / r) * 0.5f;
  }
  return r;
}

inline void delay(uint32_t) {
}

inline int digitalPinToInterrupt(int p) {
  return p;
}

inline void attachInterrupt(int, void (*)(), int) {
}

inline void tone(int, unsigned, unsigned long) {
}

template <class T, class A, class B> T constrain(T x, A a, B b) {
  return x < a ? a : (x > b ? b : x);
}

struct hw_timer_t {};

inline hw_timer_t *timerBegin(uint32_t) {
  return nullptr;
}

inline void timerAttachInterrupt(hw_timer_t *, void (*)()) {
}

inline void timerAlarm(hw_timer_t *, uint64_t, bool, uint64_t) {
}

struct SerialC {
  const char *input = "";

  void begin(int) {
  }

  void println(const char *) {
  }

  template <class... A> void printf(const char *, A...) {
  }

  int available() {
    return *input ? 1 : 0;
  }

  int read() {
    return *input ? *input++ : -1;
  }
};

extern SerialC Serial;

typedef void *TaskHandle_t;

inline void vTaskDelay(int) {
}

inline int xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, TaskHandle_t *, int) {
  return 1;
}

inline void vTaskDelete(void *) {
}

constexpr int pdPASS = 1;
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0

inline void portENTER_CRITICAL(portMUX_TYPE *) {
}

inline void portEXIT_CRITICAL(portMUX_TYPE *) {
}
