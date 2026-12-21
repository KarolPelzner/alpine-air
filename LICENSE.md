# Licensing

| Part | Licence | Text |
|---|---|---|
| Hardware design files (`hardware/`: `*.kicad_*`, BOM, schematic and PCB PDFs, enclosure files) | CERN-OHL-S-2.0 | `LICENSES/CERN-OHL-S-2.0.txt` |
| Documentation (`README.md` files, images) | CC-BY-SA-4.0 | `LICENSES/CC-BY-SA-4.0.txt` |
| Firmware (`firmware/`; ESP-IDF with esp-zigbee-sdk) | GPL-3.0-or-later | `LICENSES/GPL-3.0-or-later.txt` |

## Excluded: Espressif's Zigbee libraries

The GPL covers the Alpine Air firmware source in `firmware/`. It does not cover the Zigbee stack.

The firmware builds against Espressif's `esp-zigbee-lib` and `esp-zboss-lib` (the ZBOSS stack). The ESP-IDF component manager downloads both as precompiled binaries at build time. They are not part of this repository and are excluded from the licences above. They keep their own licence terms, which are listed on each component's page in the [ESP Component Registry](https://components.espressif.com/).

A built firmware image contains these libraries. If you distribute a binary, their terms apply to it as well as the GPL.

Copyright (c) 2026 Karol Pelzner, Alpine Systems. See `NOTICE` for the full notice, the warranty disclaimer and the source location.
