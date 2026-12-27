#include "../firmware/ChamberHeater/Max31865Cycle.h"

struct FakeSensor {
  uint8_t regs[8]{};
  uint16_t sample = 0x4000;
  uint16_t publishedRaw = 0;
  uint8_t publishedFault = 0;
  bool occupied = false;
  bool corruptThreshold = false;

  void write(uint8_t reg, uint8_t value) {
    regs[reg] = (reg == 0 && (value & 0x0c) == 0x0c) ? value & ~0x0c : value;
  }

  uint8_t read(uint8_t reg) {
    return regs[reg];
  }

  uint16_t read16(uint8_t reg) {
    if (reg == 1) {
      return sample;
    }
    return (uint16_t(regs[reg]) << 8 | regs[reg + 1]) ^ (corruptThreshold ? 1 : 0);
  }

  bool pending() {
    return occupied;
  }

  void publish(uint16_t raw, uint8_t fault) {
    publishedRaw = raw;
    publishedFault = fault;
    occupied = true;
  }
};

int main() {
  FakeSensor sensor;
  Max31865Cycle cycle(0);
  cycle.tick(499, sensor);
  if (sensor.occupied) {
    return 1;
  }
  cycle.tick(500, sensor);
  cycle.tick(515, sensor);
  cycle.tick(525, sensor);
  cycle.tick(535, sensor);
  cycle.tick(610, sensor);
  if (!sensor.occupied || sensor.publishedRaw != sensor.sample || sensor.publishedFault) {
    return 2;
  }

  FakeSensor bad;
  bad.corruptThreshold = true;
  Max31865Cycle badCycle(0);
  badCycle.tick(500, bad);
  if (!bad.occupied || bad.publishedFault != 0xff) {
    return 3;
  }

  FakeSensor fault;
  fault.regs[7] = 4;
  Max31865Cycle faultCycle(0);
  faultCycle.tick(500, fault);
  if (!fault.occupied || fault.publishedFault != 4) {
    return 4;
  }
  faultCycle.tick(515, fault);
  if (fault.regs[0] != 0) {
    return 5;
  }
  fault.occupied = false;
  faultCycle.tick(516, fault);
  if (!(fault.regs[0] & Max31865Cycle::kBias)) {
    return 6;
  }
  return 0;
}
