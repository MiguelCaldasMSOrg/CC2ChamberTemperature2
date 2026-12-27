#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern "C" {
#include <mbedtls/constant_time.h>
}
#include <mbedtls/platform_util.h>

// Confine all access to the HTTPS server task. Tokens are provisioned as
// 64 lowercase hexadecimal characters; comparisons use fixed-length
// constant-time equality rather than exposing the matching prefix.
class BearerAuth {
public:
  static constexpr size_t kTokenSize = 64;
  static constexpr uint32_t kLockoutMs = 30000;
  enum class Result: uint8_t {ACCEPTED, REJECTED, LOCKED, UNPROVISIONED};

  ~BearerAuth() {
    clear();
  }

  BearerAuth() = default;

  BearerAuth(const BearerAuth &) = delete;

  BearerAuth &operator=(const BearerAuth &) = delete;

  bool configure(const uint8_t *token, size_t length) {
    clear();
    if (!token || length != kTokenSize) {
      return false;
    }
    for (size_t i = 0; i < length; ++i) {
      if (!((token[i] >= '0' && token[i] <= '9') || (token[i] >= 'a' && token[i] <= 'f'))) {
        return false;
      }
    }
    memcpy(token_, token, sizeof(token_));
    configured_ = true;
    return true;
  }

  void clear() {
    mbedtls_platform_zeroize(token_, sizeof(token_));
    configured_ = false;
    failures_ = 0;
    locked_ = false;
    lockedAt_ = 0;
  }

  bool configured() const {
    return configured_;
  }

  Result check(const char *candidate, size_t length, uint32_t now) {
    if (!configured_) {
      return Result::UNPROVISIONED;
    }
    // Failed attempts are shared across clients and impose a temporary lockout.
    if (locked_) {
      if (now - lockedAt_ < kLockoutMs) {
        return Result::LOCKED;
      }
      locked_ = false;
      failures_ = 0;
    }
    const bool match = candidate && length == kTokenSize && mbedtls_ct_memcmp(token_, candidate, kTokenSize) == 0;
    if (match) {
      failures_ = 0;
      return Result::ACCEPTED;
    }
    if (++failures_ >= 5) {
      locked_ = true;
      lockedAt_ = now;
    }
    return Result::REJECTED;
  }

  Result checkAuthorization(const char *value, size_t length, uint32_t now) {
    static constexpr char prefix[] = "Bearer ";
    constexpr size_t prefixSize = sizeof(prefix) - 1;
    if (!value || length != prefixSize + kTokenSize || memcmp(value, prefix, prefixSize) != 0) {
      return check(nullptr, 0, now);
    }
    return check(value + prefixSize, kTokenSize, now);
  }

private:
  uint8_t token_[kTokenSize] = {};
  uint32_t lockedAt_ = 0;
  uint8_t failures_ = 0;
  bool configured_ = false;
  bool locked_ = false;
};
