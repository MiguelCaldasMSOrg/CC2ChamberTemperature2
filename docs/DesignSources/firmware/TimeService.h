#pragma once
#include <Arduino.h>
#include <esp_timer.h>
#include <time.h>
#include "TimeValidity.h"
#include <WiFi.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <unistd.h>
#include "SntpReply.h"

#ifndef CHAMBER_TIMEZONE
#define CHAMBER_TIMEZONE "WET0WEST,M3.5.0/1,M10.5.0"
#endif

class TimeService {
 public:
  bool begin() {
    return xTaskCreatePinnedToCore(taskEntry, "time-worker", 4096, this, 1, nullptr, 1) == pdPASS;
  }
  void utc(char (&output)[21]) {
    portENTER_CRITICAL(&lock_);
    const uint64_t published = publishedUs_, deadline = deadlineUs_;
    const int64_t publishedSeconds = publishedSeconds_;
    memcpy(output, utc_, sizeof(utc_));
    portEXIT_CRITICAL(&lock_);
    const uint64_t now = static_cast<uint64_t>(esp_timer_get_time());
    if (!published || now < published || now - published > 2000000 || now > deadline) {
      output[0] = '\0';
      return;
    }
    timeval systemTime;
    const int64_t expected = publishedSeconds + static_cast<int64_t>((now - published) / 1000000);
    if (gettimeofday(&systemTime, nullptr) != 0 ||
        systemTime.tv_sec < expected - 2 || systemTime.tv_sec > expected + 2) output[0] = '\0';
  }
 private:
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  char utc_[21] = {};
  uint64_t publishedUs_ = 0, deadlineUs_ = 0;
  int64_t publishedSeconds_ = 0;
  TimeValidity validity_;
  static void taskEntry(void* context) { static_cast<TimeService*>(context)->run(); }

  bool query(const char* hostname) {
    addrinfo hints = {}, *addresses = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(hostname, "123", &hints, &addresses) != 0) return false;
    const int fd = socket(addresses->ai_family, addresses->ai_socktype, addresses->ai_protocol);
    if (fd < 0) { freeaddrinfo(addresses); return false; }
    timeval timeout = {1, 0};
    const bool configured = setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0 &&
        connect(fd, addresses->ai_addr, addresses->ai_addrlen) == 0;
    freeaddrinfo(addresses);
    if (!configured) { close(fd); return false; }
    uint8_t request[48] = {}, response[48] = {};
    request[0] = 0x23;
    esp_fill_random(request + 40, 8);
    const uint64_t start = static_cast<uint64_t>(esp_timer_get_time());
    const bool sent = send(fd, request, sizeof(request), 0) == sizeof(request);
    const int received = sent ? recv(fd, response, sizeof(response), 0) : -1;
    const uint64_t end = static_cast<uint64_t>(esp_timer_get_time());
    close(fd);
    int64_t epochUs;
    if (!connected() || end < start || end - start > 3000000 || received < 0 ||
        !SntpReply::decode(response, static_cast<size_t>(received), request + 40, epochUs)) return false;
    epochUs += static_cast<int64_t>((end - start) / 2);
    TimeValidity candidate;
    if (!candidate.synchronize(epochUs, end)) return false;
    timeval corrected = {static_cast<time_t>(epochUs / 1000000),
                         static_cast<suseconds_t>(epochUs % 1000000)};
    if (settimeofday(&corrected, nullptr) != 0) return false;
    validity_ = candidate;
    return true;
  }
  static bool connected() { return WiFi.status() == WL_CONNECTED; }
  void run() {
    if (setenv("TZ", CHAMBER_TIMEZONE, 1) != 0) Serial.println("ERROR: timezone configuration failed");
    else tzset();
    uint64_t nextAttempt = 0;
    bool wasConnected = false;
    for (;;) {
      uint64_t now = static_cast<uint64_t>(esp_timer_get_time());
      const bool online = connected();
      if (online && !wasConnected) nextAttempt = 0;
      wasConnected = online;
      if (online && now >= nextAttempt) {
        const bool synced = query("pool.ntp.org") || query("time.cloudflare.com");
        now = static_cast<uint64_t>(esp_timer_get_time());
        nextAttempt = now + (synced ? 3600000000ULL : 60000000ULL);
        if (!synced) Serial.println("WARN: SNTP synchronization failed");
      }
      char buffer[21] = {};
      int64_t seconds;
      if (validity_.utcSeconds(now, seconds)) {
        timeval systemTime;
        if (gettimeofday(&systemTime, nullptr) != 0 ||
            systemTime.tv_sec < seconds - 2 || systemTime.tv_sec > seconds + 2) {
          validity_.invalidate();
          nextAttempt = 0;
          Serial.println("WARN: clock changed outside SNTP; timestamp invalid");
        } else {
          const time_t stamp = static_cast<time_t>(seconds);
          struct tm utc;
          if (gmtime_r(&stamp, &utc))
            strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
        }
      }
      portENTER_CRITICAL(&lock_);
      memcpy(utc_, buffer, sizeof(utc_));
      publishedUs_ = now;
      deadlineUs_ = validity_.deadlineUs();
      publishedSeconds_ = buffer[0] ? seconds : 0;
      portEXIT_CRITICAL(&lock_);
      vTaskDelay(pdMS_TO_TICKS(250));
    }
  }
};
