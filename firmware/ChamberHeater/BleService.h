#pragma once

#include <Arduino.h>
#include <esp_random.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <host/ble_hs.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_store.h>
#include <host/ble_sm.h>
#include <host/ble_hs_mbuf.h>
#include <host/util/util.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
#include <mbedtls/platform_util.h>
#include "BleCommandFramer.h"
#include "BlePairingGate.h"
#include "RadioPlacement.h"
#include "RemoteBridge.h"

#if !defined(CONFIG_LOG_MAXIMUM_LEVEL) || CONFIG_LOG_MAXIMUM_LEVEL > 1
// Avoid verbose stack logging while passkeys and pairing data are in use.
#error "BLE pairing requires the supported error-only logging configuration"
#endif

extern "C" void ble_store_config_init(void);

class BleService {
public:
  explicit BleService(RemoteBridge &bridge): bridge_(bridge) {
  }

  bool begin() {
    messages_ = xQueueCreate(2, sizeof(Message));
    if (!messages_) {
      return false;
    }
    if (xTaskCreatePinnedToCore(workerEntry, "ble-worker", 6144, this, 2, nullptr, 1) == pdPASS) {
      return true;
    }
    vQueueDelete(messages_);
    messages_ = nullptr;
    return false;
  }

  bool openPairing(uint32_t now) {
    portENTER_CRITICAL(&lock_);
    const bool ready = ready_ && !blocked_;
    if (ready) {
      pairing_.open(now);
      passkeyVisible_ = false;
    }
    portEXIT_CRITICAL(&lock_);
    return ready;
  }

  bool pairingDisplay(uint32_t now, uint32_t &passkey, bool &showPasskey) {
    portENTER_CRITICAL(&lock_);
    const bool open = pairing_.isOpen(now);
    showPasskey = open && passkeyVisible_;
    passkey = passkey_;
    portEXIT_CRITICAL(&lock_);
    return open;
  }

  bool eraseBonds() {
    portENTER_CRITICAL(&lock_);
    const bool accepted = ready_ && !erasePending_ && !eraseScheduled_ && !eraseResultReady_;
    const uint32_t id = accepted ? pendingId_ : 0;
    if (accepted) {
      // Stop accepting commands before scheduling bond deletion on the BLE
      // host; a request already running may still have executed.
      blocked_ = true;
      pendingId_ = 0;
      pairing_.close();
      passkeyVisible_ = false;
      erasePending_ = true;
    }
    portEXIT_CRITICAL(&lock_);
    if (id) {
      bridge_.cancel(1, id);
    }
    return accepted;
  }

  bool takeEraseResult(bool &success) {
    portENTER_CRITICAL(&lock_);
    const bool available = eraseResultReady_;
    if (available) {
      success = eraseSucceeded_;
      eraseResultReady_ = false;
    }
    portEXIT_CRITICAL(&lock_);
    return available;
  }

private:
  struct Message {
    uint32_t generation;
    uint16_t connection;
    char text[RemoteBridge::kReplySize];
  };

