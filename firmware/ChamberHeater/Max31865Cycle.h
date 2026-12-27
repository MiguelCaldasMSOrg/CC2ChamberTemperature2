#pragma once

#include <stdint.h>

// Nonblocking diagnostic and conversion cycle for a PT1000, nominal 4.3k
// reference and input-filter time constant <=1ms. The I/O task can keep
// publishing liveness while the MAX31865 bias and conversions settle.
class Max31865Cycle {
public:
  static constexpr uint16_t kLowThreshold = 0x36de;  // -20°C, rounded down
  static constexpr uint16_t kHighThreshold = 0x5daa; // 150°C, rounded up
  static constexpr uint8_t kBase = 0x11;             // 3-wire, 50Hz
  static constexpr uint8_t kBias = 0x80;

  explicit Max31865Cycle(uint32_t now): nextSample_(now + 500) {
  }

  template <typename Hardware> void tick(uint32_t now, Hardware &hw) {
    switch (state_) {
      case State::IDLE:
        if (static_cast<int32_t>(now - nextSample_) < 0) {
          break;
        }
        // Read back thresholds so a configuration failure cannot masquerade
        // as a healthy measurement.
        hw.write(0x03, kHighThreshold >> 8);
        hw.write(0x04, kHighThreshold & 0xff);
        hw.write(0x05, kLowThreshold >> 8);
        hw.write(0x06, kLowThreshold & 0xff);
        if (hw.read16(0x03) != kHighThreshold || hw.read16(0x05) != kLowThreshold) {
          hw.write(0x00, kBase);
          hw.publish(0, 0xff);
          state_ = State::WAIT_DONE;
          break;
        }
        diagnostic_ = hw.read(0x07);
        // Publish new latched faults before clearing them for the next cycle.
        if (diagnostic_ & ~publishedFaults_) {
          hw.publish(0, diagnostic_);
          publishedFaults_ |= diagnostic_;
          state_ = State::WAIT_PRE_CLEAR;
        } else {
          beginBias(now, hw);
        }
        break;
      case State::WAIT_PRE_CLEAR:
        if (!hw.pending()) {
          beginBias(now, hw);
        }
        break;
      case State::BIAS:
        if (now - stageStart_ >= 15) {
          hw.write(0x00, kBase | kBias | 0x08);
          stageStart_ = now;
          state_ = State::FAULT_FIRST;
        }
        break;
      case State::FAULT_FIRST:
        if (now - stageStart_ >= 10) {
          hw.write(0x00, kBase | kBias | 0x0c);
          stageStart_ = now;
          state_ = State::FAULT_SECOND;
        }
        break;
      case State::FAULT_SECOND:
        if (now - stageStart_ < 10) {
          break;
        }
        // Fail closed if the automatic fault cycle does not finish in time.
        if (hw.read(0x00) & 0x0c) {
          if (now - stageStart_ >= 100) {
            finish(now, hw, 0, 0xff);
          }
          break;
        }
        diagnostic_ = hw.read(0x07);
        hw.write(0x00, kBase | kBias | 0x20);
        stageStart_ = now;
        state_ = State::CONVERSION;
        break;
      case State::CONVERSION:
        if (now - stageStart_ >= 75) {
          const uint16_t raw = hw.read16(0x01);
          const uint8_t fault = hw.read(0x07) | diagnostic_;
          finish(now, hw, raw, fault);
        }
        break;
      case State::WAIT_DONE:
        // Do not overwrite an unread sample; resume at a one-second cadence
        // without attempting a burst of catch-up conversions after a delay.
        if (!hw.pending()) {
          nextSample_ += 1000;
          if (static_cast<int32_t>(now - nextSample_) > 0) {
            nextSample_ = now + 1000;
          }
          state_ = State::IDLE;
        }
        break;
    }
  }

private:
  enum class State: uint8_t {IDLE, WAIT_PRE_CLEAR, BIAS, FAULT_FIRST, FAULT_SECOND, CONVERSION, WAIT_DONE};
  State state_ = State::IDLE;
  uint32_t nextSample_;
  uint32_t stageStart_ = 0;
  uint8_t diagnostic_ = 0;
  uint8_t publishedFaults_ = 0;

  template <typename Hardware> void beginBias(uint32_t now, Hardware &hw) {
    hw.write(0x00, kBase | kBias | 0x02);
    publishedFaults_ = 0;
    stageStart_ = now;
    state_ = State::BIAS;
  }

  template <typename Hardware> void finish(uint32_t, Hardware &hw, uint16_t raw, uint8_t fault) {
    hw.write(0x00, kBase);
    hw.publish(raw, fault);
    publishedFaults_ |= fault;
    state_ = State::WAIT_DONE;
  }
};
