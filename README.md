# Alpine Air

An open source indoor air quality node: one small box per room that measures CO2, particulates, VOC, NOx, formaldehyde, temperature, humidity, pressure, sound level and presence, and reports them over Zigbee.

![Alpine Air board, revision 0.16](https://alpinesystems.ch/assets/alpine-air-board-rev016.jpg)

![Exploded view: vented cover, SEN68, board, back plate](https://alpinesystems.ch/assets/alpine-air-exploded-rev016-en.webp)

Rendered from the KiCad board and the enclosure CAD files in this repository. The SEN68 is drawn as a plain block.

Project page: [alpinesystems.ch](https://alpinesystems.ch/projects/alpine-air.html)

**Status: board revision 0.16, firmware 0.1.0. Nothing here has been built yet.** The PCB is routed and passes DRC but has not been reviewed by hand or manufactured; the firmware has not run on hardware. Treat both as work in progress.

## What is in this repository

| Folder | Content |
|---|---|
| [`hardware/`](hardware/) | KiCad 7 project (five-sheet schematic, routed 4-layer PCB, 100 × 70 mm), footprints, 3D models, BOM, schematic and layer PDFs, enclosure concept. Details in [`hardware/README.md`](hardware/README.md) |
| [`firmware/`](firmware/) | ESP-IDF Zigbee firmware that detects the fitted sensors at start-up. Details in [`firmware/README.md`](firmware/README.md) |
| `LICENSES/`, `LICENSE.md`, `NOTICE` | Licence texts and notices |

## The board

- **ESP32-C6 Super Mini** as the controller: Zigbee 3.0, with Thread and Wi-Fi in the same chip. Its USB-C is for flashing and logs.
- **Power on its own USB-C**, fused, with a separate low-noise 3.3 V regulator for the sensors.
- **Every sensor is optional**, and the firmware finds out at start-up what is fitted.
- **Four I2C pin headers and a Qwiic port** for extra sensors.
- **WS2812B status LED, buzzer and a button** for pairing and alerts without a phone.

## Two ways to build it

The same PCB takes each sensor either as a chip soldered to the board or as a common breakout board plugged onto a pin header that sits over the chip footprint. Fit one or the other per position, never both.

| Function | Variant 1: SMD | Variant 2: breakout boards |
|---|---|---|
| CO2 | SCD41 or SCD43 soldered (U5) | TENSTAR-style SCD40 / SCD41 board on J11 |
| Temperature, humidity | SHT45 soldered on the edge tab (U6) | Adafruit-style SHT4x breakout on J15 |
| Pressure | BMP280 soldered (U7) | GY-BMP280 module on J12 |
| Sound level | ICS-43434 soldered (U8) | INMP441 module on J8 |
| Particulates, VOC, NOx, formaldehyde | Sensirion SEN6x module on a cable (J2) | same |
| Presence | HLK-LD2410C radar on socket J9 | same |
| Controller | ESP32-C6 Super Mini on pin headers | same |
| Suits | machine assembly; the SHT45 sits on its own thermally decoupled tab | hand assembly without soldering fine-pitch sensor packages; modules from the usual hobby shops |

The two variants can be mixed position by position, and the firmware is the same for both.

## Licence

| Part | Licence |
|---|---|
| Hardware (`hardware/`) | CERN-OHL-S-2.0 |
| Firmware (`firmware/`) | GPL-3.0-or-later |
| Documentation and images | CC BY-SA 4.0 |

Espressif's Zigbee libraries (`esp-zigbee-lib`, `esp-zboss-lib`) are excluded from these licences. The firmware build downloads them as precompiled binaries, and they keep their own licence terms; see [`LICENSE.md`](LICENSE.md).

Copyright (c) 2026 Karol Pelzner, Alpine Systems. See [`LICENSE.md`](LICENSE.md) and [`NOTICE`](NOTICE).
The name "Alpine Systems" and its logo are not licensed.
