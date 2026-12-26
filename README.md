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
not an implemented operating mode. The reference's proposed external connector
and power mux require further design and review. GPIO47 and GPIO48 are already
used by the 2-inch board's touch I2C bus, so the reference's power-status pins
cannot be copied. Check both [manufacturer schematics](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2/Resources-And-Documents)
against the actual board before selecting any pins. The 2-inch board has a
battery charger, not the reference board's AXP2101 PMIC.

**Current firmware deliberately disables heating:** no reviewed 2-inch
external-power status circuit or pin is assigned. `START` is rejected from
every interface, and the screen displays `POWER PATH NOT VERIFIED`. Do not
bypass this guard. Wi-Fi and BLE startup are independent of this guard.
A reviewed power path, validated sensing and qualified review of the complete
heater design are required before operation. The sketch has compiled, but the
display, touch, shared SPI bus, radios, sensor timing and physical safety have
not been tested on hardware.

## Files and build

- `docs\Chamber Heater Controller - Complete Design (Waveshare ESP32-S3-Touch-LCD-2).docx`:
  design and outstanding safety work.
- `firmware\ChamberHeater\`: Arduino sketch, helper modules and LVGL configuration.
- `tests\`: host checks and stubs.
- `hardware\schematic\` and `hardware\bom\`: proposed schematic source and
  parts list; neither establishes mains safety.
- `docs\design-sources.md`: build and validation instructions.

Build with Arduino-ESP32 3.3.12, GFX Library for Arduino 1.7.0, and LVGL
9.2.2. Keep `lv_conf.h` with the sketch and its headers. Select ESP32S3
Dev Module, 16MB flash, OPI PSRAM, QIO, 16M Flash
(3MB APP/9.9MB FATFS), Hardware CDC and JTAG, and USB CDC On Boot. The source
documentation gives host-check and schematic-generation commands.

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
`ms,utc,tempC,set,duty,load,fault`, leaving existing `chamber.csv` untouched.
`ms` is monotonic uptime. UTC is blank unless a recent SNTP synchronization is
valid; SNTP is unauthenticated. A shared-SPI stall can still delay the UI and
trip supervision.

## Wireless provisioning

Wi-Fi HTTPS and BLE services are enabled independently of heater power-path
verification. Wi-Fi requires complete credentials; BLE pairing must be
initiated locally. Neither service has been verified on the board. Local
Wi-Fi provisioning is available through the USB console after its manager
starts. Disable terminal echo and do not put
secrets in shell history or logs. For each item send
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
