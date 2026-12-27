#include <cstdint>
#include <cstring>

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0

inline void portENTER_CRITICAL(portMUX_TYPE *) {
}

inline void portEXIT_CRITICAL(portMUX_TYPE *) {
}

#include "../firmware/ChamberHeater/ProvisionHex.h"
#include "../firmware/ChamberHeater/BlePairingGate.h"
#include "../firmware/ChamberHeater/RemoteBridge.h"
#include "../firmware/ChamberHeater/TimeValidity.h"

int main() {
  ProvisionHex provision;
  if (!provision.begin(ProvisionFrame::Kind::SSID, 2, 0)) {
    return 1;
  }
  for (const char c: "4142") {
    if (!c) {
      break;
    }
    if (provision.append(c, 1) != ProvisionHex::Result::MORE) {
      return 2;
    }
  }
  if (provision.append('\n', 1) != ProvisionHex::Result::COMPLETE) {
    return 3;
  }
  if (provision.frame().size() != 2 || provision.frame().data()[0] != 'A' || provision.frame().data()[1] != 'B') {
    return 4;
  }
  if (!provision.begin(ProvisionFrame::Kind::SSID, 1, 0) || provision.append('x', 1) != ProvisionHex::Result::INVALID) {
    return 5;
  }
  if (!provision.begin(ProvisionFrame::Kind::SSID, 1, 0) || provision.append('4', ProvisionFrame::kTimeoutMs) != ProvisionHex::Result::TIMED_OUT) {
    return 6;
  }

  BlePairingGate pairing;
  if (pairing.beginPairing(1, 0)) {
    return 7;
  }
  pairing.open(100);
  if (!pairing.beginPairing(1, 101) || pairing.beginPairing(2, 101) || pairing.pairingAllowed(1, 60100)) {
    return 8;
  }
  if (!BlePairingGate::authorized(true, true, true, true, 16) || BlePairingGate::authorized(true, false, true, true, 16)) {
    return 9;
  }

  RemoteBridge bridge;
  uint32_t id = 0;
  using Result = RemoteBridge::Result;
  if (bridge.submit(0, "STOP", 4, false, 0, 1000, id) != Result::UNAUTHORIZED) {
    return 10;
  }
  if (bridge.submit(0, "STOP", 4, true, 0, 1000, id) != Result::OK) {
    return 11;
  }
  RemoteBridge::Request request;
  if (!bridge.claim(1, request) || strcmp(request.command, "STOP")) {
    return 12;
  }
  bridge.complete(request, "OK STOP");
  char reply[RemoteBridge::kReplySize];
  if (bridge.take(0, id, reply, sizeof(reply)) != Result::OK || strcmp(reply, "OK STOP")) {
    return 13;
  }

  TimeValidity clock;
  int64_t seconds = 0;
  if (clock.utcSeconds(0, seconds) || !clock.synchronize(1700000000000000LL, 1000) || !clock.utcSeconds(1001000, seconds) || seconds != 1700000001LL || clock.utcSeconds(1000 + TimeValidity::kMaxAgeUs + 1, seconds)) {
    return 14;
  }
  return 0;
}
