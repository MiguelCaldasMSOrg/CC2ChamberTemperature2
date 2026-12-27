#pragma once
#include <stdint.h>

// Associate wall time with monotonic time and expire it after 24 hours.
// Plausible age and epoch checks do not authenticate the time source.
class TimeValidity {
public:
  static constexpr uint64_t kMaxAgeUs = 24ULL * 60 * 60 * 1000000;
  static constexpr int64_t kEarliestEpoch = 1577836800;
  static constexpr int64_t kLatestEpoch = 4102444800;

  bool synchronize(int64_t epochUs, uint64_t monotonicUs) {
    if (epochUs < kEarliestEpoch * 1000000LL || epochUs >= kLatestEpoch * 1000000LL) {
      valid_ = false;
      return false;
    }
    epochUs_ = epochUs;
    monotonicUs_ = monotonicUs;
    valid_ = true;
    return true;
  }

  bool utcSeconds(uint64_t monotonicUs, int64_t &seconds) const {
    if (!valid_ || monotonicUs < monotonicUs_ || monotonicUs - monotonicUs_ > kMaxAgeUs) {
      return false;
    }
    seconds = (epochUs_ + static_cast<int64_t>(monotonicUs - monotonicUs_)) / 1000000;
    return true;
  }

  uint64_t deadlineUs() const {
    return valid_ ? monotonicUs_ + kMaxAgeUs : 0;
  }

  void invalidate() {
    valid_ = false;
  }

private:
  bool valid_ = false;
  int64_t epochUs_ = 0;
  uint64_t monotonicUs_ = 0;
};
