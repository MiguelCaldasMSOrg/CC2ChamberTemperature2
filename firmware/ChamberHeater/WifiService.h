#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_https_server.h>
#include "RemoteBridge.h"
#include "BearerAuth.h"
#include "ProvisionStore.h"
#include "RadioPlacement.h"
#include "ControllerSnapshot.h"
#include "HttpApi.h"

#if (defined(CONFIG_MBEDTLS_DEBUG) && CONFIG_MBEDTLS_DEBUG) || (defined(CONFIG_LOG_MAXIMUM_LEVEL) && CONFIG_LOG_MAXIMUM_LEVEL > 1)
#error "Wi-Fi provisioning requires the supported error-only logging configuration"
#endif

class WifiService {
public:
  WifiService(RemoteBridge &bridge, ControllerSnapshotStore &snapshot): bridge_(bridge), snapshot_(snapshot) {
  }

  bool begin() {
    jobs_ = xQueueCreate(1, sizeof(Job));
    results_ = xQueueCreate(1, sizeof(bool));
    if (!jobs_ || !results_) {
      if (jobs_) {
        vQueueDelete(jobs_);
      }
      if (results_) {
        vQueueDelete(results_);
      }
      jobs_ = results_ = nullptr;
      return false;
    }
    if (xTaskCreatePinnedToCore(taskEntry, "wifi-manager", 6144, this, 1, nullptr, 1) == pdPASS) {
      return true;
    }
    vQueueDelete(jobs_);
    vQueueDelete(results_);
    jobs_ = results_ = nullptr;
    return false;
  }

  void setPowerAllowed(bool allowed) {
    portENTER_CRITICAL(&powerLock_);
    powerAllowed_ = allowed;
    portEXIT_CRITICAL(&powerLock_);
  }

  bool busy() const {
    return pending_;
  }

  bool save(ProvisionFrame &frame) {
    if (!frame.complete()) {
      return false;
    }
    return enqueue(&frame);
  }

  bool erase() {
    return enqueue(nullptr);
  }

  bool takeResult(bool &success) {
    if (!results_ || xQueueReceive(results_, &success, 0) != pdTRUE) {
      return false;
    }
    pending_ = false;
    return true;
  }

private:
  struct Job {
    ProvisionFrame *frame;
  };

  RemoteBridge &bridge_;
  ControllerSnapshotStore &snapshot_;
  QueueHandle_t jobs_ = nullptr;
  QueueHandle_t results_ = nullptr;
  bool pending_ = false;
  bool wifiInitialized_ = false;
  portMUX_TYPE powerLock_ = portMUX_INITIALIZER_UNLOCKED;
  bool powerAllowed_ = true;
  httpd_handle_t server_ = nullptr;
  char ssid_[33] = {};
  char password_[64] = {};
  uint8_t cert_[4097] = {};
  uint8_t key_[4097] = {};
  size_t certLen_ = 0;
  size_t keyLen_ = 0;
  BearerAuth auth_;

  bool powerAllowed() {
    portENTER_CRITICAL(&powerLock_);
    const bool allowed = powerAllowed_;
    portEXIT_CRITICAL(&powerLock_);
    return allowed;
  }

  bool enqueue(ProvisionFrame *frame) {
    // The frame remains owned by the caller until the worker reports a result;
    // only one provisioning operation may be in flight.
    if (!jobs_ || pending_) {
      return false;
    }
    const Job job = {frame};
    if (xQueueSend(jobs_, &job, 0) != pdTRUE) {
      return false;
    }
    pending_ = true;
    return true;
  }

  static void wipe(void *data, size_t length) {
    mbedtls_platform_zeroize(data, length);
  }

  void wipeCredentials() {
    wipe(ssid_, sizeof(ssid_));
    wipe(password_, sizeof(password_));
    wipe(cert_, sizeof(cert_));
    wipe(key_, sizeof(key_));
    auth_.clear();
    certLen_ = keyLen_ = 0;
  }

  static bool read(Preferences &prefs, const char *name, void *dst, size_t capacity, size_t &length) {
    length = prefs.getBytesLength(name);
    if (!length || length >= capacity || prefs.getBytes(name, dst, length) != length) {
      return false;
    }
    static_cast<uint8_t *>(dst)[length] = 0;
    return true;
  }

  bool loadCredentials() {
    Preferences prefs;
    if (!prefs.begin("chamber-net", true)) {
      return false;
    }
    uint8_t token[BearerAuth::kTokenSize + 1] = {};
    size_t ssidLen = 0;
    size_t passwordLen = 0;
    size_t tokenLen = 0;
    const bool ok = read(prefs, "ssid", ssid_, sizeof(ssid_), ssidLen) && read(prefs, "password", password_, sizeof(password_), passwordLen) && passwordLen >= 8 && read(prefs, "servercert", cert_, sizeof(cert_), certLen_) && read(prefs, "serverkey", key_, sizeof(key_), keyLen_) &&
                    read(prefs, "token", token, sizeof(token), tokenLen) && auth_.configure(token, tokenLen);
    wipe(token, sizeof(token));
    prefs.end();
    return ok;
  }

