#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace SntpReply {
inline uint32_t read32(const uint8_t *p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

inline bool decode(const uint8_t *packet, size_t length, const uint8_t nonce[8], int64_t &unixUs) {
  // Match the request's transmit field against the reply's originate field
  // and reject unsynchronized or malformed replies. SNTP is not authenticated.
  if (length < 48 || (packet[0] >> 6) == 3 || (packet[0] & 7) != 4 || ((packet[0] >> 3) & 7) < 3 || ((packet[0] >> 3) & 7) > 4 || packet[1] == 0 || packet[1] > 15 || memcmp(packet + 24, nonce, 8)) {
    return false;
  }
  const uint32_t seconds = read32(packet + 40);
  const uint32_t fraction = read32(packet + 44);
  if (!seconds && !fraction) {
    return false;
  }
  // Interpret the 32-bit NTP seconds field across its 2036 era rollover.
  const int64_t unixSeconds = seconds >= 2208988800UL ? static_cast<int64_t>(seconds) - 2208988800LL : static_cast<int64_t>(seconds) + 2085978496LL;
  unixUs = unixSeconds * 1000000LL + ((static_cast<uint64_t>(fraction) * 1000000ULL) >> 32);
  return true;
}
}
