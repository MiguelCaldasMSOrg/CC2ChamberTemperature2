/*
  Chamber heater controller - firmware
  Display/MCU board: Waveshare ESP32-S3-Touch-LCD-2 (ESP32-S3R8, ST7789T3 240x320, CST816D touch), no camera
  Load switch: hybrid relay + triac (the single locked design)
  =====================================================================================

  Wiring to the board's two 14-pin headers (P1/P2 numbering of the Waveshare schematic;
  Waveshare's pin graphic numbers them 28..15 and 1..14 - check against the board):
     P1.14  5V      <- +5V from the control board, through D8 (1N5819)
     P1.13  GND
     P2.1   3V3     -> MAX31865 module VIN
     P2.7   GPIO15  -> RELAY     (R7 1k -> Q3 base; R8 10k pull-down)
     P2.12  GPIO9   -> HEARTBEAT (500 Hz square wave -> charge pump -> Q1 -> triac opto)
     P2.10  GPIO12  -> MAX31865 CLK   (hardware SPI, SPI3/HSPI host)
     P2.9   GPIO11  -> MAX31865 SDI
     P2.8   GPIO13  <- MAX31865 SDO
     P2.11  GPIO14  -> MAX31865 CS
     P2.2   GND
  Free header GPIOs (camera not fitted): 2, 4, 6, 7, 8, 10, 16, 17, 21. Not used: 18 (charge status on V2),
  19/20 (USB - flashing), 43/44 (UART0), 47/48 (on-board I2C).

  On-board, fixed:
     LCD ST7789T3 on SPI: SCK 39, MOSI 38, MISO 40, DC 42, CS 45, no reset line, backlight GPIO1
     microSD on the SAME SPI bus: CS 41
     Touch CST816D at 0x15 on I2C SDA 48 / SCL 47 (shared with the QMI8658 IMU), INT 46 (not used)

  Arduino IDE: ESP32S3 Dev Module, Flash 16MB, PSRAM OPI PSRAM, Flash Mode QIO,
  Partition 16M Flash (3MB APP/9.9MB FATFS), USB Mode Hardware CDC and JTAG, USB CDC On Boot Enabled.
  Arduino-ESP32 3.3.12, GFX Library for Arduino 1.7.0 and LVGL 9.2.2.
  The display uses Arduino_HWSPI on the standard SPI object so the SD library can share the bus.

  Safety status:
   - The heartbeat interlock is not proven single-fault tolerant or to have a bounded
     shutdown time. Relay feedback and independent thermal protection are unverified.
   - Do not energise the mains design before qualified review and remediation.
   - Do not connect a USB host while external power is applied.
*/

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <FS.h>
#include <SD.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <Arduino_GFX_Library.h>
#include <stdlib.h>
#include <string.h>
#include "Heartbeat.h"
#include "Max31865Cycle.h"
#include "TouchGuard.h"
#include "UiAction.h"
#ifndef CHAMBER_HOST_TEST
#include <lvgl.h>
#include "RemoteBridge.h"
#include "RadioPlacement.h"
#include "ControllerSnapshot.h"
#include "WifiService.h"
#include "ProvisionHex.h"
#include "BleService.h"
#include "TimeService.h"
#include "SdLogger.h"
#endif

// ================================================================ pins / addresses
constexpr int PIN_RELAY = 15;
constexpr int PIN_HB = 9;
constexpr int RTD_SCK = 12;
constexpr int RTD_MOSI = 11;
constexpr int RTD_MISO = 13;
constexpr int RTD_CS = 14;
constexpr int I2C_SDA = 48;
constexpr int I2C_SCL = 47;
constexpr int LCD_SCK = 39;
constexpr int LCD_MOSI = 38;
constexpr int LCD_MISO = 40;
constexpr int LCD_DC = 42;
constexpr int LCD_CS = 45;
constexpr int LCD_BL = 1;
constexpr int SD_CS = 41; // shares SCK/MOSI/MISO with the LCD
constexpr uint8_t TP_ADDR = 0x15;

// Touch orientation for the landscape UI (rotation 1). Flip these if touches land wrongly.
constexpr bool TP_SWAP_XY = true;
constexpr bool TP_INV_X = false;
constexpr bool TP_INV_Y = true;
constexpr int SCR_W = 320;
constexpr int SCR_H = 240;

// ================================================================ sensor / limits / timing
constexpr float RREF = 4300.0f; // nominal reference resistor; measure before calibration
constexpr float R0 = 1000.0f;   // PT1000
constexpr float SET_MIN = 20.0f;
constexpr float SET_MAX = 90.0f;
constexpr float T_TRIP = 95.0f; // software trip; TCO1 is not yet qualified
constexpr float T_PLAUS_LO = -20.0f;
constexpr float T_PLAUS_HI = 150.0f;

constexpr uint32_t SAMPLE_MS = 1000;
constexpr uint32_t UI_MS = 250;
constexpr uint32_t LOG_MS = 10000;
constexpr uint32_t WDT_TIMEOUT_S = 8;
constexpr uint32_t HB_HALF_US = 1000; // heartbeat: 500 Hz square wave
constexpr uint32_t WINDOW_MS = 20000;
constexpr uint32_t MIN_ON_MS = 1000;
constexpr uint32_t TRIAC_LEAD_MS = 60;
constexpr uint32_t RELAY_RELEASE_MS = 60;
constexpr uint32_t TRIAC_ONLY_MAX_MS = 500;
constexpr float RUNAWAY_DUTY = 0.80f;
constexpr float RUNAWAY_MIN_RISE = 2.0f;
constexpr uint32_t RUNAWAY_PERIOD_MS = 10UL * 60UL * 1000UL;

