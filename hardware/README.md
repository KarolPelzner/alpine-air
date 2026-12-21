# Alpine Air

Modular, open source indoor air quality monitor. An ESP32-C6 Super Mini board (Zigbee, Thread or Wi-Fi, chosen in firmware) reads soldered or plug-in sensors; firmware detects what is fitted at start-up.

Status: **rev 0.16. Schematic complete. PCB: 100 × 70 mm, placed by hand, routed (autorouter first pass), DRC clean. Not yet reviewed by hand or built.**

| Function | Chip on the board | Plug-in alternative |
|---|---|---|
| PM, VOC, NOx, formaldehyde | – | Sensirion SEN6x module, cable to J2 (same JST GH connector as on the module) |
| CO2 | U5: SCD41 or SCD43 | TENSTAR-style SCD40 / SCD41 board on 4-pin header J11, sitting over U5 |
| Temperature / humidity | U6: SHT45 on a narrow PCB finger | Adafruit-style SHT4x breakout on header J15, hanging over the cut-out |
| Pressure | U7: BMP280 (I2C 0x76) | GY-BMP280 module (same address) on 6-pin header J12, sitting over U7 |
| Sound level | U8: ICS-43434 | INMP441 module (round, 2 x 3 pins) on J8, sitting over U8 |
| Presence | – | HLK-LD2410C on 2.54 mm socket J9 |
| Extra I2C sensors | – | Pin headers J3, J4, J13, J14 (3V3, GND, SCL, SDA), each with a clear breakout area; Qwiic port J7 |
| User interface | WS2812B-2020 RGB LED (D2), buzzer (BZ1), 6 × 6 mm through-hole button with long stem (SW1) | – |

For each sensor fit the chip **or** the breakout, never both: they share an address and the breakout covers the chip footprint.

## Files
| File | Purpose |
|---|---|
| `AlpineAir.kicad_pro` | KiCad 7 project: net classes and board constraints |
| `AlpineAir.kicad_sch`, `02_…` to `05_….kicad_sch` | Five-sheet schematic (sheet 1 is the cover and top of the hierarchy) |
| `AlpineAir.kicad_pcb` | Routed 4-layer board (KiCad 7 format; opens in newer versions) |
| `lib/AlpineAir.pretty/` | Project footprints: ESP32-C6 Super Mini, INMP441 module |
| `lib/3d/` | Project 3D models (STEP), all estimated from datasheet or photo dimensions |
| `docs/AlpineAir_Schematic_rev0.16.pdf` | Schematic printout |
| `docs/AlpineAir_PCB_layers_rev0.16.pdf` | Top with silkscreen, ground plane, inner routing layer, bottom, assembly drawing |
| `docs/AlpineAir_DRC_report_rev0.16.txt` | KiCad DRC report of the routed board |
| `docs/AlpineAir_assembly_rev0.16.step` | 3D export of the placed board |
| `mech/` | Enclosure concept (STEP, STL); the assembly STEP is zipped because of its size |
| `AlpineAir_BOM.csv` | Bill of materials (60 parts) |
| `docs/AlpineAir_render_rev0.16.jpg` | 3D view of the board |
| `../LICENSE.md`, `../NOTICE`, `../LICENSES/` | Licensing (repository root) |

## Plug-in pin order (pin 1 is marked on the silkscreen; every pin is labelled)
| Header | Takes | Pins 1 → n | Wiring on this board |
|---|---|---|---|
| J11 | TENSTAR SCD40 / SCD41 board | GND, VCC, SCL, SDA | VCC = 3.3 V |
| J15 | Adafruit-style SHT4x | VIN, 3Vo, GND, SCL, SDA | VIN = 3.3 V, 3Vo not connected |
| J12 | GY-BMP280 module (3.3 V version) | VCC, GND, SCL, SDA, CSB, SDO | VCC = 3.3 V; CSB tied to 3.3 V (I2C mode); SDO tied to GND (address 0x76) |
| J8 | INMP441 module (2 x 3, rows 7.62 mm apart) | 1 SCK, 2 WS, 3 L/R (left row); 4 SD, 5 VDD, 6 GND (right row) | L/R to GND (left channel), VDD = 3.3 V |
| J9 | HLK-LD2410C radar | TX, RX, OUT, GND, VCC | 2.54 mm pitch; VCC = 5 V; TX is the radar's output |
| J3, J4, J13, J14 | extra I2C sensors | 3V3, GND, SCL, SDA | sensor rail, shared bus |
| J7 (Qwiic) | extra I2C sensors | GND, 3V3, SDA, SCL | sensor rail, shared bus |

