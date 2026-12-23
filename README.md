# BMS Collector — ESP32 BLE BMS Data Logger

ESP32 (ESP-WROOM-32) collects data from multiple JBD / JK / Daly / Seplos (V2+V3)
/ PACEEX BLE BMS units and Neey/EnerKey active balancers, serves a web UI for
monitoring & configuration, and publishes via MQTT in Victron Venus OS format.

**No display, no buttons** — everything via Web UI.

## Firmware Download

Prebuilt merged images for **v1.16** are committed under [`firmware/`](firmware/) — flash at `0x0` with DIO / 80 MHz / 4 MB:

| Board | Image | Notes |
|-------|-------|-------|
| ESP32 classic (ESP-WROOM-32 / DevKitC / clones) | [`firmware/bms-collector-v1.16-esp32.bin`](firmware/bms-collector-v1.16-esp32.bin) | bootloader @ 0x1000, 4 MB layout |
| ESP32-C3 SuperMini (ESP32-C3FN4) | [`firmware/bms-collector-v1.16-esp32c3.bin`](firmware/bms-collector-v1.16-esp32c3.bin) | bootloader @ 0x0, native USB-C |
| ESP32-S3 (DevKitC-1 / SuperMini, 4 MB+ flash) | [`firmware/bms-collector-v1.16-esp32s3.bin`](firmware/bms-collector-v1.16-esp32s3.bin) | **untested**; bootloader @ 0x0, native USB-C |

**Note:** The ESP32-S3 image is newly built but **untested on physical hardware** — please report issues. The classic ESP32 and ESP32-C3 SuperMini images have been built and validated on hardware.