// ================================================================ objects / state
Arduino_DataBus *lcdBus = new Arduino_HWSPI(LCD_DC, LCD_CS, LCD_SCK, LCD_MOSI, LCD_MISO, &SPI, true /* shared with SD */);
Arduino_GFX *gfx = new Arduino_ST7789(lcdBus, GFX_NOT_DEFINED, 1 /* rotation: landscape */, true /* IPS */, 240, 320);
SPIClass rtdSpi(HSPI); // second SPI host, owned by the io task only
const SPISettings RTD_SPI(1000000, MSBFIRST, SPI_MODE1);
Preferences prefs;

struct Pid {
  float kp = 8.0f;
  float ki = 0.02f;
  float kd = 0.0f;
  float integ = 0.0f;
  float lastT = NAN;
} pid;
enum class Fault: uint8_t {NONE, SENSOR, OVERTEMP, RUNAWAY, SWITCH, SYSTEM};

float setpoint = 45.0f;
float tempC = NAN;
float duty = 0.0f;
bool enabled = false;
bool sdOk = false;
// No validated 2-inch power-path status circuit or pin is assigned yet.
bool externalPowerVerified = false;
#ifndef CHAMBER_HOST_TEST
RemoteBridge remoteBridge;
ControllerSnapshotStore controllerSnapshot;
WifiService wifiService(remoteBridge, controllerSnapshot);
BleService bleService(remoteBridge);
TimeService timeService;
SdLogger sdLogger;
ProvisionHex provisionHex;
bool provisioningInput = false;
#endif
Fault fault = Fault::NONE;
uint32_t windowStart = 0;
uint32_t lastUi = 0;
uint32_t lastLog = 0;
uint8_t sensorErrCount = 0;
bool sensorValid = false;
float lastValidTempC = NAN;
uint32_t lastValidSensorMs = 0;
uint32_t runawayT0 = 0;
float runawayStartT = NAN;
bool runawayArmed = false;

// The timer alone drives the outputs during normal operation. The loop requests
// heat/relay states, while both the loop and sensor task publish liveness under
// outputLock; a stale producer must not leave the timer feeding the interlock.
volatile bool wantHeat = false; // heartbeat on (= triac opto on)
volatile bool wantRelay = false;
volatile uint32_t loopAliveMs = 0;
uint32_t ioAliveMs = 0;
bool loopSeen = false;
bool ioSeen = false;
bool healthTimeoutPending = false;
portMUX_TYPE outputLock = portMUX_INITIALIZER_UNLOCKED;
Heartbeat heartbeat;
esp_timer_handle_t heartbeatTimer = nullptr;
bool heartbeatTimerRunning = false;
volatile float rtdOhm = NAN;
volatile uint8_t rtdFaultReg = 0;
volatile bool rtdFaultBit = false;
portMUX_TYPE sensorLock = portMUX_INITIALIZER_UNLOCKED;
bool rtdPending = false;
volatile bool systemFailure = false;
bool loopWdtRegistered = false;

void markLoopAlive(uint32_t now) {
  portENTER_CRITICAL(&outputLock);
  loopAliveMs = now;
  loopSeen = true;
  portEXIT_CRITICAL(&outputLock);
}

void setHeatDemand(bool value) {
  portENTER_CRITICAL(&outputLock);
  wantHeat = value;
  // Deassert immediately instead of waiting for the next timer callback.
  if (!value) {
    gpio_set_level(static_cast<gpio_num_t>(PIN_HB), 0);
    gpio_set_level(static_cast<gpio_num_t>(PIN_RELAY), 0);
  }
  portEXIT_CRITICAL(&outputLock);
}

void setRelayDemand(bool value) {
  portENTER_CRITICAL(&outputLock);
  wantRelay = value;
  if (!value) {
    gpio_set_level(static_cast<gpio_num_t>(PIN_RELAY), 0);
  }
  portEXIT_CRITICAL(&outputLock);
}

void heartbeatCallback(void *) {
  portENTER_CRITICAL(&outputLock);
  const uint64_t now = static_cast<uint64_t>(esp_timer_get_time());
  const uint32_t nowMs = static_cast<uint32_t>(now / 1000);
  // Latch loss of either task while heating; a later heartbeat is not a reset.
  // The actual hardware shutdown time and single-fault behavior are unverified.
  if (wantHeat && (!loopSeen || !ioSeen || nowMs - loopAliveMs >= 500 || nowMs - ioAliveMs >= 20)) {
    systemFailure = true;
    healthTimeoutPending = true;
    wantHeat = false;
    wantRelay = false;
  }
  const Heartbeat::Output output = heartbeat.update(now, loopAliveMs, loopSeen, ioAliveMs, ioSeen, wantHeat, wantRelay, systemFailure);
  gpio_set_level(static_cast<gpio_num_t>(PIN_HB), output.heartbeat);
  gpio_set_level(static_cast<gpio_num_t>(PIN_RELAY), output.relay);
  portEXIT_CRITICAL(&outputLock);
}

void failSystem(const char *operation, esp_err_t error) {
  // Preserve the fault and drive both outputs low before potentially blocking
  // on timer shutdown or diagnostics.
  portENTER_CRITICAL(&outputLock);
  systemFailure = true;
  wantRelay = false;
  wantHeat = false;
  const bool stopTimer = heartbeatTimerRunning;
  heartbeatTimerRunning = false;
  gpio_set_level(static_cast<gpio_num_t>(PIN_RELAY), 0);
  gpio_set_level(static_cast<gpio_num_t>(PIN_HB), 0);
  portEXIT_CRITICAL(&outputLock);
  if (stopTimer) {
    const esp_err_t stopError = esp_timer_stop(heartbeatTimer);
    if (stopError != ESP_OK) {
      Serial.printf("ERROR: heartbeat timer stop (%s)\n", esp_err_to_name(stopError));
    }
  }
  Serial.printf("ERROR: %s (%s); heating disabled\n", operation, esp_err_to_name(error));
}

