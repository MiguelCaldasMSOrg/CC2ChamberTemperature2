#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Each transport owns one bounded slot and must verify its peer before
// submitting. Only the controller loop claims and executes requests, so remote
// workers never bypass its state transitions or safety checks.
class RemoteBridge {
public:
  static constexpr size_t kCommandSize = 96;
  static constexpr size_t kReplySize = 160;
  static constexpr size_t kTransports = 2;
  enum class Result: uint8_t {OK, UNAUTHORIZED, INVALID, BUSY, RATE_LIMITED, NOT_FOUND, RUNNING, COMPLETED};

  struct Request {
    uint32_t id;
    uint8_t transport;
    char command[kCommandSize];
  };

  Result submit(uint8_t transport, const char *command, size_t length, bool authenticated, uint32_t now, uint32_t lifetime, uint32_t &id) {
    if (!authenticated) {
      return Result::UNAUTHORIZED;
    }
    if (transport >= kTransports || !command || !length || length >= kCommandSize || !lifetime || lifetime >= 0x80000000UL) {
      return Result::INVALID;
    }
    for (size_t i = 0; i < length; ++i) {
      if (command[i] < 32 || command[i] > 126) {
        return Result::INVALID;
      }
    }
    portENTER_CRITICAL(&lock_);
    Slot &slot = slots_[transport];
    if (slot.state != State::FREE) {
      portEXIT_CRITICAL(&lock_);
      return Result::BUSY;
    }
    // STOP bypasses the per-transport rate limit, but not a busy slot.
    const bool stop = length == 4 && memcmp(command, "STOP", 4) == 0;
    if (!stop && slot.hasAccepted && now - slot.lastAccepted < 250) {
      portEXIT_CRITICAL(&lock_);
      return Result::RATE_LIMITED;
    }
    if (++nextId_ == 0) {
      ++nextId_;
    }
    id = nextId_;
    slot.id = id;
    slot.deadline = now + lifetime;
    memcpy(slot.command, command, length);
    slot.command[length] = '\0';
    slot.lastAccepted = now;
    slot.hasAccepted = true;
    slot.state = State::WAITING;
    portEXIT_CRITICAL(&lock_);
    return Result::OK;
  }

  bool claim(uint32_t now, Request &request) {
    portENTER_CRITICAL(&lock_);
    for (size_t i = 0; i < kTransports; ++i) {
      Slot &slot = slots_[i];
      if (slot.state != State::WAITING) {
        continue;
      }
      // Expired requests that have not begun must not execute later.
      if (static_cast<int32_t>(now - slot.deadline) >= 0) {
        slot.state = State::FREE;
        continue;
      }
      request.id = slot.id;
      request.transport = static_cast<uint8_t>(i);
      memcpy(request.command, slot.command, sizeof(request.command));
      slot.state = State::RUNNING;
      portEXIT_CRITICAL(&lock_);
      return true;
    }
    portEXIT_CRITICAL(&lock_);
    return false;
  }

  void complete(const Request &request, const char *reply) {
    if (request.transport >= kTransports || !reply) {
      return;
    }
    portENTER_CRITICAL(&lock_);
    Slot &slot = slots_[request.transport];
    if (slot.id == request.id) {
      if (slot.state == State::ABANDONED) {
        slot.state = State::FREE;
      } else if (slot.state == State::RUNNING) {
        strncpy(slot.reply, reply, sizeof(slot.reply) - 1);
        slot.reply[sizeof(slot.reply) - 1] = '\0';
        slot.state = State::DONE;
      }
    }
    portEXIT_CRITICAL(&lock_);
  }

  Result take(uint8_t transport, uint32_t id, char *reply, size_t capacity) {
    if (transport >= kTransports || !reply || capacity < kReplySize) {
      return Result::INVALID;
    }
    portENTER_CRITICAL(&lock_);
    Slot &slot = slots_[transport];
    Result result = Result::NOT_FOUND;
    if (slot.id == id && slot.state == State::DONE) {
      memcpy(reply, slot.reply, kReplySize);
      slot.state = State::FREE;
      result = Result::OK;
    } else if (slot.id == id && (slot.state == State::WAITING || slot.state == State::RUNNING)) {
      result = Result::RUNNING;
    }
    portEXIT_CRITICAL(&lock_);
    return result;
  }

  Result cancel(uint8_t transport, uint32_t id) {
    if (transport >= kTransports) {
      return Result::INVALID;
    }
    portENTER_CRITICAL(&lock_);
    Slot &slot = slots_[transport];
    Result result = Result::NOT_FOUND;
    // A running command cannot be undone. Retain the slot until completion so
    // its eventual result cannot be delivered to a different request.
    if (slot.id == id && slot.state == State::RUNNING) {
      slot.state = State::ABANDONED;
      result = Result::RUNNING;
    } else if (slot.id == id && slot.state == State::DONE) {
      slot.state = State::FREE;
      result = Result::COMPLETED;
    } else if (slot.id == id && slot.state == State::WAITING) {
      slot.state = State::FREE;
      result = Result::OK;
    }
    portEXIT_CRITICAL(&lock_);
    return result;
  }

private:
  enum class State: uint8_t {FREE, WAITING, RUNNING, ABANDONED, DONE};

  struct Slot {
    uint32_t id = 0;
    uint32_t deadline = 0;
    uint32_t lastAccepted = 0;
    char command[kCommandSize] = {};
    char reply[kReplySize] = {};
    State state = State::FREE;
    bool hasAccepted = false;
  };

  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  Slot slots_[kTransports];
  uint32_t nextId_ = 0;
};
