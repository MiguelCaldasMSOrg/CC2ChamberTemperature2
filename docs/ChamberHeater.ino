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
  Arduino-ESP32 core 3.x. Library: GFX Library for Arduino (moononournation, v1.5.x).
  The display uses Arduino_HWSPI on the standard SPI object so the SD library can share the bus.

  Safety concept:
   - The triac opto (and through Q3's emitter, the relay) can only be driven while GPIO9 keeps
     toggling. A crash, a reset, a flash cycle or a stalled loop() stops the heartbeat and the
     charge pump drops Q1 within about 13 ms.
   - TCO1 (100 degC, in series with the heater) and the fuses are the hardware backstop.
   - Test first with a lamp as the load.
*/

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <FS.h>
#include <SD.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <Arduino_GFX_Library.h>

// ================================================================ pins / addresses
constexpr int PIN_RELAY = 15, PIN_HB = 9;
constexpr int RTD_SCK = 12, RTD_MOSI = 11, RTD_MISO = 13, RTD_CS = 14;
constexpr int I2C_SDA = 48, I2C_SCL = 47;
constexpr int LCD_SCK = 39, LCD_MOSI = 38, LCD_MISO = 40, LCD_DC = 42, LCD_CS = 45, LCD_BL = 1;
constexpr int SD_CS = 41;                       // shares SCK/MOSI/MISO with the LCD
constexpr uint8_t TP_ADDR = 0x15;

// Touch orientation for the landscape UI (rotation 1). Flip these if touches land wrongly.
constexpr bool TP_SWAP_XY = true, TP_INV_X = false, TP_INV_Y = true;
constexpr int SCR_W = 320, SCR_H = 240;

// ================================================================ sensor / limits / timing
constexpr float RREF = 4300.0f;                // measured value of the module's reference resistor
constexpr float R0   = 1000.0f;                // PT1000
constexpr float SET_MIN = 20.0f, SET_MAX = 90.0f;
constexpr float T_TRIP  = 95.0f;               // software trip (TCO1 at 100 degC is the backstop)
constexpr float T_PLAUS_LO = -20.0f, T_PLAUS_HI = 150.0f;

constexpr uint32_t SAMPLE_MS = 1000, UI_MS = 250, LOG_MS = 10000, WDT_TIMEOUT_S = 8;
constexpr uint32_t HB_HALF_US = 1000;          // heartbeat: 500 Hz square wave
constexpr uint32_t LOOP_ALIVE_MS = 500;        // io task drops all outputs if loop() stalls
constexpr uint32_t WINDOW_MS = 20000, MIN_ON_MS = 1000;
constexpr uint32_t TRIAC_LEAD_MS = 60, RELAY_RELEASE_MS = 60, TRIAC_ONLY_MAX_MS = 500;
constexpr float RUNAWAY_DUTY = 0.80f, RUNAWAY_MIN_RISE = 2.0f;
constexpr uint32_t RUNAWAY_PERIOD_MS = 10UL * 60UL * 1000UL;

// ================================================================ objects / state
Arduino_DataBus *lcdBus = new Arduino_HWSPI(LCD_DC, LCD_CS, LCD_SCK, LCD_MOSI, LCD_MISO, &SPI, true /* shared with SD */);
Arduino_GFX *gfx = new Arduino_ST7789(lcdBus, GFX_NOT_DEFINED, 1 /* rotation: landscape */, true /* IPS */, 240, 320);
SPIClass rtdSpi(HSPI);                         // second SPI host, owned by the io task only
const SPISettings RTD_SPI(1000000, MSBFIRST, SPI_MODE1);
Preferences prefs;

struct Pid { float kp = 8.0f, ki = 0.02f, kd = 0.0f, integ = 0.0f, lastT = NAN; } pid;
enum class Fault : uint8_t { NONE, SENSOR, OVERTEMP, RUNAWAY, SWITCH };

float setpoint = 45.0f, tempC = NAN, duty = 0.0f;
bool enabled = false, sdOk = false;
Fault fault = Fault::NONE;
uint32_t windowStart = 0, lastUi = 0, lastLog = 0;
uint8_t sensorErrCount = 0;
uint32_t runawayT0 = 0; float runawayStartT = NAN; bool runawayArmed = false;

// ---- shared between loop() and the io task
volatile bool     wantHeat  = false;       // heartbeat on (= triac opto on)
volatile bool     wantRelay = false;
volatile uint32_t loopAliveMs = 0;
volatile float    rtdOhm = NAN;
volatile uint8_t  rtdFaultReg = 0;
volatile bool     rtdFaultBit = false;
volatile uint32_t rtdSeq = 0;

// ================================================================ MAX31865 (hardware SPI, io task)
constexpr uint8_t CFG_BIAS = 0x80, CFG_1SHOT = 0x20, CFG_3WIRE = 0x10, CFG_FCLR = 0x02, CFG_50HZ = 0x01;
void maxWrite(uint8_t reg, uint8_t v) {
  rtdSpi.beginTransaction(RTD_SPI); digitalWrite(RTD_CS, LOW);
  rtdSpi.transfer(reg | 0x80); rtdSpi.transfer(v);
  digitalWrite(RTD_CS, HIGH); rtdSpi.endTransaction();
}
uint8_t maxRead(uint8_t reg) {
  rtdSpi.beginTransaction(RTD_SPI); digitalWrite(RTD_CS, LOW);
  rtdSpi.transfer(reg & 0x7F); uint8_t v = rtdSpi.transfer(0xFF);
  digitalWrite(RTD_CS, HIGH); rtdSpi.endTransaction(); return v;
}
uint16_t maxRead16(uint8_t reg) {
  rtdSpi.beginTransaction(RTD_SPI); digitalWrite(RTD_CS, LOW);
  rtdSpi.transfer(reg & 0x7F); uint16_t v = rtdSpi.transfer(0xFF) << 8; v |= rtdSpi.transfer(0xFF);
  digitalWrite(RTD_CS, HIGH); rtdSpi.endTransaction(); return v;
}

// ================================================================ io task (core 0)
// Owns the heartbeat, the relay pin and the MAX31865. Every output is dropped if loop() stalls.
void ioTask(void*) {
  esp_task_wdt_add(NULL);
  enum class S : uint8_t { IDLE, BIAS, CONV } st = S::IDLE;
  uint32_t t0 = 0, nextSample = millis() + 500, hbT = micros();
  bool hbLevel = false;
  for (;;) {
    esp_task_wdt_reset();
    const uint32_t now = millis();
    const bool loopOk = (now - loopAliveMs) < LOOP_ALIVE_MS;

    digitalWrite(PIN_RELAY, (loopOk && wantRelay) ? HIGH : LOW);
    const bool hbActive = loopOk && wantHeat;
    const uint32_t us = micros();
    if (us - hbT >= HB_HALF_US) {
      hbT = us;
      hbLevel = hbActive ? !hbLevel : false;
      digitalWrite(PIN_HB, hbLevel ? HIGH : LOW);
    }

    switch (st) {                               // MAX31865 one-shot measurement
      case S::IDLE:
        if ((int32_t)(now - nextSample) >= 0) { maxWrite(0x00, CFG_BIAS | CFG_3WIRE | CFG_50HZ | CFG_FCLR); t0 = now; st = S::BIAS; }
        break;
      case S::BIAS:                              // let the bias settle
        if (now - t0 >= 10) { maxWrite(0x00, CFG_BIAS | CFG_3WIRE | CFG_50HZ | CFG_1SHOT); t0 = now; st = S::CONV; }
        break;
      case S::CONV:                              // 50 Hz filter: about 63 ms per conversion
        if (now - t0 >= 75) {
          const uint16_t raw = maxRead16(0x01);
          const uint8_t fr = maxRead(0x07);
          maxWrite(0x00, CFG_3WIRE | CFG_50HZ);  // bias off between readings (less self-heating)
          rtdFaultBit = raw & 1; rtdFaultReg = fr;
          rtdOhm = (float)(raw >> 1) * RREF / 32768.0f;
          rtdSeq = rtdSeq + 1;
          nextSample += SAMPLE_MS;
          if ((int32_t)(now - nextSample) > 0) nextSample = now + SAMPLE_MS;
          st = S::IDLE;
        }
        break;
    }
    vTaskDelay(1);                               // 1 ms tick -> heartbeat half-period
  }
}

// PT1000 resistance -> temperature (Callendar-Van Dusen, T >= 0 degC branch)
float rtdToC(float r) {
  const float A = 3.9083e-3f, B = -5.775e-7f;
  const float disc = A * A - 4.0f * B * (1.0f - r / R0);
  if (disc < 0) return NAN;
  return (-A + sqrtf(disc)) / (2.0f * B);
}

// ================================================================ load switch sequencing
// ON : triac (heartbeat) -> wait TRIAC_LEAD_MS -> relay.   OFF: relay -> wait -> triac.
// Hardware: Q3's emitter returns through Q1, so the relay cannot close without triac drive.
enum class Sw : uint8_t { OFF, STARTING, ON, RELEASING };
Sw swState = Sw::OFF; uint32_t swT0 = 0; bool loadIsOn = false;
void loadForceOff() {
  wantRelay = false;
  if (swState != Sw::OFF) { const uint32_t t = millis(); while (millis() - t < RELAY_RELEASE_MS) { loopAliveMs = millis(); delay(5); } }
  wantHeat = false; swState = Sw::OFF; loadIsOn = false;
}
void loadUpdate(bool want) {
  const uint32_t now = millis();
  switch (swState) {
    case Sw::OFF:
      if (want) { wantHeat = true; swT0 = now; swState = Sw::STARTING; }
      break;
    case Sw::STARTING:
      if (!want) { wantHeat = false; swState = Sw::OFF; }
      else if (now - swT0 >= TRIAC_LEAD_MS) { wantRelay = true; swState = Sw::ON; }
      break;
    case Sw::ON:
      if (!want) { wantRelay = false; swT0 = now; swState = Sw::RELEASING; }
      break;
    case Sw::RELEASING:
      if (want) { wantRelay = true; swState = Sw::ON; }
      else if (now - swT0 >= RELAY_RELEASE_MS) { wantHeat = false; swState = Sw::OFF; }
      break;
  }
  loadIsOn = swState != Sw::OFF;
  if ((swState == Sw::STARTING || swState == Sw::RELEASING) && now - swT0 > TRIAC_ONLY_MAX_MS) {
    loadForceOff(); fault = Fault::SWITCH;
  }
}
const char* loadText() { return swState == Sw::ON ? "(relay)" : (swState == Sw::OFF ? "" : "(triac)"); }

// ================================================================ touch (CST816D)
bool tpPresent = false;
void touchProbe() {
  Wire.beginTransmission(TP_ADDR); tpPresent = (Wire.endTransmission() == 0);
  if (tpPresent) { Wire.beginTransmission(TP_ADDR); Wire.write(0xFE); Wire.write(0x01); Wire.endTransmission(); } // no auto-sleep
}
void touchBegin() { Wire.begin(I2C_SDA, I2C_SCL, 400000); touchProbe(); }
// CST816D: 0x02 finger count, 0x03..0x06 X_H, X_L, Y_H, Y_L (native portrait 240x320)
bool touchRead(int16_t& x, int16_t& y) {
  static uint32_t lastProbe = 0;
  if (!tpPresent) {                             // the chip may sleep at power-up: retry every 2 s
    if (millis() - lastProbe > 2000) { lastProbe = millis(); touchProbe(); }
    return false;
  }
  Wire.beginTransmission(TP_ADDR); Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)TP_ADDR, 5) != 5) return false;
  uint8_t b[5]; for (auto& v : b) v = Wire.read();
  if ((b[0] & 0x0F) == 0) return false;
  const int16_t rx = ((b[1] & 0x0F) << 8) | b[2], ry = ((b[3] & 0x0F) << 8) | b[4];
  int16_t sx = TP_SWAP_XY ? ry : rx, sy = TP_SWAP_XY ? rx : ry;
  if (TP_INV_X) sx = (SCR_W - 1) - sx;
  if (TP_INV_Y) sy = (SCR_H - 1) - sy;
  x = constrain(sx, 0, SCR_W - 1); y = constrain(sy, 0, SCR_H - 1);
  return true;
}