// ================================================================ MAX31865 (hardware SPI, io task)
void maxWrite(uint8_t reg, uint8_t v) {
  rtdSpi.beginTransaction(RTD_SPI);
  digitalWrite(RTD_CS, LOW);
  rtdSpi.transfer(reg | 0x80);
  rtdSpi.transfer(v);
  digitalWrite(RTD_CS, HIGH);
  rtdSpi.endTransaction();
}

uint8_t maxRead(uint8_t reg) {
  rtdSpi.beginTransaction(RTD_SPI);
  digitalWrite(RTD_CS, LOW);
  rtdSpi.transfer(reg & 0x7F);
  uint8_t v = rtdSpi.transfer(0xFF);
  digitalWrite(RTD_CS, HIGH);
  rtdSpi.endTransaction();
  return v;
}

uint16_t maxRead16(uint8_t reg) {
  rtdSpi.beginTransaction(RTD_SPI);
  digitalWrite(RTD_CS, LOW);
  rtdSpi.transfer(reg & 0x7F);
  uint16_t v = rtdSpi.transfer(0xFF) << 8;
  v |= rtdSpi.transfer(0xFF);
  digitalWrite(RTD_CS, HIGH);
  rtdSpi.endTransaction();
  return v;
}

// ================================================================ io task (core 0)
struct SensorHardware {
  void write(uint8_t reg, uint8_t value) {
    maxWrite(reg, value);
  }

  uint8_t read(uint8_t reg) {
    return maxRead(reg);
  }

  uint16_t read16(uint8_t reg) {
    return maxRead16(reg);
  }

  bool pending() {
    portENTER_CRITICAL(&sensorLock);
    const bool result = rtdPending;
    portEXIT_CRITICAL(&sensorLock);
    return result;
  }

  void publish(uint16_t raw, uint8_t faultStatus) {
    portENTER_CRITICAL(&sensorLock);
    const bool occupied = rtdPending;
    // A single unread slot makes loss of sensor samples visible instead of
    // silently replacing a measurement or diagnostic the control loop needs.
    if (!occupied) {
      rtdFaultBit = raw & 1;
      rtdFaultReg = faultStatus;
      rtdOhm = (float)(raw >> 1) * RREF / 32768.0f;
      rtdPending = true;
    }
    portEXIT_CRITICAL(&sensorLock);
    if (occupied) {
      failSystem("sensor publication collision", ESP_ERR_INVALID_STATE);
    }
  }
};

// MAX31865 is owned by this task; the supervised timer owns the outputs.
void ioTask(void *) {
  esp_err_t err = esp_task_wdt_add(NULL);
  if (err != ESP_OK) {
    failSystem("I/O watchdog registration", err);
    vTaskDelete(NULL);
    return;
  }
  Max31865Cycle cycle(millis());
  SensorHardware sensor;
  for (;;) {
    err = esp_task_wdt_reset();
    if (err != ESP_OK) {
      failSystem("I/O watchdog reset", err);
      vTaskDelete(NULL);
      return;
    }
    const uint32_t now = millis();
    portENTER_CRITICAL(&outputLock);
    ioAliveMs = now;
    ioSeen = true;
    portEXIT_CRITICAL(&outputLock);
    cycle.tick(now, sensor);
    vTaskDelay(1);
  }
}

// PT1000 resistance -> temperature (Callendar-Van Dusen, T >= 0 degC branch)
float rtdToC(float r) {
  const float A = 3.9083e-3f;
  const float B = -5.775e-7f;
  const float disc = A * A - 4.0f * B * (1.0f - r / R0);
  if (disc < 0) {
    return NAN;
  }
  return (-A + sqrtf(disc)) / (2.0f * B);
}

// ================================================================ load switch sequencing
// ON : triac (heartbeat) -> wait TRIAC_LEAD_MS -> relay.   OFF: relay -> wait -> triac.
// The intended relay return passes through Q1; single-fault operation is not established.
enum class Sw: uint8_t {OFF, STARTING, ON, RELEASING};
Sw swState = Sw::OFF;
uint32_t swT0 = 0;
bool loadIsOn = false;

void loadForceOff() {
  // Drop the relay first, then allow its release interval before removing the
  // triac demand; keep loop supervision alive during this bounded wait.
  setRelayDemand(false);
  if (swState != Sw::OFF) {
    const uint32_t t = millis();
    while (millis() - t < RELAY_RELEASE_MS) {
      markLoopAlive(millis());
      delay(5);
    }
  }
  setHeatDemand(false);
  swState = Sw::OFF;
  loadIsOn = false;
}

