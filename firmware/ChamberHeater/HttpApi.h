#pragma once

#include <stddef.h>
#include <string.h>

namespace HttpApi {
inline bool space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Accept exactly one numeric "value" field, with no trailing JSON content.
// The resulting SET command still passes through the controller's range check.
inline bool setpointCommand(const char *body, size_t length, char *output, size_t capacity) {
  if (!body || !output || capacity < 6) {
    return false;
  }
  size_t i = 0;
  while (i < length && space(body[i])) {
    ++i;
  }
  if (i == length || body[i++] != '{') {
    return false;
  }
  while (i < length && space(body[i])) {
    ++i;
  }
  static constexpr char key[] = "\"value\"";
  if (length - i < sizeof(key) - 1 || memcmp(body + i, key, sizeof(key) - 1)) {
    return false;
  }
  i += sizeof(key) - 1;
  while (i < length && space(body[i])) {
    ++i;
  }
  if (i == length || body[i++] != ':') {
    return false;
  }
  while (i < length && space(body[i])) {
    ++i;
  }
  const size_t start = i;
  if (i < length && body[i] == '-') {
    ++i;
  }
  if (i == length) {
    return false;
  }
  if (body[i] == '0') {
    ++i;
  } else {
    if (body[i] < '1' || body[i] > '9') {
      return false;
    }
    do {
      ++i;
    } while (i < length && body[i] >= '0' && body[i] <= '9');
  }
  if (i < length && body[i] == '.') {
    ++i;
    const size_t digits = i;
    while (i < length && body[i] >= '0' && body[i] <= '9') {
      ++i;
    }
    if (i == digits) {
      return false;
    }
  }
  if (i < length && (body[i] == 'e' || body[i] == 'E')) {
    ++i;
    if (i < length && (body[i] == '+' || body[i] == '-')) {
      ++i;
    }
    const size_t digits = i;
    while (i < length && body[i] >= '0' && body[i] <= '9') {
      ++i;
    }
    if (i == digits) {
      return false;
    }
  }
  const size_t numberLength = i - start;
  while (i < length && space(body[i])) {
    ++i;
  }
  if (i == length || body[i++] != '}') {
    return false;
  }
  while (i < length && space(body[i])) {
    ++i;
  }
  if (i != length || numberLength + 5 > capacity) {
    return false;
  }
  memcpy(output, "SET ", 4);
  memcpy(output + 4, body + start, numberLength);
  output[numberLength + 4] = '\0';
  return true;
}
}