// ================================================================ control
float pidStep(float t, float dt) {
  const float err = setpoint - t;
  float d = 0.0f;
  if (!isnan(pid.lastT)) d = -(t - pid.lastT) / dt;
  pid.lastT = t;
  const float p = pid.kp * err;
  float out = p + pid.integ + pid.kd * d;
  const bool satHi = out >= 100.0f && err > 0, satLo = out <= 0.0f && err < 0;
  if (!satHi && !satLo) { pid.integ += pid.ki * err * dt; pid.integ = constrain(pid.integ, 0.0f, 100.0f); }
  out = p + pid.integ + pid.kd * d;
  return constrain(out, 0.0f, 100.0f) / 100.0f;
}
bool windowOutput(uint32_t now) {
  if (now - windowStart >= WINDOW_MS) windowStart += WINDOW_MS * ((now - windowStart) / WINDOW_MS);
  uint32_t onMs = (uint32_t)(duty * WINDOW_MS);
  if (onMs < MIN_ON_MS) onMs = 0;
  if (onMs > WINDOW_MS - MIN_ON_MS) onMs = WINDOW_MS;
  return (now - windowStart) < onMs;
}
void checkRunaway(uint32_t now) {
  if (!enabled || duty < RUNAWAY_DUTY || isnan(tempC)) { runawayArmed = false; return; }
  if (!runawayArmed) { runawayArmed = true; runawayT0 = now; runawayStartT = tempC; return; }
  if (now - runawayT0 >= RUNAWAY_PERIOD_MS) {
    if (tempC - runawayStartT < RUNAWAY_MIN_RISE) fault = Fault::RUNAWAY;
    runawayT0 = now; runawayStartT = tempC;
  }
}
void takeSample(float ohm, bool fbit, uint8_t freg) {
  const float t = rtdToC(ohm);
  if (fbit || freg || isnan(t) || t < T_PLAUS_LO || t > T_PLAUS_HI) {
    if (++sensorErrCount >= 3) { fault = Fault::SENSOR; tempC = NAN; }
    return;
  }
  sensorErrCount = 0;
  tempC = isnan(tempC) ? t : (0.7f * tempC + 0.3f * t);
  if (tempC >= T_TRIP) fault = Fault::OVERTEMP;
}