void loadUpdate(bool want) {
  const uint32_t now = millis();
  // A prolonged transition could leave the triac carrying the full load.
  if ((swState == Sw::STARTING || swState == Sw::RELEASING) && now - swT0 > TRIAC_ONLY_MAX_MS) {
    setRelayDemand(false);
    setHeatDemand(false);
    swState = Sw::OFF;
    loadIsOn = false;
    if (fault == Fault::NONE) {
      fault = Fault::SWITCH;
    }
    return;
  }
  switch (swState) {
    case Sw::OFF:
      if (want) {
        setHeatDemand(true);
        swT0 = now;
        swState = Sw::STARTING;
      }
      break;
    case Sw::STARTING:
      if (!want) {
        setHeatDemand(false);
        swState = Sw::OFF;
      } else if (now - swT0 >= TRIAC_LEAD_MS) {
        setRelayDemand(true);
        swState = Sw::ON;
      }
      break;
    case Sw::ON:
      if (!want) {
        setRelayDemand(false);
        swT0 = now;
        swState = Sw::RELEASING;
      }
      break;
    case Sw::RELEASING:
      if (want) {
        setRelayDemand(true);
        swState = Sw::ON;
      } else if (now - swT0 >= RELAY_RELEASE_MS) {
        setHeatDemand(false);
        swState = Sw::OFF;
      }
      break;
  }
  loadIsOn = swState != Sw::OFF;
}

const char *loadText() {
  return swState == Sw::ON ? "(relay)" : (swState == Sw::OFF ? "" : "(triac)");
}

// ================================================================ touch (CST816D)
bool tpPresent = false;

void touchProbe() {
  Wire.beginTransmission(TP_ADDR);
  tpPresent = (Wire.endTransmission() == 0);
  if (tpPresent) {
    Wire.beginTransmission(TP_ADDR);
    Wire.write(0xFE);
    Wire.write(0x01);
    Wire.endTransmission();
  } // no auto-sleep
}

void touchBegin() {
  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  touchProbe();
}

// CST816D: 0x02 finger count, 0x03..0x06 X_H, X_L, Y_H, Y_L (native portrait 240x320)
TouchStatus touchRead(int16_t &x, int16_t &y) {
  static uint32_t lastProbe = 0;
  if (!tpPresent) { // the chip may sleep at power-up: retry every 2 s
    if (millis() - lastProbe > 2000) {
      lastProbe = millis();
      touchProbe();
    }
    return TouchStatus::ERROR;
  }
  Wire.beginTransmission(TP_ADDR);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) {
    return TouchStatus::ERROR;
  }
  if (Wire.requestFrom((int)TP_ADDR, 5) != 5) {
    return TouchStatus::ERROR;
  }
  uint8_t b[5];
  for (auto &v: b) {
    v = Wire.read();
  }
  if ((b[0] & 0x0F) == 0) {
    return TouchStatus::RELEASED;
  }
  if ((b[0] & 0x0F) > 1) {
    return TouchStatus::ERROR;
  }
  const int16_t rx = ((b[1] & 0x0F) << 8) | b[2];
  const int16_t ry = ((b[3] & 0x0F) << 8) | b[4];
  int16_t sx = TP_SWAP_XY ? ry : rx;
  int16_t sy = TP_SWAP_XY ? rx : ry;
  if (TP_INV_X) {
    sx = (SCR_W - 1) - sx;
  }
  if (TP_INV_Y) {
    sy = (SCR_H - 1) - sy;
  }
  x = constrain(sx, 0, SCR_W - 1);
  y = constrain(sy, 0, SCR_H - 1);
  return TouchStatus::PRESSED;
}

// ================================================================ control
float pidStep(float t, float dt) {
  const float err = setpoint - t;
  float d = 0.0f;
  if (!isnan(pid.lastT)) {
    d = -(t - pid.lastT) / dt;
  }
  pid.lastT = t;
  const float p = pid.kp * err;
  float out = p + pid.integ + pid.kd * d;
  // Do not wind the integral farther into saturation; derivative on
  // measurement avoids a derivative kick when the setpoint changes.
  const bool satHi = out >= 100.0f && err > 0;
  const bool satLo = out <= 0.0f && err < 0;
  if (!satHi && !satLo) {
    pid.integ += pid.ki * err * dt;
    pid.integ = constrain(pid.integ, 0.0f, 100.0f);
  }
  out = p + pid.integ + pid.kd * d;
  return constrain(out, 0.0f, 100.0f) / 100.0f;
}

bool windowOutput(uint32_t now) {
  // Advance by whole windows so a delayed loop does not accumulate drift.
  // Suppress pulses shorter than MIN_ON_MS at either end of the range.
  if (now - windowStart >= WINDOW_MS) {
    windowStart += WINDOW_MS * ((now - windowStart) / WINDOW_MS);
  }
  uint32_t onMs = (uint32_t)(duty * WINDOW_MS);
  if (onMs < MIN_ON_MS) {
    onMs = 0;
  }
  if (onMs > WINDOW_MS - MIN_ON_MS) {
    onMs = WINDOW_MS;
  }
  return (now - windowStart) < onMs;
}

void checkRunaway(uint32_t now) {
  // This detects insufficient rise under sustained high demand, not every
  // possible thermal runaway or an independent overtemperature condition.
  if (!enabled || duty < RUNAWAY_DUTY || isnan(tempC)) {
    runawayArmed = false;
    return;
  }
  if (!runawayArmed) {
    runawayArmed = true;
    runawayT0 = now;
    runawayStartT = tempC;
    return;
  }
  if (now - runawayT0 >= RUNAWAY_PERIOD_MS) {
    if (tempC - runawayStartT < RUNAWAY_MIN_RISE) {
      fault = Fault::RUNAWAY;
    }
    runawayT0 = now;
    runawayStartT = tempC;
  }
}

