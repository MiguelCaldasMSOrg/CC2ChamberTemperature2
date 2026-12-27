#pragma once

#include <stddef.h>
#include <stdint.h>

// A BLE write may contain a partial line or several lines. Discard a malformed
// or oversized line through its newline so its suffix cannot become a command.
class BleCommandFramer {
public:
  static constexpr size_t kCapacity = 96;
  enum class Result: uint8_t {MORE, LINE, EMPTY, INVALID};

  Result append(uint8_t c) {
    if (c == '\n') {
      const Result result = invalid_ ? Result::INVALID : used_ ? Result::LINE : Result::EMPTY;
      buffer_[used_] = '\0';
      used_ = 0;
      invalid_ = cr_ = false;
      return result;
    }
    if (c == '\r') {
      if (cr_) {
        invalid_ = true;
      }
      cr_ = true;
    } else if (cr_ || c < 32 || c > 126 || used_ >= kCapacity - 1) {
      invalid_ = true;
    } else if (!invalid_) {
      buffer_[used_++] = static_cast<char>(c);
    }
    return Result::MORE;
  }

  const char *line() const {
    return buffer_;
  }

  void reset() {
    used_ = 0;
    invalid_ = cr_ = false;
    buffer_[0] = '\0';
  }

private:
  char buffer_[kCapacity] = {};
  size_t used_ = 0;
  bool invalid_ = false;
  bool cr_ = false;
};
