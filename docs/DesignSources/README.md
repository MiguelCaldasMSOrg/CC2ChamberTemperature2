# Chamber Heater Controller - design sources

Companion files for the current Waveshare ESP32-S3-Touch-LCD-2 design. Read
"Appendix B. Project handover" in the Word document first; it explains the requirements,
locked decisions, history and open items.

## schematic/
- sch2.py      drawing engine: symbols, wires, junctions, netlist extraction and verify()
- sch3.py      extra symbols (relay, triac, opto, modules) on top of sch2.py
- circuits5.py 2" board sheet: build() draws it, expected() is the intended netlist

Run (Python 3 + matplotlib):  cd schematic && python3 circuits5.py
It writes schematic.png and prints "issues 0" when the drawn netlist matches expected().

## firmware/
- ChamberHeater.ino          2" board
- stub/                 minimal headers used only for an offline syntax check:
  g++ -std=gnu++17 -fsyntax-only -nostdinc -nostdinc++ -Istub -x c++ ChamberHeater.ino
Real build: Arduino-ESP32 core 3.x + "GFX Library for Arduino" 1.5.x, ESP32S3 Dev Module,
16MB flash, OPI PSRAM, QIO, 16M Flash (3MB APP/9.9MB FATFS), USB CDC On Boot enabled.
Neither sketch has been compiled with the real toolchain or run on hardware yet.

## bom/
- bom.json  parts list: refs, qty, desc, sup(plier), code, gross
  (EUR incl. 23 % VAT), opt(ional), stock note, board. Prices/stock checked 23 Dec 2026.