void takeSample(float ohm, bool fbit, uint8_t freg) {
  const float t = rtdToC(ohm);
  // Hardware diagnostics fault immediately; implausible conversions are
  // counted separately. In either case the current sample cannot authorize START.
  if (fbit || freg) {
    sensorValid = false;
    sensorErrCount = 3;
    if (fault == Fault::NONE) {
      fault = Fault::SENSOR;
    }
    tempC = NAN;
    return;
  }
  if (isnan(t) || t < T_PLAUS_LO || t > T_PLAUS_HI) {
    sensorValid = false;
    if (++sensorErrCount >= 3) {
      if (fault == Fault::NONE) {
        fault = Fault::SENSOR;
      }
      tempC = NAN;
    }
    return;
  }
  sensorErrCount = 0;
  sensorValid = true;
  lastValidTempC = t;
  lastValidSensorMs = millis();
  // Trip on the unfiltered measurement; smoothing is only for control/display.
  if (t >= T_TRIP && fault == Fault::NONE) {
    fault = Fault::OVERTEMP;
  }
  tempC = isnan(tempC) ? t : (0.7f * tempC + 0.3f * t);
}

bool sensorReady(uint32_t now) {
  // Require a recent valid sample and margin below the trip on both the raw
  // and smoothed readings before starting or resetting a fault.
  return sensorValid && now - lastValidSensorMs <= 5000 && !isnan(tempC) && !isnan(lastValidTempC) && tempC < T_TRIP - 5.0f && lastValidTempC < T_TRIP - 5.0f;
}

bool requestStart() {
  // All local and remote START paths converge here. The unassigned power-path
  // verification must remain false until a reviewed mechanism exists.
  if (!externalPowerVerified || systemFailure || fault != Fault::NONE || !sensorReady(millis())) {
    return false;
  }
  if (!enabled) {
    enabled = true;
    pid.integ = 0;
    pid.lastT = NAN;
    runawayArmed = false;
    windowStart = millis();
  }
  return true;
}

void requestStop() {
  enabled = false;
  duty = 0.0f;
  pid.integ = 0;
  pid.lastT = NAN;
  runawayArmed = false;
}

bool requestReset() {
  // Reset never starts heating and cannot clear a latched system failure.
  if (systemFailure || fault == Fault::NONE || fault == Fault::SYSTEM || !sensorReady(millis())) {
    return false;
  }
  requestStop();
  fault = Fault::NONE;
  sensorErrCount = 0;
  return true;
}

// ================================================================ persistence / SD log
void loadSettings() {
  if (!prefs.begin("chamber", true)) {
    Serial.println("ERROR: settings storage unavailable; using defaults");
    return;
  }
  setpoint = prefs.getFloat("set", 45.0f);
  pid.kp = prefs.getFloat("kp", pid.kp);
  pid.ki = prefs.getFloat("ki", pid.ki);
  pid.kd = prefs.getFloat("kd", pid.kd);
  prefs.end();
  if (!(setpoint >= SET_MIN && setpoint <= SET_MAX)) {
    Serial.println("ERROR: invalid stored setpoint; using default");
    setpoint = 45.0f;
  }
  setpoint = constrain(setpoint, SET_MIN, SET_MAX);
}

bool setpointDirty = false;

bool setSetpoint(float value) {
  if (!(value >= SET_MIN && value <= SET_MAX)) {
    return false;
  }
  if (setpoint != value) {
    setpoint = value;
    setpointDirty = true;
  }
  return true;
}

void persistSetpointIfSafe(uint32_t now) {
  static uint32_t lastAttempt = 0;
  static bool attempted = false;
  // Flash writes are deferred until the load is fully off; retry failures
  // rather than blocking the control path with repeated writes.
  if (!setpointDirty || enabled || loadIsOn || swState != Sw::OFF || (attempted && now - lastAttempt < 5000)) {
    return;
  }
  attempted = true;
  lastAttempt = now;
  if (!prefs.begin("chamber", false)) {
    Serial.println("ERROR: setpoint storage unavailable");
    return;
  }
  const auto written = prefs.putFloat("set", setpoint);
  prefs.end();
  if (written == sizeof(float)) {
    setpointDirty = false;
  } else {
    Serial.println("ERROR: setpoint storage failed");
  }
}

void sdBegin() {
#ifndef CHAMBER_HOST_TEST
  if (!sdLogger.begin(SD_CS, SPI)) {
    Serial.println("ERROR: SD worker creation failed");
  }
#else
  sdOk = SD.begin(SD_CS, SPI, 20000000); // same SPI bus as the display
  if (!sdOk) {
    return;
  }
  File f = SD.open("/chamber.csv", FILE_APPEND);
  if (!f) {
    sdOk = false;
    return;
  }
  f.println("ms,tempC,set,duty,load,fault");
  f.close();
#endif
}

void sdLog(uint32_t now) {
#ifndef CHAMBER_HOST_TEST
  if (!sdLogger.ready()) {
    return;
  }
  char utc[21];
  timeService.utc(utc);
  char line[128];
  const int length = snprintf(line, sizeof(line), "%llu,%s,%.2f,%.1f,%.3f,%d,%d", static_cast<unsigned long long>(esp_timer_get_time() / 1000), utc, tempC, setpoint, duty, (int)loadIsOn, (int)fault);
  if (length < 0 || static_cast<size_t>(length) >= sizeof(line) || !sdLogger.append(line)) {
    Serial.println("ERROR: SD log queue full or invalid");
  }
#else
  if (!sdOk) {
    return;
  }
  File f = SD.open("/chamber.csv", FILE_APPEND);
  if (!f) {
    sdOk = false;
    return;
  }
  f.printf("%lu,%.2f,%.1f,%.3f,%d,%d\n", (unsigned long)now, tempC, setpoint, duty, (int)loadIsOn, (int)fault);
  f.close();
#endif
}

