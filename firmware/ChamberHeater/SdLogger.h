#pragma once
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

// The control loop queues complete rows without waiting for card I/O. The
// worker shares the display's SPI bus, so a stalled transaction can still
// affect display responsiveness and supervision.
class SdLogger {
public:
  bool begin(int cs, SPIClass &spi) {
    cs_ = cs;
    spi_ = &spi;
    queue_ = xQueueCreate(8, sizeof(Row));
    if (!queue_) {
      return false;
    }
    if (xTaskCreatePinnedToCore(taskEntry, "sd-logger", 4096, this, 1, nullptr, 1) == pdPASS) {
      return true;
    }
    vQueueDelete(queue_);
    queue_ = nullptr;
    return false;
  }

  bool ready() {
    portENTER_CRITICAL(&lock_);
    const bool ready = ready_;
    portEXIT_CRITICAL(&lock_);
    return ready;
  }

  bool append(const char *line) {
    if (!queue_ || !ready() || strlen(line) >= sizeof(Row::text)) {
      return false;
    }
    Row row = {};
    strcpy(row.text, line);
    return xQueueSend(queue_, &row, 0) == pdTRUE;
  }

private:
  struct Row {
    char text[128];
  };

  QueueHandle_t queue_ = nullptr;
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  bool ready_ = false;
  int cs_ = -1;
  SPIClass *spi_ = nullptr;

  void setReady(bool value) {
    portENTER_CRITICAL(&lock_);
    ready_ = value;
    portEXIT_CRITICAL(&lock_);
  }

  static void taskEntry(void *context) {
    static_cast<SdLogger *>(context)->run();
  }

  void run() {
    if (!SD.begin(cs_, *spi_, 20000000)) {
      Serial.println("WARN: SD initialization failed");
      vTaskDelete(nullptr);
      return;
    }
    File file = SD.open("/chamber-v2.csv", FILE_APPEND);
    if (!file) {
      Serial.println("ERROR: SD log open failed");
      vTaskDelete(nullptr);
      return;
    }
    constexpr char header[] = "ms,utc,tempC,set,duty,load,fault";
    // Keep a single header when appending across restarts.
    const bool headerOk = file.size() != 0 || file.println(header) >= sizeof(header);
    file.close();
    if (!headerOk) {
      Serial.println("ERROR: SD log header failed");
      vTaskDelete(nullptr);
      return;
    }
    setReady(true);
    for (;;) {
      Row row;
      if (xQueueReceive(queue_, &row, portMAX_DELAY) != pdTRUE) {
        continue;
      }
      file = SD.open("/chamber-v2.csv", FILE_APPEND);
      if (!file || file.println(row.text) < strlen(row.text) + 1) {
        // Stop advertising the logger as ready after an incomplete write.
        setReady(false);
        Serial.println("ERROR: SD log write failed");
        if (file) {
          file.close();
        }
        vTaskDelete(nullptr);
        return;
      }
      file.close();
    }
  }
};