// ================================================================ persistence / SD log
void loadSettings() {
  prefs.begin("chamber", true);
  setpoint = prefs.getFloat("set", 45.0f);
  pid.kp = prefs.getFloat("kp", pid.kp); pid.ki = prefs.getFloat("ki", pid.ki); pid.kd = prefs.getFloat("kd", pid.kd);
  prefs.end();
  setpoint = constrain(setpoint, SET_MIN, SET_MAX);
}
void saveSetpoint() { prefs.begin("chamber", false); prefs.putFloat("set", setpoint); prefs.end(); }
void sdBegin() {
  sdOk = SD.begin(SD_CS, SPI, 20000000);        // same SPI bus as the display
  if (!sdOk) return;
  File f = SD.open("/chamber.csv", FILE_APPEND);
  if (!f) { sdOk = false; return; }
  f.println("ms,tempC,set,duty,load,fault"); f.close();
}
void sdLog(uint32_t now) {
  if (!sdOk) return;
  File f = SD.open("/chamber.csv", FILE_APPEND);
  if (!f) { sdOk = false; return; }
  f.printf("%lu,%.2f,%.1f,%.3f,%d,%d\n", (unsigned long)now, tempC, setpoint, duty, (int)loadIsOn, (int)fault);
  f.close();
}

// ================================================================ UI (320x240 landscape)
constexpr uint16_t C_BG = 0x0000, C_FG = 0xFFFF, C_ACC = 0x05FF, C_HEAT = 0xFD20,
                   C_RED = 0xF800, C_GRN = 0x07E0, C_GREY = 0x8410, C_BTN = 0x2104;