// ================================================================ UI (320x240 landscape)
const char *faultText() {
  switch (fault) {
    case Fault::SENSOR:
      return "FAULT: sensor";
    case Fault::OVERTEMP:
      return "FAULT: over-temperature";
    case Fault::RUNAWAY:
      return "FAULT: heating failure";
    case Fault::SWITCH:
      return "FAULT: switch sequence";
    case Fault::SYSTEM:
      return "FAULT: system";
    default:
      return "";
  }
}

void performUiAction(UiAction action) {
  if (action == UiAction::DECREASE) {
    setSetpoint(max(SET_MIN, setpoint - 1.0f));
  } else if (action == UiAction::INCREASE) {
    setSetpoint(min(SET_MAX, setpoint + 1.0f));
  } else if (fault != Fault::NONE) {
    requestReset();
  } else if (enabled) {
    requestStop();
  } else {
    requestStart();
  }
}

#ifndef CHAMBER_HOST_TEST
#include "ChamberUi.h"
#else
void uiBegin() {
}

void uiUpdate() {
}

void uiTick() {
}
#endif

void executeControllerCommand(const char *line, char *reply, size_t capacity) {
  // USB, HTTPS and BLE use the same controller operations and safety guards.
  if (!strcmp(line, "HELP")) {
    snprintf(reply, capacity, "OK HELP STATUS GET SET SET <C> START STOP RESET");
  } else if (!strcmp(line, "STATUS")) {
#ifndef CHAMBER_HOST_TEST
    char utc[21];
    timeService.utc(utc);
    snprintf(reply, capacity, "OK tempC=%.2f set=%.1f duty=%.3f load=%u enabled=%u fault=%u sensor=%u power=%s utc=%s ms=%llu", tempC, setpoint, duty, (unsigned)swState, (unsigned)enabled, (unsigned)fault, (unsigned)sensorReady(millis()), externalPowerVerified ? "VERIFIED" : "UNVERIFIED", utc,
             static_cast<unsigned long long>(esp_timer_get_time() / 1000));
#else
    snprintf(reply, capacity, "OK tempC=%.2f set=%.1f duty=%.3f load=%u enabled=%u fault=%u sensor=%u ms=%lu", tempC, setpoint, duty, (unsigned)swState, (unsigned)enabled, (unsigned)fault, (unsigned)sensorReady(millis()), (unsigned long)millis());
#endif
  } else if (!strcmp(line, "GET SET")) {
    snprintf(reply, capacity, "OK SET %.1f", setpoint);
  } else if (!strncmp(line, "SET ", 4)) {
    char *end = nullptr;
    const float value = strtof(line + 4, &end);
    if (end == line + 4 || *end != '\0' || !setSetpoint(value)) {
      snprintf(reply, capacity, "ERR SET");
    } else {
      snprintf(reply, capacity, "OK SET; persistence pending until idle");
    }
  } else if (!strcmp(line, "START")) {
    snprintf(reply, capacity, requestStart() ? "OK START" : "ERR START");
  } else if (!strcmp(line, "STOP")) {
    requestStop();
    snprintf(reply, capacity, "OK STOP");
  } else if (!strcmp(line, "RESET")) {
    snprintf(reply, capacity, requestReset() ? "OK RESET" : "ERR RESET");
  } else {
    snprintf(reply, capacity, "ERR COMMAND");
  }
}

#ifndef CHAMBER_HOST_TEST
bool handleUsbProvision(char *line) {
  if (!strcmp(line, "ERASE WIFI")) {
    Serial.println(wifiService.erase() ? "OK PENDING" : "ERR BUSY");
    return true;
  }
  if (strncmp(line, "PROVISION ", 10)) {
    return false;
  }
  char *name = line + 10;
  char *separator = strchr(name, ' ');
  if (!separator) {
    Serial.println("ERR PROVISION");
    return true;
  }
  *separator++ = '\0';
  char *end = nullptr;
  const unsigned long length = strtoul(separator, &end, 10);
  if (end == separator || *end || length > ProvisionFrame::kCapacity) {
    Serial.println("ERR PROVISION");
    return true;
  }
  ProvisionFrame::Kind kind;
  if (!strcmp(name, "SSID")) {
    kind = ProvisionFrame::Kind::SSID;
  } else if (!strcmp(name, "PASSWORD")) {
    kind = ProvisionFrame::Kind::PASSWORD;
  } else if (!strcmp(name, "CERT")) {
    kind = ProvisionFrame::Kind::SERVER_CERT;
  } else if (!strcmp(name, "KEY")) {
    kind = ProvisionFrame::Kind::SERVER_KEY;
  } else if (!strcmp(name, "TOKEN")) {
    kind = ProvisionFrame::Kind::TOKEN;
  } else {
    Serial.println("ERR PROVISION");
    return true;
  }
  if (wifiService.busy()) {
    Serial.println("ERR BUSY");
    return true;
  }
  if (!provisionHex.begin(kind, length, millis())) {
    Serial.println("ERR PROVISION");
    return true;
  }
  provisioningInput = true;
  Serial.println("READY HEX");
  return true;
}

void executeUsbCommand(char *line) {
  if (!strcmp(line, "ERASE BLE")) {
    Serial.println(bleService.eraseBonds() ? "OK PENDING" : "ERR BUSY");
    return;
  }
  if (handleUsbProvision(line)) {
    return;
  }
  char reply[160];
  executeControllerCommand(line, reply, sizeof(reply));
  Serial.println(reply);
}

bool wifiManagerStarted = false;
bool bleManagerStarted = false;
bool timeWorkerStarted = false;
uint32_t lastServiceAttempt = 0;