**Check your board before soldering.** Other makers use other orders, and the direction depends on which way up the board is mounted.

## Status LED
D2 is a **WS2812B-2020** (the 2 × 2 mm version of the usual addressable RGB LED): one data wire from IO14, supplied from 5 V, no level shifter. The 2020-size parts accept a logic high from 2.7 V at a 5 V supply, so a 3.3 V output drives them directly. Buy a variant whose datasheet states VIH = 2.7 V; the "-V1/W" variant specifies 0.7 × VDD and is not guaranteed to work. Pins: 1 DOUT (unused), 2 GND, 3 DIN, 4 VDD.

## Placement
The board is 100 × 70 mm and hangs with its long sides horizontal. The bottom edge carries only the power USB-C; every other external connector is on the left or right edge; the SEN6x connector is on the top edge.

| Edge | Connectors |
|---|---|
| Bottom | J1, power USB-C (centred). Its shell protrudes 1.5 mm beyond the PCB so it reaches through the case wall |
| Left | USB of the ESP32 board (programming; its front sits 0.5 mm inside the PCB edge), J13 (I2C header), J7 (Qwiic) |
| Right | J14, J3, J4 (I2C headers, 12 mm apart) |
| Top | J2, SEN6x (top right) |
| Inside the board | J6 (UART debug), J9 (radar socket), breakout headers J8, J11, J12, J15 |

- **Breakout areas:** each edge I2C header (J13, J14, J3, J4) has a clear area of about 16 × 12.5 mm on its inner side with no tall parts, drawn on the `User.Drawings` layer. A small breakout plugged onto the header lies over that area.
- **Top band, warm:** ESP32 board (top left, antenna keep-out to its right), sensor regulator, radar socket (the module lies over the board, away from the socket).
- **Centre band, cool:** microphone, CO2 and pressure positions.
- **Bottom:** button and LED (left), power input (centre), buzzer and its driver (centre-right).
- **SHT45:** on a 4 × 7.2 mm island held by a 1.7 mm wide neck in the cut-out bottom-right corner, with only its 100 nF capacitor. Four 0.2 mm tracks run through the neck on the top layer; no vias, no inner copper, no pour. The SHT4x breakout header J15 is on the main board; the breakout hangs over the cut-out.

**Known compromise:** Sensirion recommends placing the SEN6x below heat sources. With its connector on the top edge, the module will most likely sit above the board, in rising warm air. Mount it to the right, away from the warm top-left corner, with its inlets and outlet ducted straight to the outside and sealed from the rest of the enclosure.

This placement has not been checked by thermal simulation or measurement.

## Silkscreen
- Pin names next to every header and connector (the fine-pitch SEN6x and Qwiic connectors have a legend instead).
- Each position is named, and each breakout header says which board it takes.
- Silkscreen positions are as placed by hand. Reference designators without a free spot (R2, R14, R19, U8, and U6 / C15 on the island) are on the assembly drawing only.
- 4 layers planned (top, ground plane, inner routing, bottom). All resistors, capacitors and ferrite beads are 0603; the fuse is 1206.

## 3D models
- Every footprint has a 3D model except the four mounting holes. Standard parts use KiCad's own 3D library, checked against KiCad 7.0.11.
- The INMP441 position (J8) shows two standard 1 × 3 pin headers.
- Estimated models in `lib/3d/` (simple envelopes): SCD4x, SHT4x, ICS-43434, 2020-size LED, ESP32-C6 Super Mini on pin headers, HLK-LD2410C on its socket, Qwiic connector.
- Breakout boards are attached to their headers as **hidden** models (TENSTAR SCD4x, Adafruit SHT4x, GY-BMP280, INMP441 module). Tick them in the footprint's 3D model list to see the plug-in variant.
- SW1 uses KiCad's 13 mm tall button model; the intended part is 17 mm tall (see Enclosure).

