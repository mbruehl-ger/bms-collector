# Third-Party Notices

BMS Collector is licensed under the MIT License (see `LICENSE`). This file lists
third-party software, protocol references, and test data used by or referenced
from this project, together with their licenses and copyright notices.

Full license texts are available in the `licenses/` directory:

- `licenses/MIT.txt` — MIT License
- `licenses/Apache-2.0.txt` — Apache License 2.0
- `licenses/Zlib.txt` — zlib License
- `licenses/LGPL-2.1.txt` — GNU Lesser General Public License v2.1

## 1. Firmware dependencies

These libraries are compiled into the ESP32 firmware via PlatformIO
(`platformio.ini`):

| Component | Version | License | Copyright / Notice |
|---|---|---|---|
| ArduinoJson | 6.21.5 | MIT | Copyright (c) 2014-2026 Benoit BLANCHON |
| PubSubClient | 2.8 | MIT | Copyright (c) 2008-2020 Nicholas O'Leary |
| NimBLE-Arduino | 2.5.1 | Apache-2.0 | Copyright h2zero and contributors |
| Arduino-ESP32 framework (`framework-arduinoespressif32`) | 3.20017.241212 | LGPL-2.1-or-later | Copyright Espressif Systems (Shanghai) CO LTD and contributors |

The Arduino-ESP32 framework includes ESP-IDF and other components that are
distributed under their own licenses (predominantly Apache-2.0, MIT/BSD and
LGPL-2.1-or-later). Their upstream license files apply; see the corresponding
PlatformIO framework package.

## 2. Flasher / Web Flasher dependencies

`flasher/make-flasher.js` bundles **esptool-js** into the generated
`bms-collector.html`. The generated HTML is a build artifact and is not tracked
in this repository, but if it is distributed, the notices below must be
included with it. The generator embeds this notice file and the license texts
in the generated page.

| Component | Version | License | Copyright / Notice |
|---|---|---|---|
| esptool-js | 0.7.1 | Apache-2.0 | Copyright Espressif Systems (Shanghai) CO LTD and contributors |
| pako (bundled by esptool-js) | 2.1.0 | MIT AND Zlib | MIT: Copyright (C) 2014-2017 Vitaly Puzrin and Andrei Tuputcyn; Zlib: Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler |
| atob-lite (bundled by esptool-js) | 2.0.0 | MIT | Copyright (c) Hugh Kennedy |
| esp-flasher-stub (bundled by esptool-js) | 2.2.0 | Apache-2.0 OR MIT | Copyright Espressif Systems (Shanghai) CO LTD and contributors |

## 3. Protocol references and test fixtures

The BMS protocol helpers and drivers in `src/bms/` were implemented for this
project using public protocol descriptions, captured protocol traffic, and the
projects listed below as references. Where test frames were taken from an
upstream project's test suite, their origin is noted here:

| Project | License | Copyright / Notice | Usage |
|---|---|---|---|
| `patman15/aiobmsble` | Apache-2.0 | Copyright (c) 2024-present Patrick Loschmidt | Protocol reference for Daly, Seplos V2/V3, PACE and JK; captured test frames in `test/daly_protocol_test.cpp`, `test/seplos_v2_protocol_test.cpp`, `test/seplos_protocol_test.cpp`, `test/pace_protocol_test.cpp` |
| `fl4p/batmon-ha` | MIT | Copyright (c) 2024 Fabian Schlieper | Daly protocol notes (`doc/dev/DALY_PROTOCOL.md`) and reference fixtures |
| `syssi/esphome-jk-bms` | Apache-2.0 | Copyright syssi and contributors | JK protocol reference; legacy 16S test frame in `test/jk_protocol_test.cpp` |
| `syssi/esphome-seplos-bms` | Apache-2.0 | Copyright syssi and contributors | Seplos V2/V3 protocol reference and test frames in `test/seplos_v2_protocol_test.cpp`, `test/seplos_protocol_test.cpp` |
| `syssi/esphome-jbd-bms` | Apache-2.0 | Copyright syssi and contributors | JBD protocol reference |
| `patman15/BMS_BLE-HA` | Apache-2.0 | Copyright Patrick Loschmidt and contributors | BLE protocol references |
| `mr-manuel/venus-os_dbus-mqtt-battery` | MIT | Copyright (c) 2022 Manuel | Victron Venus OS MQTT topic layout reference |
| `mr-manuel/venus-os_dbus-serial-battery` | No explicit license file in upstream repository | — | Topic-layout reference only; no source code copied |

Notes:

- `test/jbd_protocol_test.cpp`, `test/neey_protocol_test.cpp` and
  `test/mqtt_format_test.cpp` use synthetic or project-authored test data.
- Protocol facts (register addresses, frame formats, scaling/offset values) are
  functional specifications; the implementations were rewritten in C++ for
  this project. The upstream attribution is retained for transparency and to
  cover any adapted logic, test captures, or documentation.
- No GPL-licensed source code was incorporated into this project. The only
  LGPL component is the Arduino-ESP32 framework listed above.

## 4. License texts

- MIT License: `licenses/MIT.txt` (project `LICENSE` contains the MIT license
  with this project's copyright notice)
- Apache License 2.0: `licenses/Apache-2.0.txt`
- zlib License: `licenses/Zlib.txt`
- GNU LGPL v2.1: `licenses/LGPL-2.1.txt`