void startServices(uint32_t now) {
  if (now - lastServiceAttempt < 5000) {
    return;
  }
  lastServiceAttempt = now;
  if (!wifiManagerStarted) {
    wifiService.setPowerAllowed(true);
    wifiManagerStarted = wifiService.begin();
    if (!wifiManagerStarted) {
      Serial.println("ERROR: Wi-Fi manager creation failed");
    }
  }
  if (!bleManagerStarted) {
    bleManagerStarted = bleService.begin();
    if (!bleManagerStarted) {
      Serial.println("ERROR: BLE manager creation failed");
    }
  }
  if (!timeWorkerStarted) {
    timeWorkerStarted = timeService.begin();
    if (!timeWorkerStarted) {
      Serial.println("ERROR: time worker creation failed");
    }
  }
}

void pollRemoteCommands(uint32_t now) {
  // Radio tasks submit requests but never mutate controller state directly.
  RemoteBridge::Request request;
  if (!remoteBridge.claim(now, request)) {
    return;
  }
  char reply[RemoteBridge::kReplySize];
  executeControllerCommand(request.command, reply, sizeof(reply));
  remoteBridge.complete(request, reply);
}

void publishControllerSnapshot() {
  ControllerSnapshot snapshot = {};
  snapshot.temperature = tempC;
  snapshot.setpoint = setpoint;
  snapshot.output = duty;
  snapshot.uptimeMs = static_cast<uint64_t>(esp_timer_get_time() / 1000);
  snapshot.load = static_cast<uint8_t>(loadIsOn);
  snapshot.enabled = static_cast<uint8_t>(enabled);
  snapshot.fault = static_cast<uint8_t>(fault);
  snapshot.state = static_cast<uint8_t>(swState);
  timeService.utc(snapshot.utc);
  controllerSnapshot.publish(snapshot);
}
#endif

void pollUsbCommands() {
  static char line[96];
  static size_t length = 0;
  static bool discard = false;
  static bool carriageReturn = false;
  static bool haveCommand = false;
  static uint32_t lastCommand = 0;
#ifndef CHAMBER_HOST_TEST
  bool eraseSuccess = false;
  if (bleService.takeEraseResult(eraseSuccess)) {
    Serial.println(eraseSuccess ? "OK ERASE BLE" : "ERR ERASE BLE");
  }
  bool provisionSuccess = false;
  if (wifiService.takeResult(provisionSuccess)) {
    Serial.println(provisionSuccess ? "OK PROVISION" : "ERR PROVISION");
  }
  if (provisioningInput && provisionHex.expire(millis())) {
    provisioningInput = false;
    Serial.println("ERR PROVISION TIMEOUT");
  }
#endif
  // Bound work per loop so a continuous sender cannot monopolize supervision.
  for (unsigned count = 0; count < 32 && Serial.available() > 0; ++count) {
    const int c = Serial.read();
    if (c < 0) {
      break;
    }
#ifndef CHAMBER_HOST_TEST
    if (provisioningInput) {
      const auto result = provisionHex.append(static_cast<uint8_t>(c), millis());
      if (result == ProvisionHex::Result::COMPLETE) {
        provisioningInput = false;
        if (wifiService.save(provisionHex.frame())) {
          Serial.println("OK PENDING");
        } else {
          provisionHex.clear();
          Serial.println("ERR BUSY");
        }
      } else if (result == ProvisionHex::Result::INVALID || result == ProvisionHex::Result::TIMED_OUT) {
        provisioningInput = false;
        discard = c != '\n';
        Serial.println("ERR PROVISION");
      }
      continue;
    }
#endif
    if (c == '\r') {
      if (carriageReturn) {
        discard = true;
      }
      carriageReturn = true;
      continue;
    }
    if (c == '\n') {
      if (discard) {
        Serial.println("ERR LINE");
      } else if (length) {
        line[length] = '\0';
        const uint32_t now = millis();
        // STOP remains available even when other commands are rate-limited.
        if (strcmp(line, "STOP") && haveCommand && now - lastCommand < 250) {
          Serial.println("ERR RATE");
        } else {
          lastCommand = now;
          haveCommand = true;
#ifndef CHAMBER_HOST_TEST
          executeUsbCommand(line);
#else
          char reply[160];
          executeControllerCommand(line, reply, sizeof(reply));
          Serial.println(reply);
#endif
        }
      }
      length = 0;
      discard = false;
      carriageReturn = false;
    } else if (carriageReturn || c < 32 || c > 126 || length >= sizeof(line) - 1) {
      discard = true;
    } else if (!discard) {
      line[length++] = (char)c;
    }
  }
}

// ================================================================ setup / loop
bool setupWatchdog() {
  esp_task_wdt_config_t cfg = {.timeout_ms = WDT_TIMEOUT_S * 1000, .idle_core_mask = 0, .trigger_panic = true};
  esp_err_t err = esp_task_wdt_reconfigure(&cfg);
  if (err == ESP_ERR_INVALID_STATE) {
    err = esp_task_wdt_init(&cfg);
  }
  if (err != ESP_OK) {
    failSystem("watchdog configuration", err);
    return false;
  }
  err = esp_task_wdt_add(NULL);
  if (err != ESP_OK) {
    failSystem("loop watchdog registration", err);
    return false;
  }
  loopWdtRegistered = true;
  return true;
}

void setup() {
  // Outputs first: relay and heartbeat low (R8 and the charge pump also hold them off in reset).
  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, LOW);
  pinMode(PIN_HB, OUTPUT);
  digitalWrite(PIN_HB, LOW);
  pinMode(RTD_CS, OUTPUT);
  digitalWrite(RTD_CS, HIGH);
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  Serial.setTxTimeoutMs(0);
#endif
#ifndef CHAMBER_HOST_TEST
  RadioPlacement::report();
