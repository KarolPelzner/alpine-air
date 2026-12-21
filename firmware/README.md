# Alpine Air firmware

Zigbee firmware for the Alpine Air board (rev 0.16, ESP32-C6 Super Mini), written for ESP-IDF with Espressif's esp-zigbee-sdk.

At start-up the firmware probes every sensor position on the board. Whatever it finds decides which Zigbee clusters the device offers, so the same binary runs on a board with one sensor and on a fully populated one, soldered chips or plug-in breakouts alike.

**Status: version 0.1.0, not yet run on hardware.** Every source file passes a compiler syntax check against the ESP-IDF v5.3.2, esp-zigbee-lib 1.6.9 and led_strip 3.1 headers, and the conversion code passes the unit tests in `test/`. A full `idf.py build` and a test on a real board are still to be done.

## What is detected, and how

| Position | Part | Detection | Gives |
|---|---|---|---|
| J2 | Sensirion SEN63C, SEN65, SEN66, SEN68 (SEN62 and SEN69C untested) | answers on I2C 0x6B, model read from its product name | PM1 / PM2.5 / PM4 / PM10, and depending on the model VOC index, NOx index, formaldehyde, CO2 |
| U5 or J11 | Sensirion SCD40, SCD41, SCD43 | answers on I2C 0x62 | CO2 |
| U6 or J15 | Sensirion SHT4x | answers on I2C 0x44, serial number readable | temperature, humidity |
| U7 or J12 | Bosch BMP280 or BME280 | answers on I2C 0x76 (or 0x77), chip ID 0x58 / 0x60 | pressure (BME280 also humidity) |
| U8 or J8 | TDK ICS-43434 or INMP441 module | I2S data line carries noise; an empty position reads all zeros | sound level, LAeq in dB(A) |
| J9 | Hi-Link HLK-LD2410C | report frames on the UART, or an answer to a command | presence |

The result is printed on the console at every start. The log looks like this (example):

```
I (1890) alpine_air: Looking for sensors:
I (3420) alpine_air:   [x] J2  SEN6x module             SEN68 (0x6B)
I (3940) alpine_air:   [x] U5 / J11  CO2                SCD41 (0x62)
I (3960) alpine_air:   [x] U6 / J15  temp / humidity    SHT4x (0x44)
I (3990) alpine_air:   [x] U7 / J12  pressure           BMP280 (0x76)
I (4400) alpine_air:   [ ] U8 / J8  microphone          not fitted
I (5910) alpine_air:   [x] J9  LD2410C radar            serial data present
```

Where several sensors measure the same thing, the best placed one is used: temperature and humidity come from the SHT4x, then SCD4x, then BME280, then SEN6x; CO2 comes from the SCD4x, then the SEN6x. With a pressure sensor fitted, the SCD4x is given the ambient pressure once a minute. Devices found on the spare I2C headers that the firmware does not know are listed in the log and otherwise ignored.

A sensor that stops answering after start-up is reported as invalid over Zigbee, the status LED flashes magenta, and the firmware keeps trying to read it.

## Zigbee device

Router (the board is USB powered, so it extends the mesh), manufacturer `Alpine Systems`, model `AlpineAir`. Endpoint numbers are fixed; an endpoint or cluster only exists if its sensor was found.

| Endpoint | Cluster | Value |
|---|---|---|
| 1 | Basic, Identify | |
| 1 | On/Off (0x0006) | status LED on or off |
| 1 | Temperature Measurement (0x0402) | 0.01 °C |
| 1 | Relative Humidity (0x0405) | 0.01 % |
| 1 | Pressure Measurement (0x0403) | hPa, plus ScaledValue in 0.1 hPa |
| 1 | Carbon Dioxide (0x040D) | fraction of one (ppm × 10⁻⁶) |
| 1 | PM2.5 (0x042A) | µg/m³ |
| 1 | Occupancy Sensing (0x0406) | presence |
| 10, 11, 12 | Analog Input (0x000C) | PM1, PM4, PM10 in µg/m³ |
| 13, 14 | Analog Input | VOC index, NOx index |
| 15 | Analog Input | formaldehyde in ppb |
| 16 | Analog Input | sound level LAeq in dB(A), averaged between two updates |

