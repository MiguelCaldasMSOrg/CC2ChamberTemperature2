# Chamber Heater Controller - design sources

Companion files for the Waveshare ESP32-S3-Touch-LCD-2 design.

**Status:** This is a partially updated design, not a validated controller.
Do not energise the mains design before qualified review and remediation.
Do not connect a USB host while external power is present. D8 does not protect
the host from external power. Simultaneous USB and external power is an
unvalidated future design objective only.

Paths below are relative to the repository root.

## `hardware\schematic`
- `sch2.py`: drawing engine, netlist extraction and verification.
- `sch3.py`: additional electrical symbols.
- `circuits5.py`: 2-inch board sheet and intended netlist.

Run `python circuits5.py` in `hardware\schematic\` with Python 3 and matplotlib. It
writes `schematic.png`; `issues 0` means the drawn netlist matches the
expected connections, not that the hardware is safe.

## `firmware\ChamberHeater`
- `ChamberHeater.ino` and adjacent headers: 2-inch firmware with an LVGL 9
  touchscreen dashboard, including
  supervised heartbeat, MAX31865 diagnostics, USB console, wireless services,
  time service and queued SD logging.
- `tests\stubs\` and `tests\`: host-only stubs and focused checks. From the
  repository root:

  ```powershell
  g++ -std=gnu++17 -DCHAMBER_HOST_TEST -nostdinc -nostdinc++ -Itests\stubs tests\control_test.cpp -o "$env:TEMP\control_test.exe"
  & "$env:TEMP\control_test.exe"
  g++ -std=gnu++17 tests\max31865_test.cpp -o "$env:TEMP\max31865_test.exe"
  & "$env:TEMP\max31865_test.exe"
  g++ -std=gnu++17 tests\services_test.cpp -o "$env:TEMP\services_test.exe"
  & "$env:TEMP\services_test.exe"
  ```

`tests\ui_test.cpp` additionally exercises actual LVGL touch events using a
native LVGL 9.2.2 build configured with this sketch's `lv_conf.h`; pass an
output filename to save its initial dashboard as a PPM image. With CMake and
MinGW installed, set `$lvgl` to the installed LVGL library directory and run
from the repository root:

```powershell
$lvgl = 'C:\path\to\lvgl'
$build = Join-Path $env:TEMP 'chamber-lvgl-build'
cmake -S $lvgl -B $build -G 'MinGW Makefiles' "-DLV_CONF_PATH=$PWD\firmware\ChamberHeater\lv_conf.h" -DLV_CONF_BUILD_DISABLE_EXAMPLES=ON -DLV_CONF_BUILD_DISABLE_DEMOS=ON -DLV_CONF_BUILD_DISABLE_THORVG_INTERNAL=ON
cmake --build $build --target lvgl
g++ -std=gnu++17 -DLV_CONF_INCLUDE_SIMPLE "-I$lvgl" -Ifirmware\ChamberHeater tests\ui_test.cpp "$build\lib\liblvgl.a" -o "$env:TEMP\chamber_ui_test.exe"
& "$env:TEMP\chamber_ui_test.exe"
```

The Arduino build uses Arduino-ESP32 3.3.12, GFX Library for Arduino 1.7.0
and LVGL 9.2.2. The sketch profile records these versions; keep `lv_conf.h`
alongside the sketch and its headers. Open
`firmware\ChamberHeater\ChamberHeater.ino` directly in the Arduino IDE.
Choose ESP32S3 Dev Module, 16MB flash, OPI PSRAM, QIO, 16M Flash
(3MB APP/9.9MB FATFS), Hardware CDC and JTAG, and USB CDC On Boot.
Heating remains disabled because the external-power status mechanism is not
implemented. Do not bypass this guard. Wi-Fi and BLE startup do not depend on
the heater guard; wireless operation has not been tested on hardware. The
dashboard shows `LOCKED` instead of `START` when the guard or sensor check
fails. Run, reset and pairing require a new contact, and a touch read error
requires a valid release. Host checks and compilation do not
validate display colours, touch mapping, interaction timing, shared SPI,
wireless operation or the power path on the physical board.

## `hardware\bom`
- `bom.json`: parts, quantities, suppliers, prices and stock notes. Prices
  include 23% VAT and were recorded on 23 Dec 2026.