#endif
  Serial.println("WARN: power path unverified; heating disabled");
  loadSettings();

  rtdSpi.begin(RTD_SCK, RTD_MISO, RTD_MOSI, RTD_CS);

  // Shared LCD/SD bus: keep the SD card deselected until the display is up.
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
  pinMode(LCD_BL, OUTPUT);
  digitalWrite(LCD_BL, LOW);
  if (!gfx->begin(40000000)) {
    Serial.println("WARN: display init failed");
  }
  digitalWrite(LCD_BL, HIGH);
  touchBegin();
  if (!tpPresent) {
    Serial.println("WARN: CST816D touch not found at 0x15 (will retry)");
  }
  sdBegin();

  uiBegin();
  if (!setupWatchdog()) {
    return;
  }
  markLoopAlive(millis());
  esp_timer_create_args_t timerArgs = {};
  timerArgs.callback = heartbeatCallback;
  timerArgs.dispatch_method = ESP_TIMER_TASK;
  timerArgs.name = "heartbeat";
  // Never replay a backlog of timer edges as though they were current health.
  timerArgs.skip_unhandled_events = true;
  esp_err_t timerError = esp_timer_create(&timerArgs, &heartbeatTimer);
  if (timerError != ESP_OK) {
    failSystem("heartbeat timer create", timerError);
    return;
  }
  timerError = esp_timer_start_periodic(heartbeatTimer, HB_HALF_US);
  if (timerError != ESP_OK) {
    failSystem("heartbeat timer start", timerError);
    return;
  }
  portENTER_CRITICAL(&outputLock);
  heartbeatTimerRunning = true;
  portEXIT_CRITICAL(&outputLock);
  if (xTaskCreatePinnedToCore(ioTask, "io", 4096, nullptr, 3, nullptr, 0) != pdPASS) {
    failSystem("I/O task creation", ESP_ERR_NO_MEM);
    return;
  }
  windowStart = millis();
#ifndef CHAMBER_HOST_TEST
  Serial.println("ms,utc,tempC,set,duty,load,fault");
#else
  Serial.println("ms,tempC,set,duty,load,fault");
#endif
}

void loop() {
  const uint32_t now = millis();
#ifndef CHAMBER_HOST_TEST
  startServices(now);
#endif
  if (loopWdtRegistered) {
    const esp_err_t err = esp_task_wdt_reset();
    if (err != ESP_OK) {
      loopWdtRegistered = false;
      failSystem("loop watchdog reset", err);
    }
  }
  markLoopAlive(now);
  portENTER_CRITICAL(&outputLock);
  const bool reportHealthTimeout = healthTimeoutPending;
  healthTimeoutPending = false;
  portEXIT_CRITICAL(&outputLock);
  if (reportHealthTimeout) {
    Serial.println("ERROR: heartbeat health timeout; heating disabled");
  }
  if (systemFailure) {
    fault = Fault::SYSTEM;
  }

  static uint32_t lastSampleMs = 0;
  // Transfer ownership of the published sample atomically; the sensor task
  // can begin publishing again once this snapshot has been taken.
  portENTER_CRITICAL(&sensorLock);
  const bool haveSample = rtdPending;
  const float sampleOhm = rtdOhm;
  const bool sampleFaultBit = rtdFaultBit;
  const uint8_t sampleFaultReg = rtdFaultReg;
  rtdPending = false;
  portEXIT_CRITICAL(&sensorLock);
  if (haveSample) {
    takeSample(sampleOhm, sampleFaultBit, sampleFaultReg);
    const float dt = lastSampleMs ? (now - lastSampleMs) / 1000.0f : SAMPLE_MS / 1000.0f;
    lastSampleMs = now;
    if (enabled && fault == Fault::NONE && !isnan(tempC)) {
      duty = pidStep(tempC, dt);
    } else {
      duty = 0.0f;
    }
    checkRunaway(now);
#ifndef CHAMBER_HOST_TEST
    char utc[21];
    timeService.utc(utc);
    Serial.printf("%llu,%s,%.2f,%.1f,%.3f,%d,%d\n", static_cast<unsigned long long>(esp_timer_get_time() / 1000), utc, tempC, setpoint, duty, (int)loadIsOn, (int)fault);
#else
    Serial.printf("%lu,%.2f,%.1f,%.3f,%d,%d\n", (unsigned long)now, tempC, setpoint, duty, (int)loadIsOn, (int)fault);
#endif
  }
  if (lastSampleMs && now - lastSampleMs > 5000 && fault == Fault::NONE) {
    fault = Fault::SENSOR; // readings stopped
  }
  if (!lastSampleMs && now > 5000 && fault == Fault::NONE) {
    fault = Fault::SENSOR; // never started
  }

  // Fault handling precedes ordinary demand updates and removes both demands.
  if (fault != Fault::NONE) {
    loadForceOff();
    enabled = false;
    duty = 0.0f;
  } else {
    loadUpdate(enabled && windowOutput(now));
  }

  persistSetpointIfSafe(now);
  pollUsbCommands();
#ifndef CHAMBER_HOST_TEST
  pollRemoteCommands(now);
  sdOk = sdLogger.ready();
#endif
  if (now - lastUi >= UI_MS) {
    lastUi = now;
    uiUpdate();
  }
  uiTick();
  if (now - lastLog >= LOG_MS) {
    lastLog = now;
    sdLog(now);
  }
#ifndef CHAMBER_HOST_TEST
  publishControllerSnapshot();
#endif
}
