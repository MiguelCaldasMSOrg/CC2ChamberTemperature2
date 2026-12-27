#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// One length-bounded credential at a time; the deadline covers the entire
// frame, not each byte. Incomplete or invalid data is wiped before reuse.
class ProvisionFrame {
public:
  static constexpr size_t kCapacity = 4096;
  static constexpr uint32_t kTimeoutMs = 30000;
  enum class Kind: uint8_t {SSID, PASSWORD, SERVER_CERT, SERVER_KEY, TOKEN};
  enum class Result: uint8_t {MORE, COMPLETE, INVALID, TIMED_OUT};

  bool begin(Kind kind, size_t length, uint32_t now) {
    clear();
    if (kind > Kind::TOKEN) {
      return false;
    }
    const size_t limit = kind == Kind::SSID ? 32 : kind == Kind::PASSWORD ? 63 : kind == Kind::TOKEN ? 64 : kCapacity;
    const size_t minimum = kind == Kind::PASSWORD ? 8 : kind == Kind::TOKEN ? 64 : 1;
    if (length < minimum || length > limit) {
      return false;
    }
    kind_ = kind;
    expected_ = length;
    started_ = now;
    active_ = true;
    return true;
  }

  Result append(uint8_t byte, uint32_t now) {
    if (!active_) {
      return Result::INVALID;
    }
    if (now - started_ >= kTimeoutMs) {
      clear();
      return Result::TIMED_OUT;
    }
    if (byte == 0 || (kind_ == Kind::PASSWORD && (byte < 32 || byte > 126)) || (kind_ == Kind::TOKEN && !((byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f')))) {
      clear();
      return Result::INVALID;
    }
    bytes_[used_++] = byte;
    if (used_ != expected_) {
      return Result::MORE;
    }
    active_ = false;
    complete_ = true;
    return Result::COMPLETE;
  }

  bool expire(uint32_t now) {
    if (!active_ || now - started_ < kTimeoutMs) {
      return false;
    }
    clear();
    return true;
  }

  bool active() const {
    return active_;
  }

  bool complete() const {
    return complete_;
  }

  Kind kind() const {
    return kind_;
  }

  const uint8_t *data() const {
    return bytes_;
  }

  size_t size() const {
    return used_;
  }

  void clear() {
    // Use volatile writes so clearing sensitive frame bytes is not optimized away.
    volatile uint8_t *p = bytes_;
    for (size_t i = 0; i < sizeof(bytes_); ++i) {
      p[i] = 0;
    }
    used_ = expected_ = 0;
    active_ = complete_ = false;
  }

private:
  uint8_t bytes_[kCapacity] = {};
  size_t used_ = 0;
  size_t expected_ = 0;
  uint32_t started_ = 0;
  Kind kind_ = Kind::SSID;
  bool active_ = false;
  bool complete_ = false;
};
