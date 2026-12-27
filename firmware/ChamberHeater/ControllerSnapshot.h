#pragma once

#include <stdint.h>

struct ControllerSnapshot {
  float temperature;
  float setpoint;
  float output;
  uint64_t uptimeMs;
  uint8_t load;
  uint8_t enabled;
  uint8_t fault;
  uint8_t state;
  char utc[21];
};

// Publish one coherent controller-loop snapshot for the HTTPS worker; readers
// must not assemble status from controller variables across task boundaries.
class ControllerSnapshotStore {
public:
  void publish(const ControllerSnapshot &snapshot) {
    portENTER_CRITICAL(&lock_);
    value_ = snapshot;
    portEXIT_CRITICAL(&lock_);
  }

  ControllerSnapshot read() {
    ControllerSnapshot result;
    portENTER_CRITICAL(&lock_);
    result = value_;
    portEXIT_CRITICAL(&lock_);
    return result;
  }

private:
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  ControllerSnapshot value_ = {};
};
