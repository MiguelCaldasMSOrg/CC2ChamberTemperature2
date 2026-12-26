#pragma once

#include <stdint.h>

class Heartbeat {
 public:
  struct Output { bool heartbeat; bool relay; };

  Output update(uint64_t nowUs, uint32_t loopMs, bool loopSeen,
                uint32_t ioMs, bool ioSeen, bool heat, bool relay, bool failed) {
    const uint32_t nowMs = static_cast<uint32_t>(nowUs / 1000);
    const bool healthy = !failed && loopSeen && ioSeen &&
                         nowMs - loopMs < 500 && nowMs - ioMs < 20;
    if (!healthy || !heat) {
      level_ = false;
      lastEdgeUs_ = nowUs;
    } else if (nowUs - lastEdgeUs_ >= 1000) {
      level_ = !level_;
      lastEdgeUs_ = nowUs;
    }
    return { level_, healthy && heat && relay };
  }

 private:
  bool level_ = false;
  uint64_t lastEdgeUs_ = 0;
};