## Enclosure (concept, `mech/`)
- Shell and wall plate as STEP and STL, plus an assembly with the placed board and a SEN6x placeholder.
- Outer size 104.8 × 122.8 × 26 mm, 2 mm walls. **The walls sit at the PCB edge** (0.4 mm gap).
- Electronics chamber below; SEN6x chamber above, sealed by a divider wall with a notch for the SEN6x plug.
- Vents: inlets low on the front and through the bottom face (one directly under the SHT45 finger); outlets high on the front under the divider. SEN6x: inlet low on the right face, outlet high on the left face.
- Openings: power USB-C (bottom), programming USB-C sized for the plug body and Qwiic (left), cable windows over the four I2C headers, microphone port, LED window, buzzer holes, 4.2 mm hole for the button stem. Thin, vent-free wall in front of the radar.
- **Button:** a 6 × 6 mm through-hole tactile switch 17 mm tall ends flush with the front. Shorter stems need a printed cap.
- Checked: the board's 3D export placed in the case collides with neither shell nor plate; 2.2 mm clearance above the tallest part (radar module).
- Not done: screw bosses, SEN6x gasket or duct, light pipe, printability. The SEN6x placeholder is an estimated 55 × 41 × 21 mm.

## Power and programming
- **J1** (USB-C) powers the board: 5 V, charger rated ≥ 1.5 A.
- **The USB-C on the ESP32-C6 Super Mini** is for flashing and logs. D4 stops J1 from back-feeding the PC.
- Reset and boot buttons are on the Super Mini. It has no reset pin.

## GPIO map (side headers of the Super Mini)
| Signal | GPIO |
|---|---|
| I2C SDA / SCL | IO2 / IO3 |
| I2S BCLK / WS / SD | IO4 / IO5 / IO0 |
| Radar: MCU RX / MCU TX / OUT | IO1 / IO7 / IO19 |
| LED data | IO14 |
| Buzzer PWM | IO20 |
| Button | IO18 |
| UART0 debug (J6) | TX IO16, RX IO17 |
| Spare | IO6 |

## Routing
- **Stack:** top (parts, signals), inner 1 solid ground plane, inner 2 routing, bottom (ground pour, a few tracks).
- **Track widths:** 0.1 mm for all digital signals and the low-power 3.3 V from the ESP32 board; 0.2 mm for the sensor rail, the radar supply and ground stubs; 0.3 mm for the SEN6x and MCU feeds; 0.5 mm for 5 V. Clearance 0.125 mm (0.2 mm around 5 V). Vias 0.6 / 0.3 mm.
- **Ground:** inner plane, pours on top and bottom, 265 stitching vias on a 4 mm grid. No pour, vias or inner copper on the SHT45 island and neck.
- **How it was made:** placement and the four neck tracks are hand-made; the rest was autorouted (Freerouting 1.9) and the ground vias added by script. The two neck tracks that stopped inside the neck (3.3 V and ground) were extended straight up by 1.5 to 1.7 mm so they could be picked up outside it.
- **DRC (KiCad 7, project rules):** 0 unconnected, 0 clearance / short / edge errors. Remaining notes are library-comparison warnings and one silkscreen line of the BMP280 footprint clipped by solder mask.
- **Fab limits needed:** 0.1 mm track and 0.1 mm gap capability (typical minimum for 4-layer boards is 0.09 to 0.1 mm), copper 0.2 mm from the routed edge at the neck.
- **Review before ordering:** an autorouted board is a first pass. Look at the 5 V path from J1 to the top of the board, the sensor rail (0.2 mm, carries up to about 0.45 A in short peaks), and track routing near the antenna.

## Verify before ordering boards
- **WS2812B-2020 variant:** VIH = 2.7 V in its datasheet, and its pin order against the footprint.
- **TENSTAR SCD4x board, GY-BMP280 module, INMP441 module, Adafruit SHT4x:** sizes, header-to-sensor distances and row spacing are estimates. Measure the boards you will use.
- **GY-BMP280:** buy the 3.3 V version; listings often mix up BMP280 and BME280 (either works).
- **Breakout areas:** check that the breakouts you plan to use on J3, J4, J13, J14 fit in 16 × 12.5 mm.
- **USB positions** against your case wall thickness: power USB 1.5 mm outside the PCB, programming USB flush with the PCB edge.
- **SHT45 island:** the 1.7 mm neck is fragile; ask the board house about minimum routed-slot corner radius and handle that corner with care. The keep-out under the sensor body was removed, so two tracks pass under it.
- **Super Mini footprint:** 15.24 mm row spacing assumed.

## Licence
Hardware: CERN-OHL-S-2.0. Documentation: CC BY-SA 4.0. Firmware (in `../firmware/`): GPL-3.0-or-later, with Espressif's Zigbee libraries excluded. See `../LICENSE.md` and `../NOTICE`.
The name "Alpine Systems" and its logo are not licensed.
