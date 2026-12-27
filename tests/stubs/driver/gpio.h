#pragma once
typedef int gpio_num_t;
inline int stubGpio[64]{};

inline int gpio_set_level(gpio_num_t pin, int value) {
  stubGpio[pin] = value;
  return 0;
}