  inline static BleService *instance_ = nullptr;
  RemoteBridge &bridge_;
  QueueHandle_t messages_ = nullptr;
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  BlePairingGate pairing_;
  BleCommandFramer framer_;
  ble_npl_event notifyEvent_ = {};
  ble_npl_event eraseEvent_ = {};
  uint16_t connection_ = BlePairingGate::kNoConnection;
  uint16_t txHandle_ = 0;
  uint32_t generation_ = 0;
  uint32_t pendingId_ = 0;
  uint32_t pendingAt_ = 0;
  uint32_t passkey_ = 0;
  bool ready_ = false;
  bool advertising_ = false;
  bool notifyScheduled_ = false;
  bool subscribed_ = false;
  bool passkeyVisible_ = false;
  bool blocked_ = false;
  bool erasePending_ = false;
  bool eraseScheduled_ = false;
  bool eraseResultReady_ = false;
  bool eraseSucceeded_ = false;
  uint8_t addressType_ = 0;
  ble_uuid128_t serviceUuid_ = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
  ble_uuid128_t rxUuid_ = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
  ble_uuid128_t txUuid_ = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);
  ble_gatt_chr_def characteristics_[3] = {};
  ble_gatt_svc_def services_[2] = {};

  static void hostEntry(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
  }

  static void sync() {
    BleService *self = instance_;
    uint8_t type = 0;
    int err = ble_hs_util_ensure_addr(0);
    if (err == 0) {
      err = ble_hs_id_infer_auto(0, &type);
    }
    if (err != 0) {
      Serial.printf("ERROR: BLE address initialization: %d\n", err);
      return;
    }
    portENTER_CRITICAL(&self->lock_);
    self->addressType_ = type;
    self->ready_ = true;
    portEXIT_CRITICAL(&self->lock_);
  }

  static void reset(int reason) {
    BleService *self = instance_;
    portENTER_CRITICAL(&self->lock_);
    self->ready_ = false;
    self->advertising_ = false;
    self->pairing_.close();
    self->passkeyVisible_ = false;
    const uint32_t pending = self->pendingId_;
    self->pendingId_ = 0;
    self->connection_ = BlePairingGate::kNoConnection;
    self->subscribed_ = false;
    portEXIT_CRITICAL(&self->lock_);
    if (pending) {
      self->bridge_.cancel(1, pending);
    }
    Serial.printf("ERROR: BLE host reset: %d\n", reason);
  }

  static int rejectStoreOverflow(ble_store_status_event *, void *) {
    return BLE_HS_ENOMEM;
  }

  bool initialize() {
    if (instance_) {
      return false;
    }
    instance_ = this;
    const esp_err_t err = RadioPlacement::initBle();
    if (err != ESP_OK) {
      Serial.printf("ERROR: BLE initialization: %d\n", (int)err);
      return false;
    }
    ble_hs_cfg.reset_cb = reset;
    ble_hs_cfg.sync_cb = sync;
    // Require authenticated LE Secure Connections and a displayed passkey;
    // characteristic permissions below additionally require encrypted access.
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_sc_only = 1;
    ble_hs_cfg.sm_sec_lvl = 4;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_store_config_init();
    ble_hs_cfg.store_status_cb = rejectStoreOverflow;
    if (ble_svc_gap_device_name_set("Chamber heater") != 0) {
      return false;
    }
    characteristics_[0].uuid = &rxUuid_.u;
    characteristics_[0].access_cb = access;
    characteristics_[0].arg = this;
    characteristics_[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN;
    characteristics_[0].min_key_size = 16;
    characteristics_[1].uuid = &txUuid_.u;
    characteristics_[1].access_cb = access;
    characteristics_[1].arg = this;
    characteristics_[1].flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC | BLE_GATT_CHR_F_NOTIFY_INDICATE_AUTHEN;
    characteristics_[1].min_key_size = 16;
    characteristics_[1].val_handle = &txHandle_;
    services_[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    services_[0].uuid = &serviceUuid_.u;
    services_[0].characteristics = characteristics_;
    if (ble_gatts_count_cfg(services_) != 0 || ble_gatts_add_svcs(services_) != 0) {
      return false;
    }
    ble_npl_event_init(&notifyEvent_, notify, this);
    ble_npl_event_init(&eraseEvent_, erase, this);
    if (!notifyEvent_.event || !eraseEvent_.event) {
      return false;
    }
    TaskHandle_t host = nullptr;
    return RadioPlacement::startBleHost(hostEntry, this, &host);
  }

  bool authorized(uint16_t connection) {
    portENTER_CRITICAL(&lock_);
    const bool active = !blocked_ && connection_ == connection;
    portEXIT_CRITICAL(&lock_);
    if (!active) {
      return false;
    }
    ble_gap_conn_desc desc = {};
    if (ble_gap_conn_find(connection, &desc) != 0) {
      return false;
    }
    ble_store_key_sec key = {};
    key.peer_addr = desc.peer_id_addr;
    ble_store_value_sec bond = {};
    // Check both the current link and the stored bond, including its original
    // security properties, on every access rather than trusting connection alone.
    const bool stored = ble_store_read_peer_sec(&key, &bond) == 0;
    const bool allowed = stored && bond.authenticated && BlePairingGate::authorized(desc.sec_state.encrypted, desc.sec_state.authenticated, desc.sec_state.bonded, bond.sc, desc.sec_state.key_size) && bond.key_size == 16;
    mbedtls_platform_zeroize(&bond, sizeof(bond));
    return allowed;
  }

  static void terminate(uint16_t connection) {
    const int err = ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    if (err != 0) {
      Serial.printf("ERROR: BLE disconnect: %d\n", err);
    }
  }

  void enqueueMessage(uint16_t connection, uint32_t generation, const char *text) {
    Message message = {};
    message.connection = connection;
    message.generation = generation;
    snprintf(message.text, sizeof(message.text), "%s", text);
    if (xQueueSend(messages_, &message, 0) != pdTRUE) {
      Serial.println("WARN: BLE response queue full");
    }
  }

  void submitLine(uint16_t connection, const char *line) {
    portENTER_CRITICAL(&lock_);
    const uint32_t generation = generation_;
    const bool busy = pendingId_ != 0;
    portEXIT_CRITICAL(&lock_);
    if (busy) {
      enqueueMessage(connection, generation, "ERR BUSY");
      return;
    }
    uint32_t id = 0;
    const auto result = bridge_.submit(1, line, strlen(line), true, millis(), 500, id);
    if (result != RemoteBridge::Result::OK) {
      const char *error = result == RemoteBridge::Result::RATE_LIMITED ? "ERR RATE" : result == RemoteBridge::Result::BUSY ? "ERR BUSY" : "ERR COMMAND";
      enqueueMessage(connection, generation, error);
      return;
    }
    portENTER_CRITICAL(&lock_);
    pendingId_ = id;
    pendingAt_ = millis();
    portEXIT_CRITICAL(&lock_);
  }

  static int access(uint16_t connection, uint16_t, ble_gatt_access_ctxt *ctxt, void *arg) {
    BleService *self = static_cast<BleService *>(arg);
    if (!self || ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
      return BLE_ATT_ERR_UNLIKELY;
    }
    if (!self->authorized(connection)) {
      return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    portENTER_CRITICAL(&self->lock_);
    const bool active = self->connection_ == connection && self->subscribed_;
    portEXIT_CRITICAL(&self->lock_);
    if (!active) {
      return BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    const size_t length = OS_MBUF_PKTLEN(ctxt->om);
    if (!length || length > BleCommandFramer::kCapacity) {
      self->framer_.reset();
      return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint8_t bytes[BleCommandFramer::kCapacity];
    if (os_mbuf_copydata(ctxt->om, 0, length, bytes) != 0) {
      return BLE_ATT_ERR_UNLIKELY;
    }
    for (size_t i = 0; i < length; ++i) {
      const auto result = self->framer_.append(bytes[i]);
      if (result == BleCommandFramer::Result::LINE) {
        self->submitLine(connection, self->framer_.line());
      } else if (result == BleCommandFramer::Result::INVALID) {
        self->enqueueMessage(connection, self->generation_, "ERR LINE");
      }
    }
    return 0;
  }

  static int gap(ble_gap_event *event, void *arg) {
    BleService *self = static_cast<BleService *>(arg);
    if (event->type == BLE_GAP_EVENT_CONNECT) {
      portENTER_CRITICAL(&self->lock_);
      self->advertising_ = false;
      const bool accepted = event->connect.status == 0 && self->connection_ == BlePairingGate::kNoConnection;
      if (accepted) {
        self->connection_ = event->connect.conn_handle;
        // Generation distinguishes reused connection handles from prior peers.
        if (++self->generation_ == 0) {
          ++self->generation_;
        }
        self->subscribed_ = false;
      }
      portEXIT_CRITICAL(&self->lock_);
      if (accepted) {
        self->framer_.reset();
        const int err = ble_gap_security_initiate(event->connect.conn_handle);
        if (err != 0 && err != BLE_HS_EALREADY) {
          Serial.printf("ERROR: BLE security initiation: %d\n", err);
          terminate(event->connect.conn_handle);
        }
      } else if (event->connect.status == 0) {
        terminate(event->connect.conn_handle);
      }
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT) {
      portENTER_CRITICAL(&self->lock_);
      const bool current = self->connection_ == event->disconnect.conn.conn_handle;
      const uint32_t id = current ? self->pendingId_ : 0;
      if (current) {
        self->pendingId_ = 0;
        self->connection_ = BlePairingGate::kNoConnection;
        self->subscribed_ = self->passkeyVisible_ = false;
        if (!self->erasePending_ && !self->eraseScheduled_) {
          self->blocked_ = false;
        }
        self->pairing_.disconnect(event->disconnect.conn.conn_handle);
      }
      portEXIT_CRITICAL(&self->lock_);
      if (id) {
        self->bridge_.cancel(1, id);
      }
      if (current) {
        self->framer_.reset();
      }
    } else if (event->type == BLE_GAP_EVENT_SUBSCRIBE) {
      if (event->subscribe.attr_handle == self->txHandle_) {
        portENTER_CRITICAL(&self->lock_);
        if (event->subscribe.conn_handle == self->connection_) {
          self->subscribed_ = event->subscribe.cur_notify;
        }
        portEXIT_CRITICAL(&self->lock_);
      }
    } else if (event->type == BLE_GAP_EVENT_PASSKEY_ACTION) {
      const uint16_t connection = event->passkey.conn_handle;
      const uint32_t now = millis();
      const uint32_t value = esp_random() % 1000000UL;
      portENTER_CRITICAL(&self->lock_);
      const bool allowed = !self->blocked_ && self->connection_ == connection && event->passkey.params.action == BLE_SM_IOACT_DISP && self->pairing_.beginPairing(connection, now);
      if (allowed) {
        self->passkey_ = value;
        self->passkeyVisible_ = true;
      }
      portEXIT_CRITICAL(&self->lock_);
      if (!allowed) {
        terminate(connection);
      } else {
        ble_sm_io io = {};
        io.action = BLE_SM_IOACT_DISP;
        io.passkey = value;
        const int err = ble_sm_inject_io(connection, &io);
        if (err != 0) {
          Serial.printf("ERROR: BLE pairing response: %d\n", err);
          terminate(connection);
        }
      }
    } else if (event->type == BLE_GAP_EVENT_ENC_CHANGE) {
      portENTER_CRITICAL(&self->lock_);
      const bool current = self->connection_ == event->enc_change.conn_handle;
      if (current) {
        self->passkeyVisible_ = false;
        self->pairing_.close();
      }
      portEXIT_CRITICAL(&self->lock_);
      if (current && event->enc_change.status != 0) {
        terminate(event->enc_change.conn_handle);
      }
    } else if (event->type == BLE_GAP_EVENT_REPEAT_PAIRING) {
      return BLE_GAP_REPEAT_PAIRING_IGNORE;
    } else if (event->type == BLE_GAP_EVENT_ADV_COMPLETE) {
      portENTER_CRITICAL(&self->lock_);
      self->advertising_ = false;
      portEXIT_CRITICAL(&self->lock_);
    }
    return 0;
  }

  bool advertise() {
    ble_hs_adv_fields fields = {};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &serviceUuid_;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    if (ble_gap_adv_set_fields(&fields) != 0) {
      return false;
    }
    ble_hs_adv_fields response = {};
    static const char name[] = "Chamber heater";
    response.name = reinterpret_cast<const uint8_t *>(name);
    response.name_len = sizeof(name) - 1;
    response.name_is_complete = 1;
    if (ble_gap_adv_rsp_set_fields(&response) != 0) {
      return false;
    }
    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    return ble_gap_adv_start(addressType_, nullptr, BLE_HS_FOREVER, &params, gap, this) == 0;
  }

  static void notify(ble_npl_event *event) {
    BleService *self = static_cast<BleService *>(ble_npl_event_get_arg(event));
    Message message;
    if (xQueueReceive(self->messages_, &message, 0) == pdTRUE) {
      portENTER_CRITICAL(&self->lock_);
      const bool current = self->connection_ == message.connection && self->generation_ == message.generation && self->subscribed_;
      portEXIT_CRITICAL(&self->lock_);
      // Discard stale replies after disconnect/reconnect and recheck security
      // at send time, not only when the command was received.
      if (current && self->authorized(message.connection)) {
        char line[RemoteBridge::kReplySize + 1];
        const int length = snprintf(line, sizeof(line), "%s\n", message.text);
        const uint16_t mtu = ble_att_mtu(message.connection);
        const size_t chunk = mtu > 3 ? mtu - 3 : 20;
        for (size_t offset = 0; length > 0 && offset < static_cast<size_t>(length);) {
          const size_t count = min(chunk, static_cast<size_t>(length) - offset);
          os_mbuf *data = ble_hs_mbuf_from_flat(line + offset, count);
          if (!data || ble_gatts_notify_custom(message.connection, self->txHandle_, data) != 0) {
            Serial.println("WARN: BLE notification dropped");
            break;
          }
          offset += count;
        }
      }
    }
    portENTER_CRITICAL(&self->lock_);
    self->notifyScheduled_ = false;
    portEXIT_CRITICAL(&self->lock_);
  }

  static void erase(ble_npl_event *event) {
    BleService *self = static_cast<BleService *>(ble_npl_event_get_arg(event));
    portENTER_CRITICAL(&self->lock_);
    const uint16_t connection = self->connection_;
    portEXIT_CRITICAL(&self->lock_);
    const int disconnectResult = connection == BlePairingGate::kNoConnection ? 0 : ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    const bool success = disconnectResult == 0 && ble_store_clear() == 0;
    portENTER_CRITICAL(&self->lock_);
    self->eraseScheduled_ = false;
    self->eraseSucceeded_ = success;
    self->eraseResultReady_ = true;
    if (connection == BlePairingGate::kNoConnection) {
      self->blocked_ = false;
    }
    portEXIT_CRITICAL(&self->lock_);
  }

  void pollBridge() {
    uint32_t id;
    uint32_t started;
    uint32_t generation;
    uint16_t connection;
    portENTER_CRITICAL(&lock_);
    id = pendingId_;
    started = pendingAt_;
    generation = generation_;
    connection = connection_;
    portEXIT_CRITICAL(&lock_);
    if (!id) {
      return;
    }
    char reply[RemoteBridge::kReplySize];
    const auto result = bridge_.take(1, id, reply, sizeof(reply));
    if (result == RemoteBridge::Result::RUNNING && millis() - started < 500) {
      return;
    }
    // Timeout cannot prove a command did not run once claimed by the loop.
    const auto cancelled = result == RemoteBridge::Result::RUNNING ? bridge_.cancel(1, id) : RemoteBridge::Result::NOT_FOUND;
    portENTER_CRITICAL(&lock_);
    const bool current = pendingId_ == id && generation_ == generation && connection_ == connection;
    if (pendingId_ == id) {
      pendingId_ = 0;
    }
    portEXIT_CRITICAL(&lock_);
    if (!current) {
      return;
    }
    enqueueMessage(connection, generation, result == RemoteBridge::Result::OK ? reply : (cancelled == RemoteBridge::Result::RUNNING || cancelled == RemoteBridge::Result::COMPLETED) ? "ERR RESULT UNKNOWN" : "ERR TIMEOUT");
  }

  static void workerEntry(void *arg) {
    static_cast<BleService *>(arg)->run();
  }

  void run() {
    if (!initialize()) {
      Serial.println("ERROR: BLE service initialization failed");
      vTaskDelete(nullptr);
      return;
    }
    uint32_t lastAdvertise = millis() - 5000;
    for (;;) {
      const uint32_t now = millis();
      const bool messagesWaiting = uxQueueMessagesWaiting(messages_) != 0;
      portENTER_CRITICAL(&lock_);
      const bool advertiseNow = ready_ && !advertising_ && connection_ == BlePairingGate::kNoConnection && now - lastAdvertise >= 5000;
      if (advertiseNow) {
        advertising_ = true;
      }
      const bool schedule = ready_ && !notifyScheduled_ && messagesWaiting;
      if (schedule) {
        notifyScheduled_ = true;
      }
      const bool eraseNow = ready_ && erasePending_ && !eraseScheduled_;
      if (eraseNow) {
        erasePending_ = false;
        eraseScheduled_ = true;
      }
      portEXIT_CRITICAL(&lock_);
      if (advertiseNow) {
        lastAdvertise = now;
        if (!advertise()) {
          portENTER_CRITICAL(&lock_);
          advertising_ = false;
          portEXIT_CRITICAL(&lock_);
          Serial.println("ERROR: BLE advertising failed");
        }
      }
      pollBridge();
      if (schedule) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &notifyEvent_);
      }
      if (eraseNow) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &eraseEvent_);
      }
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
};