struct Btn { int16_t x, y, w, h; };
const Btn bMinus{ 10, 168, 70, 62 }, bPlus{ 90, 168, 70, 62 }, bRun{ 170, 168, 140, 62 };

// Text helpers for the built-in 6x8 font scaled by `size`
void textAt(int16_t x, int16_t y, const char* s, uint8_t size, uint16_t fg, uint16_t bg, int16_t clearW = 0) {
  if (clearW > 0) gfx->fillRect(x, y, clearW, 8 * size, bg);
  gfx->setTextSize(size); gfx->setTextColor(fg, bg); gfx->setCursor(x, y); gfx->print(s);
}
void textCentre(const Btn& b, const char* s, uint8_t size, uint16_t fg, uint16_t bg) {
  const int16_t w = strlen(s) * 6 * size, h = 8 * size;
  textAt(b.x + (b.w - w) / 2, b.y + (b.h - h) / 2, s, size, fg, bg);
}
void drawButton(const Btn& b, uint16_t fill, const char* text) {
  gfx->fillRoundRect(b.x, b.y, b.w, b.h, 8, fill); gfx->drawRoundRect(b.x, b.y, b.w, b.h, 8, C_FG);
  textCentre(b, text, 3, C_FG, fill);
}
const char* faultText() {
  switch (fault) {
    case Fault::SENSOR:   return "FAULT: sensor";
    case Fault::OVERTEMP: return "FAULT: over-temperature";
    case Fault::RUNAWAY:  return "FAULT: heating failure";
    case Fault::SWITCH:   return "FAULT: switch sequence";
    default:              return "";
  }
}
void drawStatic() {
  gfx->fillScreen(C_BG); gfx->fillRect(0, 0, SCR_W, 26, C_ACC);
  textAt(8, 5, "Chamber heater", 2, C_BG, C_ACC);
  drawButton(bMinus, C_BTN, "-"); drawButton(bPlus, C_BTN, "+");
}
void drawDynamic() {
  static int lastRunBtn = -1;
  char buf[48];
  if (isnan(tempC)) strcpy(buf, " --.-"); else snprintf(buf, sizeof(buf), "%5.1f", tempC);
  textAt(10, 36, buf, 7, C_FG, C_BG, 210);              // 42x56 px per character
  textAt(226, 36, "C", 3, C_FG, C_BG);
  snprintf(buf, sizeof(buf), "Set %2.0fC", setpoint);
  textAt(226, 76, buf, 2, C_ACC, C_BG, 84);
  textAt(240, 5, sdOk ? "SD log" : " no SD", 2, sdOk ? C_GRN : C_GREY, C_ACC);
  const int barX = 10, barY = 112, barW = 300;
  gfx->drawRect(barX, barY, barW, 14, C_FG);
  const int fillW = (int)(duty * (barW - 2));
  gfx->fillRect(barX + 1, barY + 1, fillW, 12, C_HEAT); gfx->fillRect(barX + 1 + fillW, barY + 1, barW - 2 - fillW, 12, C_BG);
  if (fault != Fault::NONE) textAt(10, 138, faultText(), 2, C_RED, C_BG, 300);
  else if (enabled) { snprintf(buf, sizeof(buf), "HEATING %3d %% %s", (int)(duty * 100 + 0.5f), loadText()); textAt(10, 138, buf, 2, C_HEAT, C_BG, 300); }
  else textAt(10, 138, "IDLE", 2, C_GREY, C_BG, 300);
  const int runBtn = (fault != Fault::NONE) ? 2 : (enabled ? 1 : 0);
  if (runBtn != lastRunBtn) {
    lastRunBtn = runBtn;
    if (runBtn == 2) drawButton(bRun, C_RED, "RESET");
    else if (runBtn == 1) drawButton(bRun, 0x8000, "STOP");
    else drawButton(bRun, 0x03E0, "START");
  }
}
bool hit(const Btn& b, int16_t x, int16_t y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }
void handleTouch() {
  static uint32_t lastTouch = 0;
  int16_t x, y;
  if (!touchRead(x, y)) return;
  const uint32_t now = millis();
  if (now - lastTouch < 220) return;
  lastTouch = now;
  if (hit(bMinus, x, y))     { setpoint = max(SET_MIN, setpoint - 1.0f); saveSetpoint(); }
  else if (hit(bPlus, x, y)) { setpoint = min(SET_MAX, setpoint + 1.0f); saveSetpoint(); }
  else if (hit(bRun, x, y)) {
    if (fault != Fault::NONE) {
      if (!isnan(tempC) && tempC < T_TRIP - 5.0f) { fault = Fault::NONE; sensorErrCount = 0; }
    } else {
      enabled = !enabled; pid.integ = 0; pid.lastT = NAN; runawayArmed = false; windowStart = millis();
    }
    lastTouch = now + 300;
  }
  drawDynamic();
}