The standard clusters on endpoint 1 are understood by ZHA and Zigbee2MQTT as they are. The Analog Input endpoints carry a description and unit, but a coordinator needs a small device definition (ZHA quirk or Zigbee2MQTT external converter) to show them under proper names; that definition is not written yet.

If you change the fitted sensors after pairing, the endpoints change. Remove the device from the coordinator and pair it again.

## LED, button, buzzer

| Status LED | Meaning |
|---|---|
| dim white | starting, probing sensors |
| blue, blinking | looking for a Zigbee network |
| green / yellow / red | joined; CO2 below 1000 ppm and PM2.5 below 15 µg/m³ / above / above 1500 ppm or 35 µg/m³ |
| dim cyan | joined, no CO2 or particle sensor fitted |
| magenta flash every 4 s | a detected sensor stopped answering |
| white, fast blinking | Identify requested by the coordinator |

- **Short press:** status LED off or on (also switchable over Zigbee, remembered across restarts).
- **Hold 5 s:** leave the network and start pairing again.
- **Buzzer:** one beep at power-up, two rising tones when a network was joined. An optional CO2 alarm is in `menuconfig` and off by default.

## Build and flash

Needs ESP-IDF v5.3 or newer in the 5.x line. The Zigbee libraries and the LED driver are fetched by the component manager on the first build.

```
cd firmware
idf.py set-target esp32c6
idf.py build
idf.py -p <port> flash monitor
```

Connect the USB-C of the ESP32-C6 Super Mini for flashing and logs; power the board through J1 as well if sensors are fitted. Put the coordinator into pairing mode and the node joins on its own.

Settings are under `idf.py menuconfig` → *Alpine Air*: update interval, LED brightness, CO2 alarm, microphone sensitivity and sound level correction.

The firmware is pinned to the 1.6 line of esp-zigbee-lib. Version 2 of the SDK has a different API and would need a port.

## Source layout

| File | Purpose |
|---|---|
| `main/board.h` | pin map of rev 0.16, from the schematic |
| `main/main.c` | start-up, detection, measuring loop, choice of sources |
| `main/sensors.c`, `i2c_bus.c` | SEN6x, SCD4x, SHT4x, BMP280 / BME280 drivers |
| `main/mic_spl.c`, `aweight.c` | I2S microphone, fixed-point A-weighting filter, LAeq |
| `main/ld2410.c`, `ld2410_parser.c` | radar |
| `main/ui.c` | LED, buzzer, button |
| `main/zb_device.c` | Zigbee endpoints, clusters, commissioning |
| `main/sensor_math.c` | conversion and CRC code without hardware access |
| `test/` | PC-side unit tests: `make -C test` (needs only gcc) |
| `tools/gen_aweight.py` | generates the A-weighting coefficients |

## Sound level

48 kHz sampling, A-weighting as three fixed-point biquads (the ESP32-C6 has no FPU). Against the IEC 61672-1 curve the filter is within 0.1 dB up to 2 kHz, +0.3 dB at 4 kHz and +0.7 dB at 8 kHz. The absolute level rests on the nominal microphone sensitivity (−26 dBFS at 94 dB SPL, ±1 dB for the ICS-43434, ±3 dB for the INMP441) and on the sound port of the enclosure, so treat it as indicative until compared with a calibrated meter. No audio leaves the device, only the level.

## Not done yet

- Build with ESP-IDF and test on hardware.
- Device definitions for ZHA and Zigbee2MQTT (names and units of the Analog Input endpoints).
- Over-the-air update.
- Temperature offset for self-heating inside the enclosure.
- SEN6x fan cleaning and device status, SCD4x calibration commands.

## Licence

GPL-3.0-or-later, see `../LICENSES/GPL-3.0-or-later.txt`. Copyright (c) 2026 Karol Pelzner, Alpine Systems.
The GPL covers the source in this folder only. Espressif's Zigbee libraries (`esp-zigbee-lib`, `esp-zboss-lib`) are excluded: the component manager downloads them as precompiled binaries at build time, they are not part of this repository, and they keep their own licence terms. A built firmware image contains them, so those terms apply to it as well. See `../LICENSE.md`.