**One-click Web Flasher: [`https://mbruehl-ger.github.io/bms-collector/webflasher/`](https://mbruehl-ger.github.io/bms-collector/webflasher/)** — auto-detects the chip (ESP32 / ESP32-C3 / ESP32-S3) and flashes the selected image directly from the browser (Chrome/Edge/Opera over HTTPS). The source is in [`webflasher/`](webflasher/) (ESP Web Tools + `manifest.json`).

All images are also available through the standalone web flashers (see [Build & Flash](#build--flash)).
For custom builds and the latest source, build with PlatformIO as described below.

## Notice from the human in the loop

Of course this is AI-generated — I would not have had the time to do this by myself. But it is completely built locally on machines I handcrafted myself :-). Pi-Coder on qwen3.8 did the initial work, but I let DeepSeek 4.1 1214 do the final review and fixes (and it found a lot). This is what I need, and what I thought other people might find useful. This repo will be updated with MY fixes. I purposely let my Pi-Coder slop all its findings into the README, so your AI can learn from it and build your stuff.

All hardware except Neey and JBD is untested (that's what I have).

## Screenshots

Web UI on the running ESP32 (`Intervals` tab; network name and device MACs blurred):

![BMS Collector web UI](docs/screenshots/ui-desktop.png)

Clicking a BMS row opens the live detail view (cell voltages, balancing, protection/fault states):

![BMS Collector detail view](docs/screenshots/ui-detail.png)

<p align="center">
  <img src="docs/screenshots/ui-mobile.png" alt="BMS Collector mobile UI" width="340">
</p>

## License

This project is licensed under the **MIT License** — see [`LICENSE`](LICENSE).
Third-party libraries, protocol references, test-fixture sources and their
license texts are documented in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)
and the [`licenses/`](licenses/) directory.

## Build & Flash

```bash
# Build (PlatformIO CLI must be installed)
cd bms-collector
pio run                 # classic ESP32 (ESP32-WROOM-32 / DevKitC)
pio run -e esp32c3      # ESP32-C3 SuperMini / DevKitM-1 (native USB-C, 4 MB)
pio run -e esp32s3      # ESP32-S3 DevKitC-1 / SuperMini (4 MB layout, untested)

# Host-side protocol tests (g++, no Arduino needed)
g++ -std=c++11 -Wall -Wextra -I src/bms/jbd test/jbd_protocol_test.cpp -o /tmp/jbd_protocol_test && /tmp/jbd_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/bms/neey test/neey_protocol_test.cpp -o /tmp/neey_protocol_test && /tmp/neey_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/bms/jk test/jk_protocol_test.cpp -o /tmp/jk_protocol_test && /tmp/jk_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/bms/daly test/daly_protocol_test.cpp -o /tmp/daly_protocol_test && /tmp/daly_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/bms/seplos test/seplos_v2_protocol_test.cpp -o /tmp/seplos_v2_protocol_test && /tmp/seplos_v2_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/bms/seplos test/seplos_protocol_test.cpp -o /tmp/seplos_protocol_test && /tmp/seplos_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/bms/pace test/pace_protocol_test.cpp -o /tmp/pace_protocol_test && /tmp/pace_protocol_test
g++ -std=c++11 -Wall -Wextra -I src/mqtt test/mqtt_format_test.cpp -o /tmp/mqtt_format_test && /tmp/mqtt_format_test

# Generate flasher (after build; needs esptool-js bundle, e.g. npm install esptool-js)
cd flasher
python3 merge.py && node make-flasher.js   # classic ESP32
# ESP32-C3: build env esp32c3, merge + generate separate flasher
python3 merge.py esp32c3 bms-collector-c3-merged.bin
BMS_VARIANT="ESP32-C3 SuperMini (ESP32-C3FN4)" BMS_MERGED_BIN=bms-collector-c3-merged.bin \
  node make-flasher.js bms-collector-c3.html
# ESP32-S3 (untested): build env esp32s3, merge + generate separate flasher
python3 merge.py esp32s3 bms-collector-s3-merged.bin
BMS_VARIANT="ESP32-S3 (DevKitC-1 / SuperMini) — untested" BMS_MERGED_BIN=bms-collector-s3-merged.bin \
  node make-flasher.js bms-collector-s3.html

# Serve flasher (on this server)
nohup node serve.js &   # ports 8090 (HTTP) + 8443 (HTTPS)
```

- **Web Flasher (classic ESP32):** `https://<server-ip>:8444/bms-collector.html` (Chrome/Edge, Web Serial; if port 8443 is already in use, `serve.js` automatically falls back to 8444)
- **Web Flasher (ESP32-C3 SuperMini):** `https://<server-ip>:8444/bms-collector-c3.html` (same 4 MB partition layout, but C3 bootloader starts at `0x0`; native USB-Serial/JTAG; build environment `esp32c3`)
- **Web Flasher (ESP32-S3, untested):** `https://<server-ip>:8444/bms-collector-s3.html` (4 MB partition layout, bootloader @ `0x0`; native USB-Serial/JTAG; build environment `esp32s3`)
- **Hosted Web Flasher (ESP Web Tools, GitHub Pages):** `https://mbruehl-ger.github.io/bms-collector/webflasher/` — single page for all three variants; auto-detects the chip and uses the downloadable bins from `firmware/` via `webflasher/manifest.json`
- **CLI:** `pio run -t upload` (classic ESP32 in download mode: BOOT+RST), `pio run -e esp32c3 -t upload` (ESP32-C3 SuperMini over native USB-C), or `pio run -e esp32s3 -t upload` (ESP32-S3 over native USB-C)
- Flash settings: **DIO / 80MHz / 4MB**
- Partition layout: `partitions.csv` — two 1.75 MB OTA app slots (`app0` @ 0x10000,
  `app1` @ 0x1C0000), NVS/otadata unchanged, SPIFFS 576 KB @ 0x370000
- **Update `flasher/CHANGELOG.txt` before every flash!**

### merge.py layout (CRITICAL — do not change)
Classic ESP32 (`esp32dev`):
```
0xFF × 4KB @ 0x0         (dummy)
bootloader @ 0x1000      (0x7000 bytes)
partitions @ 0x8000      (0x8000 bytes — NOT 0x7000!)
firmware @ 0x10000
```
ESP32-C3 (`esp32c3`) and ESP32-S3 (`esp32s3`) — both ROMs read the bootloader from `0x0`:
```
bootloader @ 0x0         (padded to 0x8000)
partitions @ 0x8000
firmware @ 0x10000
```
The 0x8000 pad for partitions is critical. Using 0x7000 places firmware at 0xF000 which corrupts the bootloader.

## Web UI / WiFi behavior

| Mode | Access |
|------|--------|
| AP (while STA not connected) | `http://192.168.4.1` — SSID: `BLEBMS`, Pass: `admin123` |
| STA (when configured & connected) | `http://<dhcp-IP>/` |

- AP starts immediately on boot so the Web UI is always reachable during
  connection attempts. Once STA connects, the AP is **disabled**. If STA is
  lost, the AP is re-enabled automatically and STA reconnects in the background.
- WiFi connect and WiFi scan are **non-blocking** (async). STA credentials
  entered in the Web UI are persisted in NVS only after a successful connection.
- `GET /api/config` never returns the WiFi password (only `wifiPasswordSet`).
- **Version:** the Web UI header shows the running firmware version (from
  `src/Version.h`, also exposed as `version` in `/api/status`). The standalone
  flasher shows the same version and only the changes of the newest release.
- **Device name:** each collector has its own changeable name in Settings
  (default `bms-collector-<mac suffix>`). It is shown beside "BMS Collector" in
  the Web UI header, used as the DHCP hostname, and advertised via mDNS as
  `http://<hostname>.local/` (`/api/status` returns `deviceName` and
  `hostname`; saving a name briefly reconnects WiFi so the router sees it).
- **Web UI auth is optional:** default open (no password). A Basic-Auth username
  and password can be set in Settings → Security (or via `/api/config` POST).
- **BLE scan shows all BLE advertisers** (no service filter). New devices appear
  unchecked; check a device to query it and persist it. Unchecking keeps it listed
  but stops queries. The X button (first table column) permanently removes it
  (including NVS). Checked devices are persisted in `knownMacs` + `enabledMacs`
  + protocols in `bms_protos` and loaded on boot.
- **Device table:** first column = remove (X), then Name, Last Query, MAC, and
  the Query column (checkbox + status badges): blue `Q` = currently querying,
  green `✔ OK` = last query returned valid data, `✗` = last query failed.
  Protocols are detected from advertised name/manufacturer data (Neey/GW-24S/EK-24S/Heltec;
  JK-/JK_ or manufacturer ID 0x0B65/0x4B4A → JK; `DL-`/`JHB-` or Daly/JHB/LC/Bulltron
  company IDs → Daly; `SP??B*`/`SP1??B*`/`XZHX*`/`CSY*`/`ST<digit>*` → Seplos V3;
  `BP0*`/`BP1*`/`BP2*` → Seplos V2; `PC-*` → PACEEX) or service UUID
  (0xFFE0 → Neey/JK, 0xFF00 → JBD/Seplos V2, 0xFFF0 → Daly/Seplos V3/PACEEX) and
  stored per device (`jbd`, `neey`, `jk`, `daly`, `seplos`, `seplos_v2`, `pace`, `unknown`).
  Devices without a recognizable hint stay `unknown`; unnamed devices are shown with
  their MAC prefix instead of a fake `BMS` name. When queried and recognized,
  their protocol badge updates automatically (e.g. to `jbd`).
- **Unknown-device diagnostics:** scan results keep the raw advertising payload
  (ADV + scan response, up to 62 bytes), RSSI and address type (public/random).
  Clicking an unknown device shows these details plus two external lookup links:
  **Decode ADV (SimpleBLE)** (`https://simpleble.org/tools/ble-advertisement-decoder#data=<hex>`,
  decodes AD structures, company IDs and service UUIDs client-side) and
  **Lookup MAC vendor** (`https://maclookup.app/search/result?mac=<mac>`, only
  meaningful for public addresses). Raw ADV is also logged as
  `[ADV] <mac>: <hex>` in chunks. The ESP stores no manufacturer database.

## Architecture

```
src/
├── main.ino               # Entry: config → WiFi → Collector task → Web → loop (WiFi/NTP/Web/MQTT)
├── Version.h              # Firmware version (log banner, Web UI header, /api/status, flasher)
├── bms/
│   ├── BmsData.h         # Normalized data struct (all fields initialized)
│   ├── BmsDriver.h       # Abstract interface
│   ├── BmsRegistry.h     # Thread-safe device list (max 16): enabled/online/known
│   ├── BleTransport.h    # NimBLE v2: async scan/connect/discover, ring buffer, callbacks
│   ├── BleTransport.cpp
│   ├── jbd/
│   │   ├── JbdProtocol.h # Frame encode/decode, checksum, RxParser state machine
│   │   └── JbdDriver.h   # Non-blocking SM: 0x03→0x04→parse→BmsData (length-checked)
│   ├── neey/
│   │   ├── NeeyProtocol.h # Neey/EnerKey frame parser, sum+XOR checksum, f32LE helpers
│   │   └── NeeyDriver.h   # Non-blocking SM: READ 0x02 cell info → BmsData
│   ├── jk/
│   │   ├── JkProtocol.h   # JK02 frame parser/decoder (32S + legacy 24S layouts)
│   │   └── JkDriver.h     # Non-blocking SM: 0x97 info → 0x96 settings/status → BmsData
│   ├── daly/
│   │   ├── DalyProtocol.h # Daly D2/X81 Modbus RTU frames/CRC16, 48 cells/8 temps
│   │   └── DalyDriver.h   # Non-blocking SM: probe D2 → fallback X81 two-block read
│   ├── seplos/
│   │   ├── SeplosV2Protocol.h # Seplos V2 (0x7E/0x0D, CRC16-XMODEM, 0x51/0x61)
│   │   ├── SeplosV2Driver.h   # Non-blocking SM: optional 0x51 info → 0x61 machine data
│   │   ├── SeplosV3Protocol.h # Seplos V3 Modbus RTU (EIA/EIB/EIC/PIA/PIB)
│   │   └── SeplosDriver.h     # Non-blocking SM: EIA → EIC → PIA → PIB per pack
│   └── pace/
│       ├── PaceProtocol.h # PACE/PACEEX binary 0x9A/0x9D frames, CRC16-Modbus
│       └── PaceDriver.h   # Non-blocking SM: PACK → CELL → SYS → BALANCE
├── core/
│   ├── Collector.h       # FreeRTOS task (prio 1): scan→connect→query→disconnect
│   ├── Mutex.h           # Global recursive mutex (StateLock)
│   ├── Log.h             # LOGF/LOGLN macros + debug switches
│   ├── BmsLog.h/.cpp     # Thread-safe circular log buffer (300×127)
├── config/
│   ├── Config.h/.cpp     # NVS persistence (namespace "bmscfg", legacy keys kept)
├── wifi/
│   └── WifiManager.h/.cpp  # Non-blocking AP/STA + async scan
├── web/
│   ├── WebServer.h       # ESP32WebServer + ArduinoJson REST API (snapshots, escaping)
│   └── webui.h           # Embedded HTML/JS (dark theme, escaped output)
└── mqtt/
    ├── MqttPublisher.h   # M4: PubSubClient publisher (Victron topics, reconnect/backoff)
    └── MqttFormat.h      # Pure topic/payload/value helpers (host-testable)
test/
├── jbd_protocol_test.cpp   # Host-side JBD protocol unit test (g++)
├── neey_protocol_test.cpp  # Host-side Neey protocol unit test (g++)
├── jk_protocol_test.cpp    # Host-side JK protocol unit test (g++, real legacy + synthetic 32S frames)
├── daly_protocol_test.cpp  # Host-side Daly D2/X81 protocol unit test (g++, real captures)
├── seplos_v2_protocol_test.cpp # Host-side Seplos V2 test (g++, real 0x61/0x51 capture)
├── seplos_protocol_test.cpp # Host-side Seplos V3 test (g++, real EIA/EIB/EIC/PIA/PIB captures)
├── pace_protocol_test.cpp  # Host-side PACE/PACEEX test (g++, real sys/pack/cell/balance captures)
└── mqtt_format_test.cpp    # Host-side MQTT topic/payload formatting test (g++)
```

## CRITICAL DESIGN DECISIONS (bugs we hit & fixed)

### 1. BLE MUST run in separate FreeRTOS task
- ESP32 has one 2.4GHz radio shared by WiFi and BLE
- BLE client connect is **async** (`connect(..., asyncConnect=true)`) with a
  timeout in `BleTransport::loop()`; the BLE task (priority 1, stack 12288)
  pumps it while WiFi keeps priority.
- Main loop calls `wifiMgr.loop()`, `web.handleClient()`, `ntpLoop()`, `mqtt.loop()`.
- Cross-task communication: `volatile` flags (`forceScanFlag`) and the global
  recursive state mutex (`StateLock`) in `core/Mutex.h`.

### 2. GATT service discovery must NOT be in `onConnect` callback
- NimBLE callbacks run in the host task; they only set flags / push bytes into
  lock-protected structures.
- `discoverAndSetup()` runs in the BLE task (`ble.loop()`) and only touches
  NimBLE objects there.
- `isConnected()` returns `connected && serviceReady`; `isDiscovering()` returns
  `connected && !serviceReady`.
- Connect failure callbacks never mutate attempt counters; the BLE task handles
  retries/timeouts once (no double counting).
- `subscribe()` return value is checked; discovery gives up after 2 attempts and
  disconnects (random BLE devices are not hammered for 30s).

### 3. JBD CRC calculation
- Frame: `DD | CMD(0xA5/0x5A) | ADDR | LEN | DATA… | CRC_H | CRC_L | 77`
- **TX CRC is over: ADDR + LEN + DATA** (NOT the CMD byte!)
- Formula: `crc = 0x10000 - sum(ADDR + LEN + DATA)`
- TX 0x03: `DD A5 03 00 FF FD 77` (CRC = 0x10000 - 3 = 0xFFFD)
- TX 0x04: `DD A5 04 00 FF FC 77`
- RX response: `DD | ADDR(REG) | STATUS(0x00) | LEN | DATA… | CRC_H | CRC_L | 77`
- RX CRC is over: `STATUS + LEN + DATA`

### 4. Endianness: BIG (MSB first)
- All multi-byte payload fields are **big-endian**
- `JbdProto::u16BE(p, off) = (p[off] << 8) | p[off+1]`
- Matches `esphome-jbd-bms` and the OverkillSolar/bms2.cpp implementation.
- Current sign: **positive = charging**, negative = discharging.

### 5. WiFi: AP while needed, STA preferred
- Mode stays `WIFI_AP_STA`; AP is toggled without touching STA when possible.
- `begin()` starts AP and a non-blocking STA attempt if credentials are saved.
- On STA success: credentials (if from UI) are saved, AP is stopped; if the mode
  switch drops STA briefly, it reconnects with saved credentials and a 4s grace
  period prevents AP flapping.
- On STA loss: AP is re-enabled immediately, STA reconnects in background.
- No blocking waits in WiFi/Web handlers (`isStaConnected()` is side-effect free).

### 6. Web POST: form-encoded (NOT JSON)
- ESP32 WebServer (`server.arg()`) natively handles form-encoded POST bodies.
- Client sends `URLSearchParams`; server reads `server.arg("key")`.
- All device data is read via snapshots (`BmsRegistry::snapshot()`); config
  writes are clamped/validated; MACs are normalized (`aa:bb:cc:dd:ee:ff`).
- Device names and WiFi SSIDs are escaped before insertion into HTML; log API
  and log page are streamed chunked to avoid large JSON documents.

### 7. First query after connect often times out
- BMS may need ~2s warmup after GATT connection before responding.
- First query may time out (2s per register), next cycle succeeds. Normal.

### 8. `/api/bms/:mac` with colons in URI
- ESP32 WebServer's `:param` URI matching can't handle colons in the parameter
  value; client fetches `/api/bms` (full list) and finds the entry locally.
  (The server route still works when the MAC is URL-encoded.)

### 9. JBD protocol length safety
- `0x03` needs at least 23 data bytes; temperature parsed only if `len >= 25`
  and `numNtc > 0` (otherwise 0.0 °C, no stale value).
- `0x04` sets `numCells = len / 2` (clamped to `BMS_MAX_CELLS`); unused cell
  slots are cleared.
- `nextQueryMs` is reset on every `connectByMac()` (fixes the bug where only the
  first BMS in a rotation ever got queried).

### 10. Neey / EnerKey active balancer protocol
- GATT service `0xFFE0`, single characteristic `0xFFE1` used for both write
  (no response) and notify. `BleTransport` detects `0xFFE0` and binds `0xFFE1`
  as `txChar` + `rxChar`.
- Request: 20 bytes `AA 55 11 01 | cmd | reg | 14 00 | ... | checksum | FF`.
  `cmd 0x02` returns the 300-byte cell-info frame `55 AA 11 01 02 00 2C 01 …`.
- Checksum: sum of bytes `0..n-3` (newer EK firmware) or XOR (older GW
  firmware). The driver sends sum first and retries once with XOR on timeout;
  the parser accepts either on responses.
- Payload floats are IEEE-754 **little-endian**: 24 cell voltages at offset
  9+i*4, 24 cell resistances at 105+i*4, total voltage at 201, average at 205,
  delta at 209, cell count-1 at 215, operation status at 216, balancing current
  at 217, temperatures at 221/225, fault bitmasks 229/232/235/238/241, flags at
  244–247. Active cells have voltage > 0.1 V.
- `BMS_MAX_CELLS` is 32 (JK up to 32S; Neey uses 24 of them). JBD/JK report
  their own cell count.

### 11. JK / Jikong BMS protocol (JK02 BLE)
- GATT service `0xFFE0`, single characteristic `0xFFE1` used for both write and
  notify (same GATT UUIDs as Neey, different framing; scan hint uses
  manufacturer IDs `0x0B65` / `0x4B4A` or names starting with `JK-` / `JK_`).
- Request (20 bytes): `AA 55 90 EB | cmd | len | data[13] | sum`.
  `0x97` requests device info (`03`), `0x96` requests settings (`01`) and then
  starts the status (`02`) stream. Responses are 300 bytes:
  `55 AA EB 90 | type | counter | payload[293] | sum` (8-bit sum).
- Firmware major from the `03` frame selects the layout: `>= 11` =
  JK02_32S (32 cell slots) and `< 11` = legacy JK02_24S (24 slots, fields
  shifted). Status parsing decodes cell voltages, wire resistances (mΩ), pack
  voltage/current, T1/T2/MOS temperatures, SOC, remaining/full capacity, cycle
  count, balancing current/action, MOSFET states and alarm bits. Implausible
  frames (bad cell/pack voltage, SOC > 100, pack vs cell-sum mismatch) are
  rejected.
- Current sign follows the vendor app: **positive = charging**.
- Driver emits one update per query cycle (subsequent streamed `02` frames are
  ignored) so the existing connect → query → disconnect flow stays unchanged.
- Host test `test/jk_protocol_test.cpp` covers request checksums, parser
  resync/fragmentation/bad CRC, a real captured legacy 16S frame (from
  `syssi/esphome-jk-bms`) and a synthetic JK02_32S frame. Hardware validation on
  a real JK BMS is still pending.

### 12. Daly BMS protocol (D2 + X81, Modbus RTU)
- Two Modbus dialects are supported, both with CRC16-Modbus:
  - **D2**: slave address `0xD2`, read function `0x03`, one block at `0x0000`
    (62 registers / 124-byte payload). Probe is tried first (1.6 s timeout).
  - **X81**: request address `0x81`, response address `0x51`, blocks at
    `0x0000` (64 regs) and `0x0041` (62 regs). Used as fallback when D2 does
    not answer (2.0 s timeout per block).
- Decoded: up to 48 cells (0.001 V), 8 temperatures (−40 °C offset), pack
  V/I (I positive = charging), SOC, remaining/design capacity, cycles,
  balancing, charge/discharge FET states, cell delta and alarm bytes from the
  `0x98` alarm table mapped into `BmsProtection`.
- Service UUID `0xFFF0/FFF1/FFF2` with fallback to `0xFF00/FF01/FF02` for older
  DL/JHB boards. Legacy BLE **A5** dialect (13-byte 0xA5 frames) is not covered.
- Host test `test/daly_protocol_test.cpp` uses real D2 and X81 captures from
  `aiobmsble` / `batmon-ha`. Hardware validation pending.

### 13. Seplos V2 BMS protocol (BLE, 0xFF00)
- Frame: `0x7E | VER | ADDR | 0x46 | CMD | LEN(2 BE) | DATA | CRC16-XMODEM(2 BE) | 0x0D`;
  CRC covers `VER..DATA`.
- Cycle: `0x51` info (optional, 1.2 s timeout) → `0x61` machine data (2.5 s
  timeout). The streaming parser resyncs on `0x7E`, validates CRC and handles
  fragmented notifications.
- Decoded: model string, software version, pack count, cells, temperatures
  (`(raw−2731)/10` °C), pack V/I (I positive = charging), remaining/design
  capacity, SOC, SOH, cycles, per-cell balancing mask and alarm/problem bits.
- GATT `0xFF00/FF01/FF02` (same as JBD, protocol selected from scan hint).
- Host test `test/seplos_v2_protocol_test.cpp` uses a real 0x61/0x51 capture.

### 14. Seplos V3 BMS protocol (Modbus RTU over BLE, 0xFFF0)
- Modbus RTU (CRC16-Modbus), 32-bit values word-swapped (`swap32`).
- System blocks: `EIA` regs `0x2000` (26 regs), `EIB` regs `0x2100`
  (22 regs), `EIC` coils `0x2200` (5×16 coils → 10 bytes). Pack blocks:
  `PIA` regs `0x1000` (17 regs), `PIB` regs `0x1100` (26 regs, 16 cells + 6 temps).
- Cycle: EIA → EIC → PIA → PIB per pack (2.0 s timeout per state).
- EIC alarm bytes are masked with the 9-byte problem mask (status byte at
  payload[7] carries discharge/charge/balancer/heater bits; masked alarm bytes
  map into `BmsProtection`).
- Host test `test/seplos_protocol_test.cpp` uses real EIA/EIB/EIC/PIA/PIB
  captures and masked/status-only alarm frames.

### 15. PACE / PACEEX BMS protocol (BLE binary, 0xFFF0)
- Frame: `0x9A | TYPE(2) | LEN(1, inclusive CRC+tail) | DATA | CRC16-Modbus(2 BE) | 0x9D`;
  CRC covers `0x9A..DATA`.
- Commands: `0x0A00` system info, `0x0A01` pack info, `0x0A02` cell info,
  `0x0A03` balance mask. Cycle: PACK_INFO → CELL_INFO → SYS_INFO → BALANCE
  (2.0 s timeout per state).
- Decoded: pack count, pack V/I (I positive = charging), remaining/design
  capacity, SOC/SOH, cycles, up to 32 cells (0.001 V), temperatures from
  SYS_INFO extrema (fallback CELL_INFO), balancing mask; pack totals use
  SYS_INFO when pack count > 0. Charge/discharge FET states are not reported
  by this protocol.
- Host test `test/pace_protocol_test.cpp` uses real request/response captures.
- Note: this is the **BLE binary** PACEEX protocol, not the wired ASCII
  `paceic` UART protocol (`CID2 0x42/0x44`).
- All four new drivers (Daly, Seplos V2/V3, PACE) are validated with host
  tests against captured frames; no physical hardware was available yet.

## Web API

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/` | GET | HTML UI |
| `/log` | GET | HTML log page (chunked) |
| `/api/status` | GET | Firmware `version`, `deviceName`, `hostname`, state, devices (`protocol`, `enabled`, `online`, `known`, `queryOk`, `querying`), WiFi status, MQTT status (`enabled`, `connected`, `broker`, `port`, `portalId`, `error`, `published`) |
| `/api/bms` | GET | All BMS full data (JSON array; includes cell voltages/resistances, delta/avg voltage, temperatures, faults) |
| `/api/bms/:mac` | GET | Single BMS |
| `/api/config` | GET | Config (no WiFi password; includes `deviceName`, `hostname`, `wifiPasswordSet`, `webAuthEnabled`) |
| `/api/config` | POST | Form: `deviceName`, `queryIntervalSec`, `scanIntervalSec`, `mqttEnabled`, `mqttBroker`, `mqttPort`, `mqttPortalId`, `webUser`, `webPassword`, `webPasswordClear` |
| `/api/wifi/scan` | GET | Starts/reports async scan: `{"scanning":bool,"networks":[{"ssid","rssi"}]}` |
| `/api/wifi/connect` | POST | Form: `ssid`, `password` → 202 (async; credentials saved on success) |
| `/api/scan` | POST | Force BLE scan now |
| `/api/macs` | GET | Device list |
| `/api/macs/add` | POST | Form: `mac` (adds known + enabled) |
| `/api/macs/remove` | POST | Form: `mac` (removes from NVS + registry) |
| `/api/macs/remove-unused` | POST | Removes all unchecked (`enabled=false`) devices from registry + NVS; returns count |
| `/api/macs/toggle` | POST | Form: `mac` (persists checkbox state; enables add to known) |
| `/api/log` | GET | Log lines JSON (chunked) |
| `/api/log/clear` | POST | Clear log buffer |

All endpoints require HTTP Basic Auth when `webPassword` is set.

## Timing / Intervals (defaults, configurable via web UI)

| Parameter | Default | Range / Fixed |
|-----------|---------|---------------|
| Query interval | 30s | 5–600s |
| Scan interval | 300s | 0 or 10–3600s (0 disables automatic scans; manual Scan still works; first auto scan only after full interval) |
| Scan duration | 10s | fixed |
| Connect timeout | 15s overall | BLE transport: 2 attempts × 5s + 1s retry |
| Service discovery | up to 2 attempts, 1s apart | give up + disconnect |
| Query response timeout | JBD 2s per register (send 3s); Neey 2.5s per command + XOR retry; JK 2.5s info + 4s settings/status; Daly 1.6s D2 / 2.0s X81 per block; Seplos V2 1.2s info + 2.5s data; Seplos V3 2.0s per EIA/EIC/PIA/PIB; PACE 2.0s per PACK/CELL/SYS/BAL | fixed |
| Disconnect after last data | 5s | fixed |
| Disconnect state | 500ms | fixed |

## JBD BLE Protocol

- Service UUID: `0000ff00-0000-1000-8000-00805f9b34fb`
- Notify characteristic (BMS→ESP): `0000ff01-…`
- Write characteristic (ESP→BMS): `0000ff02-…`
- MTU: negotiated; `maxTxSize = min(MTU-3, 244)`
- Write mode is selected from the characteristic properties: `Write` uses
  write-with-response (older BLE modules), `Write Without Response` uses the
  fast no-response opcode (newer modules).
- Some older modules (e.g. `SP04S028` / `SP04S034` with the separate BT board)
  silently drop writes sent immediately after the CCCD subscription or right
  after waking up. The collector therefore waits 500 ms after subscribing,
  sends the authentication probe first (as the official app does), and retries
  a silent `0x03` query up to 3 times before giving up.

Some older 4S JBD modules (e.g. `SP04S034` V1.3) do not answer `DD … 77`
requests until an `FF AA` authentication handshake succeeds. The collector
starts with the app key (`FF AA 15`); if the module requires a password it
requests a random byte, sends the user password, and finishes with the fixed
root password. Default user passwords `123456`, `123123` and `000000` are
tried automatically. Modules that ignore the probe (no reply or rejected app
key) fall back to plain `DD` queries. Authentication frames use a one-byte sum
checksum and no `77` terminator.

### 0x03 Basic Info (response, 23 + 2×NTC data bytes)
| Offset | Field | Type | Scale |
|--------|-------|------|-------|
| 0-1 | Total voltage | uint16 BE | × 0.01 → V |
| 2-3 | Current | int16 BE | × 0.01 → A (positive=charging) |
| 4-5 | Remaining capacity | uint16 BE | × 0.01 → Ah |
| 6-7 | Design capacity | uint16 BE | × 0.01 → Ah |
| 8-9 | Cycle count | uint16 BE | — |
| 10-11 | Production date | uint16 BE | bit-packed |
| 12-15 | Balance status | uint32 BE | 1 bit/cell |
| 16-17 | Protection status | uint16 BE | bit flags |
| 18 | Software version | uint8 | — |
| 19 | SOC | uint8 | % |
| 20 | MOSFET status | uint8 | bit0=charge, bit1=discharge |
| 21 | Number of cells | uint8 | — |
| 22 | Number of NTCs | uint8 | — |
| 23-24 | NTC temp 1 | uint16 BE | × 0.1 - 273.15 → °C |
| 25-26 | NTC temp 2 | uint16 BE | × 0.1 - 273.15 → °C |

### 0x04 Cell Voltages (response, 2×N bytes)
| Offset | Field | Type | Scale |
|--------|-------|------|-------|
| 0-1 | Cell 1 | uint16 BE | × 0.001 → V |
| 2-3 | Cell 2 | uint16 BE | × 0.001 → V |
| … | … | … | … |

Protocol reference: `src/bms/jbd/JbdProtocol.h` and the upstream `patman15/aiobmsble` project.

## Milestones

| # | Name | Status | Notes |
|---|------|--------|-------|
| M1 | Core | ✅ Done | BLE scan + JBD connect/query (non-blocking) + Web UI |
| M2 | Config UI | ✅ Done | WiFi connect-from-UI, interval settings, NVS persistence |
| M3 | WiFi | ✅ Done | AP while STA not connected, off after STA connect, auto-reconnect, async scan/connect |
| M4 | MQTT | ✅ Done | Victron D-Bus/VRM topics, publish on each query cycle, reconnect/backoff, UI status |
| M5 | Polish | 🟡 Partially | Mutex/thread safety, protocol tests, dual OTA partitions, docs; still TODO: watchdog, OTA update endpoint |

### M4 MQTT — Victron Venus OS D-Bus format
Topics follow the official Venus OS battery D-Bus profile and the `dbus-flashmq` MQTT layout:
```
N/<portal_id>/battery/<instance>/Soc                        → {"value": 45.0}
N/<portal_id>/battery/<instance>/Dc/0/Voltage               → {"value": 24.47}
N/<portal_id>/battery/<instance>/Dc/0/Current               → {"value": -89.58}
N/<portal_id>/battery/<instance>/Dc/0/Power                 → {"value": -2190.5}
N/<portal_id>/battery/<instance>/Dc/0/Temperature           → {"value": 25.0}
N/<portal_id>/battery/<instance>/ConsumedAmphours           → {"value": 3.50}
N/<portal_id>/battery/<instance>/System/NrOfCellsPerBattery → {"value": 17}
N/<portal_id>/battery/<instance>/System/MinCellVoltage      → {"value": 3.307}
N/<portal_id>/battery/<instance>/System/MaxCellVoltage      → {"value": 3.314}
N/<portal_id>/battery/<instance>/System/MinVoltageCellId    → {"value": "C1"}
N/<portal_id>/battery/<instance>/System/MaxVoltageCellId    → {"value": "C17"}
N/<portal_id>/battery/<instance>/Voltages/Sum               → {"value": 56.30}
N/<portal_id>/battery/<instance>/Voltages/Diff              → {"value": 0.007}
N/<portal_id>/battery/<instance>/Voltages/Cell1..N          → {"value": 3.307}
N/<portal_id>/battery/<instance>/Balances/Cell1..N          → {"value": 0}
```
Publish every query cycle (30s default). One instance per BMS (instance = index in registry).
- Broker/port/portal configured in Web UI → MQTT; disabled by default.
- Connects only when WiFi STA is active; socket timeout 2 s; reconnect backoff 5 s → 60 s (config changes apply without reboot).
- Payload `{"value": ...}`, QoS 0, **not retained**; topics:
  - `Soc` = SOC %, `Dc/0/Voltage` = pack V, `Dc/0/Current` = A (+charging/−discharging)
  - `Dc/0/Power` = V × I (W)
  - `Dc/0/Temperature` = pack temperature °C
  - `ConsumedAmphours` = design capacity − remaining capacity (Ah)
  - `System/NrOfCellsPerBattery` = active cell count
  - `System/MinCellVoltage` / `System/MaxCellVoltage` = min/max active cell voltage (ignores cells ≤ 0.1 V)
  - `System/MinVoltageCellId` / `System/MaxVoltageCellId` = 1-based cell id `"C1"`…`"CN"`
  - `Voltages/Sum` = sum of active cell voltages; `Voltages/Diff` = max − min
  - `Voltages/Cell1..N` = individual cell voltage (3 decimals, only cells > 0.1 V)
  - `Balances/Cell1..N` = balancing flag `0`/`1`
- Only official Venus OS battery paths are published (the earlier non-standard names `Voltage`, `Current`, `InstantaneousPower`, `DynamicInternalResistance`, `LastUpdated`, `BatteryVoltageMin`, `BatteryVoltageMax` were replaced).
- Neey/EnerKey balancers are **skipped** as Victron battery instances (no SOC/current; they would appear as 0 % batteries). Only battery-capable protocols (JBD, JK, Daly, Seplos V2/V3, PACE) are published.
- Last publish is logged as `[MQTT] <<< <name> (instance N): ...`; status is shown in the MQTT tab and in `/api/status`.

## Adding a New BMS Protocol

1. Create `src/bms/<vendor>/<Vendor>Protocol.h` (frame encode/decode)
2. Create `src/bms/<vendor>/<Vendor>Driver.h` (implements `BmsDriver` interface)
3. Add protocol allowlist in `Config::sanitizeProtocol()`, scan hint in
   `BleTransport::ScanCb::onResult`, GATT UUIDs in `BleTransport::setProtocol`,
   and driver selection in `Collector::startConnect()` / `finishScan()`
4. BLE scan intentionally shows all devices; registry stores up to `BMS_MAX_DEVICES`

## RAM / Flash Budget (current build)

| Resource | Used | Max | % |
|----------|------|-----|---|
| RAM | 109.3 KB | 327.7 KB | 33.4% |
| Flash (app0 1.75 MB) | 1.20 MB | 1.69 MB | 68.0% |

## Debug / Troubleshooting

- Serial: 115200 baud, log output goes through `bmsLog` (UART + 300-line buffer)
- `[WiFi] >>>` — WiFi connection status
- `[BLE] >>>` — BLE scan/connect/GATT
- `[JBD] >>>` — JBD protocol frame-level
- `[JK] >>>` — JK protocol frame-level
- `[Daly] >>>` — Daly D2/X81 protocol frame-level
- `[Seplos] >>>` / `[SeplosV2] >>>` — Seplos V3 / V2 protocol frame-level
- `[Pace] >>>` — PACE/PACEEX protocol frame-level
- `[BMS] >>>` — Collector state machine
- Raw hex dumps disabled (`BMS_DEBUG_RAW 0` in `core/Log.h`); enable in `Log.h` for debugging.

### Serial Monitor
```bash
pio device monitor
# or:
minicom -D /dev/ttyUSB0 -b 115200
```

## Server Infrastructure

| Service | Port | Notes |
|---------|------|-------|
| Flasher HTTP | 8090 | `flasher/serve.js` |
| Flasher HTTPS | 8443, fallback 8444 if 8443 is occupied | Web Serial requires HTTPS (self-signed cert) |
| BMS Collector (on device) | 80 | ESP32 built-in web server |

Flasher start: `cd flasher && nohup node serve.js > /tmp/flasher.log 2>&1 &`

## Reference

Protocol details are documented in the sections above and covered by the host tests in `test/`.

The protocol implementations and test fixtures are based on / validated against:

- `patman15/aiobmsble` (Apache-2.0) — captured frames for Daly, Seplos V2/V3 and PACE
- `fl4p/batmon-ha` — Daly protocol notes and fixtures
- `syssi/esphome-jk-bms` / `syssi/esphome-seplos-bms` — JK and Seplos frame captures
- `mr-manuel/venus-os_dbus-*` — Victron Venus OS MQTT topic layout

Full third-party notices and license texts: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md),
[`licenses/`](licenses/).
