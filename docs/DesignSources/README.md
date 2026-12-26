# Chamber Heater Controller - design sources

Companion files for the Waveshare ESP32-S3-Touch-LCD-2 design.

**Status:** This is a partially updated design, not a validated controller.
Do not energise the mains design before qualified review and remediation.
Do not connect a USB host while external power is present. D8 does not protect
the host from external power. Simultaneous USB and external power is an
unvalidated future design objective only.

## schematic/
- `sch2.py`: drawing engine, netlist extraction and verification.
- `sch3.py`: additional electrical symbols.
- `circuits5.py`: 2-inch board sheet and intended netlist.

Run `python circuits5.py` in `schematic/` with Python 3 and matplotlib. It
writes `schematic.png`; `issues 0` means the drawn netlist matches the
expected connections, not that the hardware is safe.

## firmware/
- `ChamberHeater.ino` and adjacent headers: 2-inch firmware, including
  supervised heartbeat, MAX31865 diagnostics, USB console, wireless services,
  time service and queued SD logging.
- `stub/` and `tests/`: host-only stubs and focused checks. From `firmware/`:

  ```powershell
  g++ -std=gnu++17 -DCHAMBER_HOST_TEST -nostdinc -nostdinc++ -Istub tests/control_test.cpp -o control_test.exe
  .\control_test.exe
  g++ -std=gnu++17 tests/max31865_test.cpp -o max31865_test.exe
  .\max31865_test.exe
  g++ -std=gnu++17 tests/services_test.cpp -o services_test.exe
  .\services_test.exe
  ```

The Arduino build uses Arduino-ESP32 3.3.12 and GFX Library for Arduino 1.7.0.
Choose ESP32S3 Dev Module, 16MB flash, OPI PSRAM, QIO, 16M Flash
(3MB APP/9.9MB FATFS), Hardware CDC and JTAG, and USB CDC On Boot.
Heating remains disabled because the external-power status mechanism is not
implemented. Do not bypass this guard. Wi-Fi and BLE startup do not depend on
the heater guard; wireless operation has not been tested on hardware. Host
checks and compilation do not validate the physical board, display/SD sharing
or power path.

## bom/
- `bom.json`: parts, quantities, suppliers, prices and stock notes. Prices
  include 23% VAT and were recorded on 23 Dec 2026.
