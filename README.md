# Chamber Heater Controller (CC2ChamberTemperature2)

Temperature control of the Elegoo Centauri Carbon 2 chamber (2" screen),
using the Waveshare ESP32-S3-Touch-LCD-2. The board hardware revision is unknown.

**Safety:** This mains-voltage design has not been validated. Do not energise
it until the hardware and protection systems have been reviewed and remediated
by a qualified professional. The firmware and drawings are not proof of safe
shutdown or independent overtemperature protection.

**USB:** Do not connect a USB host while the external supply is powered.
D8 does not establish protection against external power reaching the host.

Simultaneous USB and external power is an **unvalidated design objective**,
not an implemented operating mode. Power-path hardware requires further
design and review. GPIO47 and GPIO48 are used by the board's touch I2C bus.
Check both [manufacturer schematics](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2/Resources-And-Documents)
against the actual board before selecting any pins. The board has a battery
charger, not an AXP2101 PMIC.

**Current firmware deliberately disables heating:** no reviewed 2-inch
external-power status circuit or pin is assigned. `START` is rejected from
every interface, and the screen displays `POWER PATH NOT VERIFIED`. Do not
bypass this guard. A reviewed power path, validated sensing and qualified review
of the complete heater design are required before operation. The sketch has
compiled, but the display, touch, shared SPI bus, radios, sensor timing and
physical safety have not been tested on hardware.

## Schematic

[![Proposed chamber heater controller schematic](hardware/schematic/schematic.svg)](hardware/schematic/schematic.svg)

The schematic is unvalidated; open the image to zoom in.

## Project files

- `docs\Chamber Heater Controller - Complete Design (Waveshare ESP32-S3-Touch-LCD-2).docx`:
  design and outstanding safety work.
- `firmware\ChamberHeater\`: Arduino sketch, helper modules and LVGL configuration.
- `tests\`: host checks and stubs.
- `hardware\schematic\` and `hardware\bom\`: proposed schematic source and
  parts list; neither establishes mains safety.
- `docs\design-sources.md`: host-check and schematic-generation instructions.

## Firmware build

The instructions below are for Windows and a local checkout of this repository.
They build `firmware\ChamberHeater\ChamberHeater.ino` and the headers beside it;
keep the whole `ChamberHeater` folder together. `sketch.yaml` records the
intended board profile and versions. The commands below specify them explicitly
and do not require profile-based downloads.

### Prerequisites and versions

- Install [Arduino IDE 2](https://www.arduino.cc/en/software/) to build in the
  IDE, or [Arduino CLI](https://arduino.github.io/arduino-cli/) to build at the
  command line. The installed tools used here are IDE 2.3.11 and CLI 1.6.1;
  the firmware has been compiled with the CLI, not verified in the IDE.
- Install **esp32 by Espressif Systems 3.3.12**, **GFX Library for Arduino
  1.7.0**, and **lvgl 9.2.2**, following one of the setup procedures below.
  An internet connection and sufficient disk space are needed for the initial
  downloads. The ESP32 core supplies SPI, Wire, SD, Wi-Fi and the other
  platform libraries used by the sketch.
- `firmware\ChamberHeater\lv_conf.h` is the project-wide LVGL configuration,
  including the 16-bit colour depth and enabled fonts. ESP32 core 3.3.12 adds
  the sketch folder to the compiler include path, so LVGL can find this file
  when both the sketch and the library are compiled. Keep it beside the
  `.ino`; do not replace it with a different library configuration or override
  `build.extra_flags`, which also carries required ESP32 platform settings.
- Library Manager and CLI installations normally update the shared sketchbook.
  Installing these versions may replace versions used by other sketches.
  Avoid duplicate LVGL or Arduino_GFX installations, and check the library
  versions selected in verbose build output if a different copy is picked up.

### Arduino IDE 2

1. Open **File > Preferences**. Add
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
   to **Additional boards manager URLs**, preserving any existing URLs.
2. Open **Tools > Board > Boards Manager**, find **esp32 by Espressif
   Systems**, select version **3.3.12**, and install it.
3. Open **Sketch > Include Library > Manage Libraries**. Install **GFX
   Library for Arduino** version **1.7.0** and **lvgl** version **9.2.2**;
   select those versions explicitly rather than the latest.
4. Open `firmware\ChamberHeater\ChamberHeater.ino` with **File > Open**.
   Select **Tools > Board > esp32 > ESP32S3 Dev Module**. In **Tools**, set:

   | Setting | Value |
   |---|---|
   | Flash Size | 16MB (128Mb) |
   | Flash Mode | QIO 80MHz |
   | PSRAM | OPI PSRAM |
   | Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
   | USB Mode | Hardware CDC and JTAG |
   | USB CDC On Boot | Enabled |

   Leave other settings at their ESP32S3 Dev Module defaults. These are build
   settings, not confirmation of the unknown physical board revision.
5. Choose **Sketch > Verify/Compile**. A successful build ends with the sketch
   and memory-usage summary. **Sketch > Export Compiled Binary** can write
   binaries beside the sketch. For a clean rebuild, use the CLI `--clean`
   procedure below.
6. Only with the external supply disconnected, connect the board by USB,
   select its port under **Tools > Port**, and use **Sketch > Upload**. Open
   **Tools > Serial Monitor** at **115200baud** for the USB console. Close the
   monitor before another upload if it holds the port. No upload or physical
   device operation is implied by a successful compile.

### Command line: PowerShell 7

Install Arduino CLI 1.6.1 and ensure `arduino-cli` is on `PATH`. Open
PowerShell 7, replace the example checkout path, and run:

```powershell
Set-Location 'C:\path\to\CC2ChamberTemperature2'
$index = 'https://espressif.github.io/arduino-esp32/package_esp32_index.json'
arduino-cli core update-index --additional-urls $index
arduino-cli core install 'esp32:esp32@3.3.12' --additional-urls $index
arduino-cli lib update-index
arduino-cli lib install 'GFX Library for Arduino@1.7.0' 'lvgl@9.2.2'
arduino-cli core list
arduino-cli lib list
```

Confirm the listed versions before building; stop and resolve any command
error. Define the sketch, output directory and board options in the same
PowerShell session:

```powershell
$sketch = 'firmware\ChamberHeater'
$build = Join-Path $env:TEMP 'chamber-heater-build'
$fqbn = 'esp32:esp32:esp32s3:FlashSize=16M,FlashMode=qio,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc,CDCOnBoot=cdc'
arduino-cli compile --clean --fqbn $fqbn --build-path $build $sketch
```

`--clean` discards cached build results for this build; omit it for an
incremental build. The output ends with program and memory usage and the build
directory contains the sketch binary, bootloader and partition binaries.

For upload and monitoring, disconnect external power first. Find the board's
port with `arduino-cli board list`, substitute the actual port for `COM3`,
then run:

```powershell
$port = 'COM3'
arduino-cli upload --fqbn $fqbn --port $port --input-dir $build $sketch
arduino-cli monitor --fqbn $fqbn --port $port --config baudrate=115200
```

Use **Ctrl+C** to exit the monitor. Upload uses the binaries from the preceding
successful build; rebuild after changes.

### Command line: CMD

Install Arduino CLI 1.6.1 and ensure `arduino-cli` is on `PATH`. In Command
Prompt, replace the example checkout path and run:

```cmd
cd /d "C:\path\to\CC2ChamberTemperature2"
set "INDEX=https://espressif.github.io/arduino-esp32/package_esp32_index.json"
arduino-cli core update-index --additional-urls "%INDEX%"
arduino-cli core install esp32:esp32@3.3.12 --additional-urls "%INDEX%"
arduino-cli lib update-index
arduino-cli lib install "GFX Library for Arduino@1.7.0" "lvgl@9.2.2"
arduino-cli core list
arduino-cli lib list
```

Confirm the listed versions before building; stop and resolve any command
error. In the same Command Prompt:

```cmd
set "SKETCH=firmware\ChamberHeater"
set "BUILD=%TEMP%\chamber-heater-build"
set "FQBN=esp32:esp32:esp32s3:FlashSize=16M,FlashMode=qio,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc,CDCOnBoot=cdc"
arduino-cli compile --clean --fqbn "%FQBN%" --build-path "%BUILD%" "%SKETCH%"
```

For upload and monitoring, disconnect external power first. Find the board's
port with `arduino-cli board list`, substitute the actual port for `COM3`,
then run:

```cmd
set "PORT=COM3"
arduino-cli upload --fqbn "%FQBN%" --port "%PORT%" --input-dir "%BUILD%" "%SKETCH%"
arduino-cli monitor --fqbn "%FQBN%" --port "%PORT%" --config baudrate=115200
```

Use **Ctrl+C** to exit the monitor. Upload uses the binaries from the preceding
successful build; rebuild after changes.

### Build troubleshooting

- If the board package or a library cannot be found, check the index URL,
  network access and the exact installed versions. IDE and CLI may use
  different sketchbook or data directories; check IDE Preferences and
  `arduino-cli config dump`.
- If LVGL fonts or configuration are missing, confirm the repository's
  `lv_conf.h` is beside the sketch and that LVGL 9.2.2 is the selected
  library. Do not mix configurations between the sketch and LVGL library.
- If upload cannot find or open the port, check the USB cable, selected port
  and any other serial monitor. Consult the board manufacturer's bootloader
  instructions if manual download mode is needed; do not connect USB while the
  external supply is on.
- A successful build or upload does not validate the board, wiring or safety
  functions. The physical display, touch, shared SPI, radio, sensor and power
  paths remain untested.

## Controls and logging

The 320×240 LVGL dashboard shows the measured temperature, target, heater and
fault status, power-path warning, SD status, and BLE pairing status. Use
`−`/`+` to adjust the target and `PAIR` to open local BLE pairing. `START` is
shown as `LOCKED` until the power-path and sensor guards permit it; `STOP` remains
available when running. `RESET` only clears an eligible fault and never starts
heating. Run, reset and pairing require a new touch contact; a touch-read error
suppresses touch input until a valid release.
The screen, touch coordinates, and interaction timing have not been verified on
the physical board.

The USB console is line-oriented at 115200baud: `HELP`, `STATUS`, `GET SET`,
`SET <temperature>`, `START`, `STOP` and `RESET`. Setpoints are 20–90°C;
changes are saved only while idle. `RESET` does not start heating. Commands
other than `STOP` are limited to one every 250ms. The console has not been
tested on the device; use USB only with the external supply disconnected.

The timer supervises both loop and sensor-task progress; MAX31865 diagnostics,
sensor plausibility, overtemperature and heating-failure checks are implemented.
The thresholds are software settings, not measured shutdown guarantees.
The screen uses ST7789 and CST816D; the LCD and microSD share SPI. SD writes
are queued to a worker and use `chamber-v2.csv` with columns
`ms,utc,tempC,set,duty,load,fault`.
`ms` is monotonic uptime. UTC is blank unless a recent SNTP synchronization is
valid; SNTP is unauthenticated. A shared-SPI stall can still delay the UI and
trip supervision.

## Wireless provisioning

Wi-Fi requires complete credentials; BLE pairing must be initiated locally.
Neither service has been verified on the board. Local Wi-Fi provisioning is
available through the USB console after its manager starts. Disable terminal
echo and do not put secrets in shell history or logs. For each item send
`PROVISION <name> <byte-length>`, wait for `READY HEX`, send the hexadecimal
encoding of the exact item bytes followed by a newline, then wait for
`OK PROVISION`:

| Name | Item bytes |
|---|---|
| `SSID` | Network name, 1–32 bytes |
| `PASSWORD` | Printable ASCII, 8–63 bytes |
| `CERT` | PEM server certificate, up to 4096 bytes |
| `KEY` | Unencrypted PEM server private key, up to 4096 bytes |
| `TOKEN` | 64 lowercase hexadecimal ASCII characters representing 32 random bytes |

Hex-encode the token's 64 ASCII characters for the provisioning frame; use
the original token in `Authorization: Bearer <token>`. Generate it with a
cryptographically secure generator. The certificate must identify the
hostname; clients must verify its chain and hostname. Credentials are stored
in Preferences/NVS; encryption at rest is not established. `ERASE WIFI`
removes the stored settings. Errors are reported over USB.

HTTPS accepts `POST /command` on port 443 and requires the bearer token for
every command. BLE uses Nordic UART Service
(`6e400001-b5a3-f393-e0a9-e50e24dcca9e`), with locally initiated touchscreen
passkey pairing and authenticated LE Secure Connections. `ERASE BLE` is
unavailable until the BLE manager is running. A slow HTTPS client can occupy
the single session; network loss or a lost response does not itself stop
heating, and a command may already have executed. Wireless interoperability,
timing and behavior have not been tested on the board.
