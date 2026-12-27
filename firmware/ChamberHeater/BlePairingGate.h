#pragma once

#include <stdint.h>

// New pairing requires a locally opened, time-limited window and is bound to
// one connection. An existing bond still has to satisfy the authorization
// checks when it reconnects.
class BlePairingGate {
public:
  static constexpr uint32_t kWindowMs = 60000;
  static constexpr uint16_t kNoConnection = 0xffff;

  void open(uint32_t now) {
    opened_ = now;
    open_ = true;
    pairing_ = kNoConnection;
  }

  void close() {
    open_ = false;
    pairing_ = kNoConnection;
  }

  bool isOpen(uint32_t now) const {
    return open_ && now - opened_ < kWindowMs;
  }

  bool beginPairing(uint16_t connection, uint32_t now) {
    if (connection == kNoConnection || !isOpen(now) || (pairing_ != kNoConnection && pairing_ != connection)) {
      return false;
    }
    pairing_ = connection;
    return true;
  }

  bool pairingAllowed(uint16_t connection, uint32_t now) const {
    return connection != kNoConnection && isOpen(now) && pairing_ == connection;
  }

  void disconnect(uint16_t connection) {
    if (pairing_ == connection) {
      pairing_ = kNoConnection;
    }
  }

  static bool authorized(bool encrypted, bool authenticated, bool bonded, bool secureConnection, uint8_t keySize) {
    return encrypted && authenticated && bonded && secureConnection && keySize == 16;
  }

private:
  uint32_t opened_ = 0;
  uint16_t pairing_ = kNoConnection;
  bool open_ = false;
};
