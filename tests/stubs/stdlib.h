#pragma once

inline float strtof(const char *s, char **end) {
  const char *p = s;
  bool neg = false;
  bool seen = false;
  float value = 0;
  float scale = 0.1f;
  if (*p == '-' || *p == '+') {
    neg = *p == '-';
    p++;
  }
  while (*p >= '0' && *p <= '9') {
    seen = true;
    value = value * 10 + (*p++ - '0');
  }
  if (*p == '.') {
    p++;
    while (*p >= '0' && *p <= '9') {
      seen = true;
      value += (*p++ - '0') * scale;
      scale *= 0.1f;
    }
  }
  *end = (char *)(seen ? p : s);
  return neg ? -value : value;
}
