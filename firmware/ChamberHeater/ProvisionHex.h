#pragma once

#include "ProvisionFrame.h"

// The USB transport hex-encodes credential bytes, allowing embedded newlines
// in PEM data without confusing them with the line terminator.
class ProvisionHex {
public:
  enum class Result: uint8_t {MORE, COMPLETE, INVALID, TIMED_OUT};

  bool begin(ProvisionFrame::Kind kind, size_t length, uint32_t now) {
    high_ = -1;
    terminator_ = false;
    return frame_.begin(kind, length, now);
  }

  Result append(uint8_t byte, uint32_t now) {
    if (expire(now)) {
      return Result::TIMED_OUT;
    }
    if (terminator_) {
      // Exactly one newline must follow the declared number of decoded bytes.
      if (byte == '\n') {
        return Result::COMPLETE;
      }
      frame_.clear();
      return Result::INVALID;
    }
    const int value = byte >= '0' && byte <= '9' ? byte - '0' : byte >= 'a' && byte <= 'f' ? byte - 'a' + 10 : byte >= 'A' && byte <= 'F' ? byte - 'A' + 10 : -1;
    if (value < 0) {
      frame_.clear();
      return Result::INVALID;
    }
    if (high_ < 0) {
      high_ = value;
      return Result::MORE;
    }
    const auto result = frame_.append(static_cast<uint8_t>((high_ << 4) | value), now);
    high_ = -1;
    if (result == ProvisionFrame::Result::COMPLETE) {
      terminator_ = true;
      completedAt_ = now;
      return Result::MORE;
    }
    if (result == ProvisionFrame::Result::TIMED_OUT) {
      return Result::TIMED_OUT;
    }
    if (result == ProvisionFrame::Result::INVALID) {
      return Result::INVALID;
    }
    return Result::MORE;
  }

  bool expire(uint32_t now) {
    if (terminator_ && now - completedAt_ >= ProvisionFrame::kTimeoutMs) {
      clear();
      return true;
    }
    return frame_.expire(now);
  }

  ProvisionFrame &frame() {
    return frame_;
  }

  void clear() {
    frame_.clear();
    high_ = -1;
    terminator_ = false;
  }

private:
  ProvisionFrame frame_;
  uint32_t completedAt_ = 0;
  int high_ = -1;
  bool terminator_ = false;
};