// ================================================================ setup / loop
void setupWatchdog() {
  esp_task_wdt_config_t cfg = { .timeout_ms = WDT_TIMEOUT_S * 1000, .idle_core_mask = 0, .trigger_panic = true };
  esp_task_wdt_reconfigure(&cfg);
  esp_task_wdt_add(NULL);
}

void setup() {
  // Outputs first: relay and heartbeat low (R8 and the charge pump also hold them off in reset).
  pinMode(PIN_RELAY, OUTPUT); digitalWrite(PIN_RELAY, LOW);
  pinMode(PIN_HB, OUTPUT);    digitalWrite(PIN_HB, LOW);
  pinMode(RTD_CS, OUTPUT);    digitalWrite(RTD_CS, HIGH);
  Serial.begin(115200);
  loadSettings();

  rtdSpi.begin(RTD_SCK, RTD_MISO, RTD_MOSI, RTD_CS);

  // Shared LCD/SD bus: keep the SD card deselected until the display is up.
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
  pinMode(LCD_BL, OUTPUT); digitalWrite(LCD_BL, LOW);
  if (!gfx->begin(40000000)) Serial.println("WARN: display init failed");
  digitalWrite(LCD_BL, HIGH);
  touchBegin();
  if (!tpPresent) Serial.println("WARN: CST816D touch not found at 0x15 (will retry)");
  sdBegin();

  drawStatic(); drawDynamic();
  setupWatchdog();
  loopAliveMs = millis();
  xTaskCreatePinnedToCore(ioTask, "io", 4096, nullptr, 3, nullptr, 0);
  windowStart = millis();
  Serial.println("ms,tempC,set,duty,load,fault");
}