  static esp_err_t respond(httpd_req_t *req, const char *status, const char *text) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_sendstr(req, text);
  }

  static esp_err_t respondJson(httpd_req_t *req, const char *status, const char *json) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_sendstr(req, json);
  }

  static bool authorize(httpd_req_t *req, WifiService &self) {
    if (!self.powerAllowed()) {
      respond(req, "503 Service Unavailable", "ERR USB POWER ONLY");
      return false;
    }
    char authorization[8 + BearerAuth::kTokenSize] = {};
    const size_t length = httpd_req_get_hdr_value_len(req, "Authorization");
    const bool present = length == sizeof(authorization) - 1 && httpd_req_get_hdr_value_str(req, "Authorization", authorization, sizeof(authorization)) == ESP_OK;
    // Invalid/missing headers count toward the same lockout as wrong tokens.
    const auto authorized = self.auth_.checkAuthorization(present ? authorization : nullptr, present ? length : 0, millis());
    wipe(authorization, sizeof(authorization));
    if (authorized == BearerAuth::Result::ACCEPTED) {
      return true;
    }
    httpd_resp_set_hdr(req, "Connection", "close");
    respond(req, authorized == BearerAuth::Result::LOCKED ? "429 Too Many Requests" : "401 Unauthorized", "ERR AUTH");
    return false;
  }

  static bool readBody(httpd_req_t *req, char (&input)[RemoteBridge::kCommandSize]) {
    // Bound both body size and receive time so one client cannot occupy the
    // single HTTPS handler indefinitely.
    if (req->content_len <= 0 || static_cast<size_t>(req->content_len) >= sizeof(input)) {
      return false;
    }
    size_t received = 0;
    const uint32_t started = millis();
    while (received < static_cast<size_t>(req->content_len)) {
      if (millis() - started >= 2000) {
        return false;
      }
      const int n = httpd_req_recv(req, input + received, req->content_len - received);
      if (n <= 0) {
        return false;
      }
      received += static_cast<size_t>(n);
    }
    input[received] = '\0';
    return true;
  }

  static esp_err_t dispatch(httpd_req_t *req, WifiService &self, const char *command, size_t length, bool jsonResponse) {
    uint32_t id = 0;
    const auto result = self.bridge_.submit(0, command, length, true, millis(), 500, id);
    const char *status = "400 Bad Request";
    const char *error = "ERR COMMAND";
    if (result == RemoteBridge::Result::RATE_LIMITED) {
      status = "429 Too Many Requests";
      error = "ERR RATE";
    } else if (result == RemoteBridge::Result::BUSY) {
      status = "503 Service Unavailable";
      error = "ERR BUSY";
    } else if (result != RemoteBridge::Result::OK) {
      return jsonResponse ? respondJson(req, status, "{\"ok\":false,\"error\":\"ERR COMMAND\"}") : respond(req, status, error);
    }
    char reply[RemoteBridge::kReplySize];
    const uint32_t waitStart = millis();
    while (millis() - waitStart < 500) {
      const auto taken = self.bridge_.take(0, id, reply, sizeof(reply));
      if (taken == RemoteBridge::Result::OK) {
        if (!jsonResponse) {
          return respond(req, "200 OK", reply);
        }
        char body[RemoteBridge::kReplySize + 40];
        snprintf(body, sizeof(body), "{\"ok\":%s,\"result\":\"%s\"}", strncmp(reply, "OK", 2) == 0 ? "true" : "false", reply);
        return respondJson(req, "200 OK", body);
      }
      if (taken != RemoteBridge::Result::RUNNING) {
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(5));
    }
    // A timeout after claim has an unknown outcome: never imply the command
    // was cancelled if the controller may already have executed it.
    const auto cancelled = self.bridge_.cancel(0, id);
    const char *message = (cancelled == RemoteBridge::Result::RUNNING || cancelled == RemoteBridge::Result::COMPLETED) ? "ERR RESULT UNKNOWN" : "ERR TIMEOUT";
    return jsonResponse ? respondJson(req, "503 Service Unavailable", cancelled == RemoteBridge::Result::RUNNING || cancelled == RemoteBridge::Result::COMPLETED ? "{\"ok\":false,\"error\":\"ERR RESULT UNKNOWN\"}" : "{\"ok\":false,\"error\":\"ERR TIMEOUT\"}")
                        : respond(req, "503 Service Unavailable", message);
  }

  static esp_err_t command(httpd_req_t *req) {
    WifiService &self = *static_cast<WifiService *>(req->user_ctx);
    if (!authorize(req, self)) {
      return ESP_FAIL;
    }
    char input[RemoteBridge::kCommandSize];
    if (!readBody(req, input)) {
      return respond(req, "413 Payload Too Large", "ERR LENGTH");
    }
    return dispatch(req, self, input, strlen(input), false);
  }

  static const char *stateName(const ControllerSnapshot &value) {
    if (value.fault) {
      return "FAULT";
    }
    if (!value.enabled) {
      return "IDLE";
    }
    if (value.state == 2) {
      return "RUNNING";
    }
    return "STARTING";
  }

  static esp_err_t api(httpd_req_t *req) {
    WifiService &self = *static_cast<WifiService *>(req->user_ctx);
    if (!authorize(req, self)) {
      return ESP_FAIL;
    }
    if (req->method == HTTP_GET && !strcmp(req->uri, "/api/status")) {
      const ControllerSnapshot value = self.snapshot_.read();
      char json[320];
      char temperature[24];
      if (isfinite(value.temperature)) {
        snprintf(temperature, sizeof(temperature), "%.2f", value.temperature);
      } else {
        strcpy(temperature, "null");
      }
      snprintf(json, sizeof(json),
               "{\"state\":\"%s\",\"temperature\":%s,\"setpoint\":%.1f,"
               "\"output\":%.3f,\"faults\":%u,\"remote-enabled\":%s,"
               "\"uptime\":%llu,\"time-valid\":%s,\"utc\":\"%s\"}",
               stateName(value), temperature, value.setpoint, value.output, value.fault, self.auth_.configured() ? "true" : "false", static_cast<unsigned long long>(value.uptimeMs), value.utc[0] ? "true" : "false", value.utc);
      return respondJson(req, "200 OK", json);
    }
    if (req->method != HTTP_POST) {
      return respondJson(req, "405 Method Not Allowed", "{\"ok\":false,\"error\":\"METHOD\"}");
    }

    char commandText[RemoteBridge::kCommandSize] = {};
    size_t commandLength = 0;
    if (!strcmp(req->uri, "/api/setpoint")) {
      char body[RemoteBridge::kCommandSize];
      if (!readBody(req, body)) {
        return respondJson(req, "413 Payload Too Large", "{\"ok\":false,\"error\":\"LENGTH\"}");
      }
      if (!HttpApi::setpointCommand(body, strlen(body), commandText, sizeof(commandText))) {
        return respondJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"JSON\"}");
      }
      commandLength = strlen(commandText);
    } else if (!strcmp(req->uri, "/api/start")) {
      strcpy(commandText, "START");
      commandLength = 5;
    } else if (!strcmp(req->uri, "/api/stop")) {
      strcpy(commandText, "STOP");
      commandLength = 4;
    } else if (!strcmp(req->uri, "/api/reset")) {
      strcpy(commandText, "RESET");
      commandLength = 5;
    } else {
      return respondJson(req, "404 Not Found", "{\"ok\":false,\"error\":\"NOT FOUND\"}");
    }
    return dispatch(req, self, commandText, commandLength, true);
  }

  bool startServer() {
    httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
    cfg.servercert = cert_;
    cfg.servercert_len = certLen_ + 1;
    cfg.prvtkey_pem = key_;
    cfg.prvtkey_len = keyLen_ + 1;
    cfg.port_secure = 443;
    cfg.httpd.core_id = 1;
    cfg.httpd.task_priority = 1;
    cfg.httpd.max_open_sockets = 4;
    cfg.httpd.backlog_conn = 1;
    cfg.httpd.lru_purge_enable = true;
    cfg.httpd.max_req_hdr_len = 512;
    cfg.httpd.max_uri_len = 128;
    cfg.httpd.max_uri_handlers = 6;
    cfg.httpd.recv_wait_timeout = 1;
    cfg.httpd.send_wait_timeout = 1;
    cfg.tls_handshake_timeout_ms = 3000;
    if (httpd_ssl_start(&server_, &cfg) != ESP_OK) {
      return false;
    }

    const struct {
      const char *path;
      httpd_method_t method;
      esp_err_t (*handler)(httpd_req_t *);
    } routes[] = {
        {"/command", HTTP_POST, command}, {"/api/status", HTTP_GET, api}, {"/api/setpoint", HTTP_POST, api}, {"/api/start", HTTP_POST, api}, {"/api/stop", HTTP_POST, api}, {"/api/reset", HTTP_POST, api},
    };

    bool registered = true;
    for (const auto &route: routes) {
      httpd_uri_t uri = {};
      uri.uri = route.path;
      uri.method = route.method;
      uri.handler = route.handler;
      uri.user_ctx = this;
      if (httpd_register_uri_handler(server_, &uri) != ESP_OK) {
        registered = false;
        break;
      }
    }
    if (registered) {
      return true;
    }
    if (httpd_ssl_stop(server_) != ESP_OK) {
      Serial.println("ERROR: HTTPS stop failed");
      return false;
    }
    server_ = nullptr;
    return false;
  }

  bool stopServer() {
    if (!server_) {
      return true;
    }
    if (httpd_ssl_stop(server_) != ESP_OK) {
      Serial.println("ERROR: HTTPS stop failed");
      return false;
    }
    server_ = nullptr;
    return true;
  }

  bool processJob(const Job &job) {
    // Stop serving before replacing credentials, then erase in-memory copies.
    if (!stopServer()) {
      if (job.frame) {
        job.frame->clear();
      }
      return false;
    }
    if (wifiInitialized_) {
      WiFi.disconnect(true, true);
    }
    wipeCredentials();
    Preferences prefs;
    return job.frame ? ProvisionStore::save(prefs, *job.frame) : ProvisionStore::erase(prefs);
  }

  bool startNetwork(bool &retryable) {
    retryable = true;
    if (!powerAllowed()) {
      retryable = false;
      return false;
    }
    // Missing provisioning needs user action; connection failures can retry.
    if (!loadCredentials()) {
      wipeCredentials();
      Serial.println("WARN: Wi-Fi configuration incomplete");
      retryable = false;
      return false;
    }
    if (!Network.begin()) {
      Serial.println("ERROR: network initialization failed");
      wipeCredentials();
      return false;
    }
    if (!wifiInitialized_) {
      const esp_err_t initError = RadioPlacement::initWifi();
      if (initError != ESP_OK) {
        Serial.printf("ERROR: Wi-Fi initialization failed: %d\n", (int)initError);
        wipeCredentials();
        return false;
      }
      wifiInitialized_ = true;
    }
    if (!WiFi.mode(WIFI_STA)) {
      Serial.println("ERROR: Wi-Fi mode failed");
      wipeCredentials();
      return false;
    }
    RadioPlacement::reportTask("Wi-Fi", "wifi");
    WiFi.begin(ssid_, password_);
    wipe(ssid_, sizeof(ssid_));
    wipe(password_, sizeof(password_));
    const uint32_t started = millis();
    while (powerAllowed() && WiFi.status() != WL_CONNECTED && millis() - started < 30000) {
      vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!powerAllowed()) {
      WiFi.disconnect(true, true);
      WiFi.mode(WIFI_OFF);
      return false;
    }
    if (WiFi.status() != WL_CONNECTED || !startServer()) {
      Serial.println("ERROR: Wi-Fi or HTTPS startup failed");
      if (!server_) {
        WiFi.disconnect(true, true);
        wipeCredentials();
      }
      return false;
    }
    return true;
  }

  static void taskEntry(void *arg) {
    static_cast<WifiService *>(arg)->run();
  }

  void run() {
    WiFi.persistent(false);
    bool attemptStart = true;
    bool wasAllowed = true;
    bool radioStopped = false;
    uint32_t lastFailure = millis() - 5000;
    for (;;) {
      const bool allowed = powerAllowed();
      if (allowed != wasAllowed) {
        wasAllowed = allowed;
        if (allowed) {
          attemptStart = true;
          lastFailure = millis() - 5000;
          radioStopped = false;
        }
      }
      Job job;
      if (xQueueReceive(jobs_, &job, 0) == pdTRUE) {
        const bool success = processJob(job);
        if (!server_ && allowed) {
          attemptStart = true;
          lastFailure = millis() - 5000;
        }
        if (xQueueSend(results_, &success, 0) != pdTRUE) {
          Serial.println("ERROR: Wi-Fi provisioning result lost");
        }
      }
      if (!allowed) {
        if (server_ && !stopServer()) {
          vTaskDelay(pdMS_TO_TICKS(1000));
          continue;
        }
        if (!radioStopped) {
          if (wifiInitialized_) {
            WiFi.disconnect(true, true);
            WiFi.mode(WIFI_OFF);
          }
          radioStopped = true;
        }
        attemptStart = false;
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      radioStopped = false;
      if (server_ && WiFi.status() != WL_CONNECTED) {
        Serial.println("ERROR: Wi-Fi connection lost");
        if (stopServer()) {
          WiFi.disconnect(true, true);
          wipeCredentials();
          attemptStart = true;
          lastFailure = millis();
        } else {
          vTaskDelay(pdMS_TO_TICKS(1000));
        }
      }
      if (!server_ && attemptStart && millis() - lastFailure >= 5000) {
        attemptStart = false;
        bool retryable = false;
        if (!startNetwork(retryable)) {
          lastFailure = millis();
          attemptStart = retryable;
        }
      }
      vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
};
