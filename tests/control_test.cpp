#include "../firmware/ChamberHeater/ChamberHeater.ino"
#include "../firmware/ChamberHeater/RemoteBridge.h"

SerialC Serial;
SPIClass SPI;
TwoWire Wire;
SDC SD;

float resistance(float temperature) {
  return R0 * (1.0f + 3.9083e-3f * temperature - 5.775e-7f * temperature * temperature);
}

int main() {
  if (requestStart()) {
    return 1;
  }
  takeSample(resistance(45), false, 0);
  if (requestStart()) {
    return 19;
  }
  RemoteBridge bridge;
  for (uint8_t transport = 0; transport < 2; ++transport) {
    uint32_t id = 0;
    if (bridge.submit(transport, "START", 5, true, 0, 1000, id) != RemoteBridge::Result::OK) {
      return 23;
    }
    RemoteBridge::Request request;
    if (!bridge.claim(0, request)) {
      return 24;
    }
    char reply[RemoteBridge::kReplySize];
    executeControllerCommand(request.command, reply, sizeof(reply));
    bridge.complete(request, reply);
    if (bridge.take(transport, id, reply, sizeof(reply)) != RemoteBridge::Result::OK || strcmp(reply, "ERR START") || enabled) {
      return 25;
    }
    if (bridge.submit(transport, "GET SET", 7, true, 300, 1000, id) != RemoteBridge::Result::OK || !bridge.claim(300, request)) {
      return 26;
    }
    executeControllerCommand(request.command, reply, sizeof(reply));
    bridge.complete(request, reply);
    if (bridge.take(transport, id, reply, sizeof(reply)) != RemoteBridge::Result::OK || strncmp(reply, "OK SET ", 7)) {
      return 27;
    }
  }
  externalPowerVerified = true;
  if (!sensorReady(0) || !requestStart() || !enabled) {
    return 2;
  }
  if (sensorReady(5001)) {
    return 3;
  }

  takeSample(resistance(45), true, 0);
  if (fault != Fault::SENSOR || sensorValid || !isnan(tempC)) {
    return 4;
  }
  if (requestReset()) {
    return 5;
  }

  takeSample(resistance(45), false, 0);
  if (!requestReset() || enabled || fault != Fault::NONE) {
    return 6;
  }
  if (!requestStart() || !enabled) {
    return 7;
  }

  takeSample(resistance(96), false, 0);
  if (fault != Fault::OVERTEMP || requestReset()) {
    return 8;
  }

  fault = Fault::RUNAWAY;
  takeSample(resistance(45), false, 1);
  if (fault != Fault::RUNAWAY || sensorValid) {
    return 9;
  }

  takeSample(resistance(45), false, 0);
  TouchGuard guard;
  if (guard.pressed(TouchStatus::PRESSED)) {
    return 28;
  }
  if (guard.pressed(TouchStatus::RELEASED)) {
    return 29;
  }
  if (!guard.pressed(TouchStatus::PRESSED) || !guard.newContact()) {
    return 30;
  }
  if (!guard.pressed(TouchStatus::PRESSED) || guard.newContact()) {
    return 34;
  }
  stubMillis = 1000;
  performUiAction(UiAction::RUN);
  if (fault != Fault::NONE || enabled) {
    return 10;
  }
  if (guard.pressed(TouchStatus::ERROR) || guard.pressed(TouchStatus::PRESSED)) {
    return 11;
  }
  if (guard.pressed(TouchStatus::RELEASED) || !guard.pressed(TouchStatus::PRESSED) || !guard.newContact()) {
    return 31;
  }
  stubMillis = 1800;
  performUiAction(UiAction::RUN);
  if (!enabled) {
    return 12;
  }
  performUiAction(UiAction::RUN);
  if (enabled) {
    return 32;
  }
  externalPowerVerified = false;
  performUiAction(UiAction::RUN);
  if (enabled) {
    return 33;
  }
  externalPowerVerified = true;

  wantHeat = true;
  wantRelay = true;
  loopSeen = true;
  ioSeen = true;
  loopAliveMs = 1800;
  ioAliveMs = 1800;
  stubMicros = 1801000;
  heartbeatCallback(nullptr);
  if (!stubGpio[PIN_HB] || !stubGpio[PIN_RELAY] || systemFailure) {
    return 13;
  }
  stubMicros = 1820000;
  heartbeatCallback(nullptr);
  if (!systemFailure || !healthTimeoutPending || stubGpio[PIN_HB] || stubGpio[PIN_RELAY]) {
    return 14;
  }
  if (requestStart() || requestReset()) {
    return 15;
  }

  if (setSetpoint(NAN) || setSetpoint(91) || !setSetpoint(50)) {
    return 16;
  }
  enabled = true;
  persistSetpointIfSafe(6000);
  if (!setpointDirty) {
    return 17;
  }
  enabled = false;
  loadIsOn = false;
  swState = Sw::OFF;
  persistSetpointIfSafe(6000);
  if (setpointDirty) {
    return 18;
  }

  systemFailure = false;
  fault = Fault::NONE;
  stubMillis = 2000;
  Serial.input = "SET 51\n";
  pollUsbCommands();
  if (setpoint != 51) {
    return 20;
  }
  stubMillis = 2100;
  Serial.input = "SET 52\n";
  pollUsbCommands();
  if (setpoint != 51) {
    return 21;
  }
  enabled = true;
  Serial.input = "STOP\n";
  pollUsbCommands();
  if (enabled) {
    return 22;
  }
  return 0;
}