void loop() {
  const uint32_t now = millis();
  esp_task_wdt_reset();
  loopAliveMs = now;

  static uint32_t seen = 0, lastSampleMs = 0;
  if (rtdSeq != seen) {                         // a new reading from the io task
    seen = rtdSeq;
    takeSample(rtdOhm, rtdFaultBit, rtdFaultReg);
    const float dt = lastSampleMs ? (now - lastSampleMs) / 1000.0f : SAMPLE_MS / 1000.0f;
    lastSampleMs = now;
    if (enabled && fault == Fault::NONE && !isnan(tempC)) duty = pidStep(tempC, dt); else duty = 0.0f;
    checkRunaway(now);
    Serial.printf("%lu,%.2f,%.1f,%.3f,%d,%d\n", (unsigned long)now, tempC, setpoint, duty, (int)loadIsOn, (int)fault);
  }
  if (lastSampleMs && now - lastSampleMs > 5000 && fault == Fault::NONE) fault = Fault::SENSOR;  // readings stopped
  if (!lastSampleMs && now > 5000 && fault == Fault::NONE) fault = Fault::SENSOR;               // never started

  if (fault != Fault::NONE) { loadForceOff(); enabled = false; duty = 0.0f; }
  else loadUpdate(enabled && windowOutput(now));

  handleTouch();
  if (now - lastUi >= UI_MS) { lastUi = now; drawDynamic(); }
  if (now - lastLog >= LOG_MS) { lastLog = now; sdLog(now); }
}
