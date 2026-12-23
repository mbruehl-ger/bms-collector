#pragma once
#include <Arduino.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <NimBLEDevice.h>
#include "../core/Log.h"

// 16-bit UUIDs (JBD BMS custom service)
static const uint16_t BMS_SVC_UUID    = 0xFF00;
static const uint16_t BMS_NOTIFY_UUID = 0xFF01;
static const uint16_t BMS_WRITE_UUID  = 0xFF02;

// Thread-safe byte ring buffer (single producer NimBLE host / single consumer BLE task)
template <size_t N>
class RingBuf {
public:
    void add(uint8_t b) {
        portENTER_CRITICAL(&mux);
        buf[_w] = b;
        _w = (_w + 1) % N;
        if (_w == _r) _r = (_r + 1) % N;
        if (_len < N) _len++;
        portEXIT_CRITICAL(&mux);
    }
    void addBuf(const uint8_t* p, size_t len) {
        if (!p || len == 0) return;
        portENTER_CRITICAL(&mux);
        for (size_t i = 0; i < len; i++) {
            buf[_w] = p[i];
            _w = (_w + 1) % N;
            if (_w == _r) _r = (_r + 1) % N;
            if (_len < N) _len++;
        }
        portEXIT_CRITICAL(&mux);
    }
    int pop() {
        portENTER_CRITICAL(&mux);
        int v = -1;
        if (_len > 0) {
            v = buf[_r];
            _r = (_r + 1) % N;
            _len--;
        }
        portEXIT_CRITICAL(&mux);
        return v;
    }
    int peek() const {
        portENTER_CRITICAL(&mux);
        int v = _len ? buf[_r] : -1;
        portEXIT_CRITICAL(&mux);
        return v;
    }
    int available() const {
        portENTER_CRITICAL(&mux);
        int v = (int)_len;
        portEXIT_CRITICAL(&mux);
        return v;
    }
    void clear() {
        portENTER_CRITICAL(&mux);
        _r = _w = _len = 0;
        portEXIT_CRITICAL(&mux);
    }
private:
    uint8_t buf[N]{};
    int _r = 0, _w = 0, _len = 0;
    mutable portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
};

/**
 * BLE GATT Client using NimBLE-Arduino v2 (h2zero).
 *
 * All NimBLE objects (client, chars, scan) are only touched from the BLE
 * task. NimBLE callbacks (host task) only set flags / push bytes into the
 * lock-protected ring buffer or found-device list.
 *
 * Scanning intentionally collects ALL BLE advertisers (no service filter):
 * the Web UI shows discovered devices and the user chooses which BMS to
 * enable/persist.
 */
class BleTransport : public NimBLEClientCallbacks {
public:
    static constexpr uint8_t kProtoUnknown = 0;
    static constexpr uint8_t kProtoJbd = 1;
    static constexpr uint8_t kProtoNeey = 2;
    static constexpr uint8_t kProtoJk = 3;
    static constexpr uint8_t kProtoDaly = 4;
    static constexpr uint8_t kProtoSeplos = 5;
    static constexpr uint8_t kProtoSeplosV2 = 6;
    static constexpr uint8_t kProtoPace = 7;

    struct FoundDevice {
        char name[32];
        char address[18];
        int  rssi;
        uint8_t protocolHint = kProtoUnknown;
        uint8_t addrType = 0;       // NimBLE: 0 = public, 1 = random
        uint8_t advLen = 0;         // combined ADV + SCAN_RSP bytes (capped)
        uint8_t adv[62] = {};
    };

    // --- Init ---
    void begin() {
        if (initialized) return;
        NimBLEDevice::init("bms-collector");
        NimBLEDevice::setSecurityAuth(false, false, false);
        pScan = NimBLEDevice::getScan();
        pClient = NimBLEDevice::createClient();
        pClient->setClientCallbacks(this);
        pClient->setConnectTimeout(5000);
        initialized = true;
        LOGLN("[BLE] >>> NimBLE initialized");
    }

    // --- Scan ---
    class ScanCb : public NimBLEScanCallbacks {
        BleTransport* self;
    public:
        ScanCb(BleTransport* s) : self(s) {}
        void onResult(const NimBLEAdvertisedDevice* dev) override {
            std::string macStd = dev->getAddress().toString();
            for (auto& c : macStd) c = (char)tolower((unsigned char)c);
            std::string nameStd = dev->getName();

            FoundDevice rec{};
            strncpy(rec.address, macStd.c_str(), sizeof(rec.address) - 1);
            rec.rssi = dev->getRSSI();
            size_t n = 0;
            for (char c : nameStd) {
                if (n >= sizeof(rec.name) - 1) break;
                if ((unsigned char)c >= 0x20 && (unsigned char)c < 0x7F && c != '|' && c != ';') {
                    rec.name[n++] = c;
                } else {
                    rec.name[n++] = ' ';
                }
            }
            rec.name[n] = '\0';
            rec.addrType = dev->getAddressType();
            const std::vector<uint8_t>& payload = dev->getPayload();
            size_t alen = payload.size();
            if (alen > sizeof(rec.adv)) alen = sizeof(rec.adv);
            if (alen > 0) {
                memcpy(rec.adv, payload.data(), alen);
                rec.advLen = (uint8_t)alen;
            }

            // Protocol hint from advertised name / manufacturer data / service UUIDs.
            // Neey/EnerKey balancers advertise 0xFFE0 and are named
            // "GW-24S…", "EK-24S…", "NEEY…" or a user-defined "Neey…".
            // JK BMS advertises 0xFFE0 as well; manufacturer IDs 0x0B65/0x4B4A
            // and names starting with "JK-" / "JK_" identify it.
            bool neeyName = false;
            std::string lowerName = nameStd;
            for (auto& c : lowerName) c = (char)tolower((unsigned char)c);
            if (lowerName.find("neey") != std::string::npos ||
                lowerName.find("heltec") != std::string::npos ||
                lowerName.rfind("gw-24s", 0) == 0 ||
                lowerName.rfind("ek-24s", 0) == 0) {
                neeyName = true;
            }
            bool jkName = (lowerName.rfind("jk-", 0) == 0 ||
                           lowerName.rfind("jk_", 0) == 0 ||
                           lowerName.find("jikong") != std::string::npos);
            bool jkMfg = false;
            bool dalyMfg = false;
            if (dev->haveManufacturerData()) {
                std::string md = dev->getManufacturerData();
                if (md.size() >= 2) {
                    uint16_t mid = (uint8_t)md[0] | ((uint16_t)(uint8_t)md[1] << 8);
                    if (mid == 0x0B65 || mid == 0x4B4A) jkMfg = true;
                    // Daly / JHB / LC / Bulltron company IDs
                    if (mid == 0x0102 || mid == 0x0104 || mid == 0x0107 ||
                        mid == 0x0302 || mid == 0x0303 || mid == 0x0310 ||
                        mid == 0x0402) {
                        dalyMfg = true;
                    }
                }
            }
            bool seplosV3Name = false, seplosV2Name = false;
            if (lowerName.rfind("xzhx", 0) == 0 || lowerName.rfind("csy", 0) == 0) {
                seplosV3Name = true;
            } else if (lowerName.size() >= 3 && lowerName.rfind("st", 0) == 0 &&
                       lowerName[2] >= '0' && lowerName[2] <= '9') {
                seplosV3Name = true;
            } else if (lowerName.size() >= 5 && lowerName.rfind("sp", 0) == 0) {
                // SP??B* / SP1??B* / SP47B-A* / SP95B-B*
                for (size_t bpos = 3; bpos <= 6 && bpos < lowerName.size(); bpos++) {
                    if (lowerName[bpos] != 'b') continue;
                    bool digits = true;
                    for (size_t i = 2; i < bpos; i++) {
                        if (lowerName[i] < '0' || lowerName[i] > '9') { digits = false; break; }
                    }
                    if (digits) { seplosV3Name = true; break; }
                }
            }
            if (lowerName.size() >= 3 && lowerName.rfind("bp", 0) == 0 &&
                lowerName[2] >= '0' && lowerName[2] <= '2') {
                seplosV2Name = true;
            }
            bool paceName = lowerName.rfind("pc-", 0) == 0;
            bool dalyName = lowerName.rfind("dl-", 0) == 0 ||
                            lowerName.rfind("jhb-", 0) == 0;
            bool svcNeey = false, svcJbd = false, svcFff0 = false;
            uint8_t svcCount = dev->getServiceUUIDCount();
            for (uint8_t i = 0; i < svcCount && i < 8; i++) {
                NimBLEUUID u = dev->getServiceUUID(i);
                if (u == NimBLEUUID((uint16_t)0xFFE0)) svcNeey = true;
                if (u == NimBLEUUID((uint16_t)0xFF00)) svcJbd = true;
                if (u == NimBLEUUID((uint16_t)0xFFF0)) svcFff0 = true;
            }
            (void)svcFff0;
            if (neeyName) rec.protocolHint = kProtoNeey;
            else if (jkName || jkMfg) rec.protocolHint = kProtoJk;
            else if (seplosV3Name) rec.protocolHint = kProtoSeplos;
            else if (seplosV2Name) rec.protocolHint = kProtoSeplosV2;
            else if (paceName) rec.protocolHint = kProtoPace;
            else if (dalyName || dalyMfg) rec.protocolHint = kProtoDaly;
            else if (svcJbd) rec.protocolHint = kProtoJbd;
            else if (svcNeey) rec.protocolHint = kProtoNeey;

            bool added = false;
            portENTER_CRITICAL(&self->foundMux);
            bool dup = false;
            for (int i = 0; i < self->foundCount; i++) {
                if (strcmp(self->foundDevices[i].address, rec.address) == 0) { dup = true; break; }
            }
            if (!dup && self->foundCount < kFoundMax) {
                self->foundDevices[self->foundCount++] = rec;
                added = true;
            } else if (dup) {
                // Update diagnostic data and upgrade a previous unknown hint if a
                // later advert (or scan response) shows more information.
                for (int i = 0; i < self->foundCount; i++) {
                    if (strcmp(self->foundDevices[i].address, rec.address) != 0) continue;
                    self->foundDevices[i].rssi = rec.rssi;
                    self->foundDevices[i].addrType = rec.addrType;
                    if (rec.name[0] && !self->foundDevices[i].name[0]) {
                        strncpy(self->foundDevices[i].name, rec.name,
                                sizeof(self->foundDevices[i].name) - 1);
                    }
                    if (rec.advLen >= self->foundDevices[i].advLen) {
                        memcpy(self->foundDevices[i].adv, rec.adv, rec.advLen);
                        self->foundDevices[i].advLen = rec.advLen;
                    }
                    if (self->foundDevices[i].protocolHint == kProtoUnknown &&
                        rec.protocolHint != kProtoUnknown) {
                        self->foundDevices[i].protocolHint = rec.protocolHint;
                    }
                    break;
                }
            }
            portEXIT_CRITICAL(&self->foundMux);

            if (added) {
                LOGF("[BLE] >>>   FOUND: %s (%s) RSSI=%d proto=%s\n",
                     rec.name[0] ? rec.name : "(none)", rec.address, rec.rssi,
                     rec.protocolHint == kProtoNeey ? "neey" :
                     (rec.protocolHint == kProtoJk ? "jk" :
                     (rec.protocolHint == kProtoDaly ? "daly" :
                     (rec.protocolHint == kProtoSeplos ? "seplos" :
                     (rec.protocolHint == kProtoSeplosV2 ? "seplos_v2" :
                     (rec.protocolHint == kProtoPace ? "pace" :
                     (rec.protocolHint == kProtoJbd ? "jbd" : "?")))))));
            }
        }
        void onScanEnd(const NimBLEScanResults&, int) override {
            self->scanEndPending = true;
            self->scanEndMs = millis();
        }
    };
    ScanCb s_scanCb{this};

    void startScan(uint32_t durationMs) {
        if (!initialized || scanRunning) return;
        if (pClient && (pClient->isConnected() || connecting || attemptInProgress)) {
            LOGLN("[BLE] >>> scan start skipped: connection still active");
            return;
        }
        if (pScan->isScanning()) pScan->stop();

        portENTER_CRITICAL(&foundMux);
        foundCount = 0;
        portEXIT_CRITICAL(&foundMux);

        scanDurationMs = durationMs;
        scanStartMs = millis();
        scanRunning = true;
        pScan->setScanCallbacks(&s_scanCb, true);  // report duplicates; we dedup ourselves
        pScan->setActiveScan(true);
        pScan->setInterval(300);
        pScan->setWindow(300);
        pScan->setMaxResults(0);
        bool ok = pScan->start(durationMs);
        if (!ok) {
            scanRunning = false;
            LOGLN("[BLE] >>> scan start FAILED");
            return;
        }
        LOGF("[BLE] >>> scan started (%us, all BLE devices)\n", (unsigned)(durationMs / 1000));
    }

    bool isScanRunning() const { return scanRunning; }

    int getFoundCount() const {
        portENTER_CRITICAL(&foundMux);
        int c = foundCount;
        portEXIT_CRITICAL(&foundMux);
        return c;
    }

    bool getFoundDevice(int idx, FoundDevice& out) const {
        bool ok = false;
        portENTER_CRITICAL(&foundMux);
        if (idx >= 0 && idx < foundCount) {
            out = foundDevices[idx];
            ok = true;
        }
        portEXIT_CRITICAL(&foundMux);
        return ok;
    }

    // --- Connect (async, non-blocking) ---
    // Protocol-specific GATT service/characteristic selection. Unknown keeps
    // the legacy fallback (0xFF00 -> 0xFFE0).
    void setProtocol(uint8_t proto) {
        expectSvc = 0;
        expectWrite = 0;
        expectNotify = 0;
        expectShared = false;
        altSvc = 0;
        altWrite = 0;
        altNotify = 0;
        altShared = false;
        if (proto == kProtoJbd || proto == kProtoSeplosV2) {
            expectSvc = BMS_SVC_UUID;
            expectWrite = BMS_WRITE_UUID;
            expectNotify = BMS_NOTIFY_UUID;
        } else if (proto == kProtoNeey || proto == kProtoJk) {
            expectSvc = 0xFFE0;
            expectWrite = 0xFFE1;
            expectNotify = 0xFFE1;
            expectShared = true;
        } else if (proto == kProtoSeplos || proto == kProtoPace) {
            expectSvc = 0xFFF0;
            expectWrite = 0xFFF2;
            expectNotify = 0xFFF1;
        } else if (proto == kProtoDaly) {
            // Older firmware uses FFF0/FFF1/FFF2; newer DL/JHB boards use
            // FF00/FF01/FF02.
            expectSvc = 0xFFF0;
            expectWrite = 0xFFF2;
            expectNotify = 0xFFF1;
            altSvc = 0xFF00;
            altWrite = 0xFF02;
            altNotify = 0xFF01;
        }
    }

    void connectAsync(const String& rawMac, uint8_t proto = kProtoUnknown) {
        if (!initialized) return;
        setProtocol(proto);

        if (pScan && pScan->isScanning()) pScan->stop();
        scanRunning = false;

        if (pClient) {
            if (pClient->isConnected()) {
                pClient->disconnect();
            } else if (connecting || attemptInProgress) {
                pClient->cancelConnect();
            }
        }

        connectMac = rawMac;
        connectMac.trim();
        connectMac.toLowerCase();
        rxBuf.clear();
        txChar = nullptr;
        rxChar = nullptr;
        txWriteWithResponse = false;
        connected = false;
        serviceReady = false;
        attemptInProgress = false;
        cbConnected = false;
        cbDisconnected = false;
        cbConnectFail = false;
        discoverAttempts = 0;
        lastDiscoverMs = 0;
        connectAttempts = 0;
        connecting = true;
        nextAttemptMs = millis();
        LOGF("[BLE] >>> connectAsync %s\n", connectMac.c_str());
    }

    void disconnect() {
        if (!initialized) return;
        bool wasAttempting = connecting || attemptInProgress;
        connecting = false;
        attemptInProgress = false;
        if (pClient) {
            if (pClient->isConnected()) pClient->disconnect();
            else if (wasAttempting) pClient->cancelConnect();
        }
        connected = false;
        serviceReady = false;
        txChar = nullptr;
        rxChar = nullptr;
        txWriteWithResponse = false;
        rxBuf.clear();
        cbConnected = false;
        cbDisconnected = false;
        cbConnectFail = false;
    }

    bool isConnected() const { return connected && serviceReady; }
    bool isConnecting() const { return connecting; }
    bool isDiscovering() const { return connected && !serviceReady; }

    // --- Data I/O ---
    int available() const { return rxBuf.available(); }
    int read() { return rxBuf.pop(); }
    int peek() const { return rxBuf.peek(); }

    size_t write(const uint8_t* data, size_t len) {
        if (!connected || !serviceReady || !txChar || len == 0) {
            LOGF("[BLE] >>> write FAILED (connected=%d ready=%d txChar=%p)\n",
                 (int)connected, (int)serviceReady, (void*)txChar);
            return 0;
        }
        if (len > maxTxSize) {
            LOGF("[BLE] >>> write FAILED: len %u > maxTx %u\n", (unsigned)len, (unsigned)maxTxSize);
            return 0;
        }
        bool ok = txChar->writeValue((uint8_t*)data, len, txWriteWithResponse);
        if (!ok) {
            LOGLN("[BLE] >>> write FAILED (writeValue returned false)");
            return 0;
        }
        return len;
    }

    // --- Non-blocking loop (call every 10-50ms from BLE task) ---
    void loop() {
        if (!initialized) return;
        uint32_t now = millis();

        // Process scan end callback; ignore stale callbacks from a stopped
        // previous scan (they arrive before the new scan duration elapsed).
        if (scanEndPending) {
            scanEndPending = false;
            if (scanRunning && (scanEndMs - scanStartMs) >= scanDurationMs - 500) {
                scanRunning = false;
                LOGF("[BLE] >>> scan ended: %d found\n", getFoundCount());
            }
        }

        // Timer fallback in case onScanEnd is missed
        if (scanRunning) {
            if (now - scanStartMs >= scanDurationMs + 2000) {
                LOGLN("[BLE] >>> scan fallback timeout, stopping");
                if (pScan && pScan->isScanning()) pScan->stop();
                scanRunning = false;
            }
        }

        // Process disconnect callback event
        if (cbDisconnected) {
            cbDisconnected = false;
            if (attemptInProgress && !connected) {
                attemptInProgress = false;
                handleConnectFailure(-3, now);
            }
            serviceReady = false;
            txChar = nullptr;
            rxChar = nullptr;
            txWriteWithResponse = false;
            rxBuf.clear();
            discoverAttempts = 0;
        }

        // Process connect-failure callback event
        if (cbConnectFail) {
            int reason = cbFailReason;
            cbConnectFail = false;
            if (attemptInProgress) {
                attemptInProgress = false;
                handleConnectFailure(reason, now);
            }
        }

        // Process connect-success callback event
        if (cbConnected) {
            cbConnected = false;
            attemptInProgress = false;
            discoverAttempts = 0;
            lastDiscoverMs = 0;
            LOGF("[BLE] >>> onConnect: GATT connected (%s)\n", connectMac.c_str());
        }

        // Service discovery after GATT connect
        if (connected && !serviceReady) {
            discoverAndSetup(now);
        }

        // Connection attempts (async)
        if (connecting && !connected && !attemptInProgress) {
            if ((int32_t)(now - nextAttemptMs) >= 0) {
                attemptInProgress = true;
                attemptStartMs = now;
                connectAttempts++;
                LOGF("[BLE] >>> connect attempt %d to %s\n", connectAttempts, connectMac.c_str());
                NimBLEAddress addr(connectMac.c_str(), 0);
                bool started = pClient->connect(addr, true, true, true);
                if (!started) {
                    attemptInProgress = false;
                    handleConnectFailure(-1, now);
                }
            }
        } else if (attemptInProgress && !connected) {
            if (now - attemptStartMs >= kConnectAttemptTimeoutMs) {
                LOGF("[BLE] >>> connect timeout (attempt %d)\n", connectAttempts);
                pClient->cancelConnect();
                attemptInProgress = false;
                handleConnectFailure(-2, now);
            }
        }
    }

    void discoverAndSetup(uint32_t now = 0) {
        if (!connected || serviceReady) return;
        if (now == 0) now = millis();
        if (now - lastDiscoverMs < kDiscoverRetryMs) return;
        lastDiscoverMs = now;

        if (discoverAttempts >= kDiscoverMaxAttempts) {
            LOGLN("[BLE] >>> GIVE UP service discovery");
            pClient->disconnect();
            connected = false;
            connecting = false;
            return;
        }
        discoverAttempts++;

        // Protocol-specific service first; otherwise legacy fallback:
        // JBD service 0xFF00; JBD clones / Neey / JK use 0xFFE0.
        NimBLERemoteService* svc = nullptr;
        bool sharedChar = false;
        uint16_t useWrite = expectWrite;
        uint16_t useNotify = expectNotify;
        if (expectSvc) {
            svc = pClient->getService(NimBLEUUID(expectSvc));
            sharedChar = expectShared;
        }
        if (!svc && altSvc) {
            svc = pClient->getService(NimBLEUUID(altSvc));
            useWrite = altWrite;
            useNotify = altNotify;
            sharedChar = altShared;
            LOGF("[BLE] >>> using alternate service 0x%04X\n", (unsigned)altSvc);
        }
        if (!svc) {
            svc = pClient->getService(NimBLEUUID((uint16_t)BMS_SVC_UUID));
            sharedChar = false;
            useWrite = BMS_WRITE_UUID;
            useNotify = BMS_NOTIFY_UUID;
            if (!svc) {
                svc = pClient->getService(NimBLEUUID((uint16_t)0xFFE0));
                if (svc) {
                    sharedChar = true;
                    useWrite = 0xFFE1;
                    useNotify = 0xFFE1;
                }
            }
        }
        if (!svc) {
            LOGF("[BLE] >>> BMS service not found (attempt %d/%d)\n",
                 discoverAttempts, kDiscoverMaxAttempts);
            if (discoverAttempts >= kDiscoverMaxAttempts) {
                pClient->disconnect();
                connected = false;
                connecting = false;
            }
            return;
        }

        // Neey/EnerKey/JK: characteristic 0xFFE1 is used for both write and notify.
        if (sharedChar) {
            uint16_t sharedUuid = useNotify ? useNotify : (uint16_t)0xFFE1;
            NimBLERemoteCharacteristic* shared =
                svc->getCharacteristic(NimBLEUUID(sharedUuid));
            if (shared) {
                txChar = shared;
                rxChar = shared;
            }
        }

        // Direct UUID lookup (more reliable than getCharacteristics())
        if (!txChar) {
            uint16_t wUuid = useWrite ? useWrite : (uint16_t)BMS_WRITE_UUID;
            txChar = svc->getCharacteristic(NimBLEUUID(wUuid));
        }
        if (!rxChar) {
            uint16_t nUuid = useNotify ? useNotify : (uint16_t)BMS_NOTIFY_UUID;
            rxChar = svc->getCharacteristic(NimBLEUUID(nUuid));
        }

        if (!txChar && !rxChar) {
            auto chars = svc->getCharacteristics(true);
            LOGF("[BLE] >>> UUID lookup failed, %d chars available\n", (int)chars.size());
            for (auto* c : chars) {
                if ((c->canWrite() || c->canWriteNoResponse()) && !txChar) txChar = c;
                if (c->canNotify() && !rxChar) rxChar = c;
            }
        }

        if (txChar && rxChar) {
            bool subOk = rxChar->subscribe(true, [this](NimBLERemoteCharacteristic*, uint8_t* p, size_t len, bool) {
                rxBuf.addBuf(p, len);
            });
            if (subOk) {
                uint16_t mtu = pClient->getMTU();
                maxTxSize = (mtu > 3) ? (uint16_t)(mtu - 3) : 20;
                if (maxTxSize > 244) maxTxSize = 244;
                // Older JBD BLE modules expose FF02 as "Read + Write"
                // (write-with-response only); newer ones expose
                // "Read + Write Without Response". Sending the wrong ATT
                // opcode is silently ignored by the old module (no reply).
                bool canW = txChar->canWrite();
                bool canWnr = txChar->canWriteNoResponse();
                txWriteWithResponse = canW && !canWnr;
                serviceReady = true;
                discoverAttempts = 0;
                LOGF("[BLE] >>> READY (MTU=%u, maxTx=%u, tx=%s, rx=%s, write=%s, props=%u/%u)\n",
                     (unsigned)mtu, (unsigned)maxTxSize,
                     txChar->getUUID().toString().c_str(),
                     rxChar->getUUID().toString().c_str(),
                     txWriteWithResponse ? "rsp" : "no-rsp",
                     canW ? 1 : 0, canWnr ? 1 : 0);
                return;
            }
            LOGLN("[BLE] >>> subscribe failed");
        } else {
            LOGF("[BLE] >>> chars missing (tx=%d rx=%d, attempt %d/%d)\n",
                 txChar != nullptr, rxChar != nullptr, discoverAttempts, kDiscoverMaxAttempts);
        }

        if (discoverAttempts >= kDiscoverMaxAttempts) {
            LOGLN("[BLE] >>> GIVE UP (no usable chars)");
            pClient->disconnect();
            connected = false;
            connecting = false;
        }
    }

private:
    void handleConnectFailure(int reason, uint32_t now) {
        if (!connecting) return;
        if (connectAttempts >= kMaxConnectAttempts) {
            LOGF("[BLE] >>> connect FAILED after %d attempts (reason=%d)\n",
                 connectAttempts, reason);
            connecting = false;
            connected = false;
        } else {
            nextAttemptMs = now + kConnectRetryMs;
            LOGF("[BLE] >>> connect attempt %d failed (reason=%d), retry in %ums\n",
                 connectAttempts, reason, (unsigned)kConnectRetryMs);
        }
    }

    // --- NimBLEClientCallbacks (run in NimBLE host task) ---
    void onConnect(NimBLEClient*) override {
        connected = true;
        connecting = false;
        serviceReady = false;
        cbConnected = true;
    }

    void onDisconnect(NimBLEClient*, int reason) override {
        connected = false;
        serviceReady = false;
        cbDisconnected = true;
        cbDisconnectReason = reason;
        (void)cbDisconnectReason;
    }

    void onConnectFail(NimBLEClient*, int reason) override {
        cbConnectFail = true;
        cbFailReason = reason;
    }

    NimBLEClient* pClient = nullptr;
    NimBLEScan* pScan = nullptr;
    NimBLERemoteCharacteristic* txChar = nullptr;
    NimBLERemoteCharacteristic* rxChar = nullptr;
    bool txWriteWithResponse = false;
    uint16_t expectSvc = 0;
    uint16_t expectWrite = 0;
    uint16_t expectNotify = 0;
    bool expectShared = false;
    uint16_t altSvc = 0;
    uint16_t altWrite = 0;
    uint16_t altNotify = 0;
    bool altShared = false;

    bool initialized = false;
    volatile bool connected = false;
    volatile bool serviceReady = false;
    volatile bool connecting = false;
    volatile bool attemptInProgress = false;
    volatile bool cbConnected = false;
    volatile bool cbDisconnected = false;
    volatile bool cbConnectFail = false;
    volatile int cbFailReason = 0;
    volatile int cbDisconnectReason = 0;
    volatile bool scanRunning = false;
    volatile bool scanEndPending = false;
    volatile uint32_t scanEndMs = 0;

    int discoverAttempts = 0;
    uint32_t lastDiscoverMs = 0;
    uint32_t connectAttempts = 0;
    uint16_t maxTxSize = 244;

    String connectMac;
    uint32_t nextAttemptMs = 0;
    uint32_t attemptStartMs = 0;
    uint32_t scanStartMs = 0;
    uint32_t scanDurationMs = 0;

    static constexpr uint8_t kMaxConnectAttempts = 2;
    static constexpr uint32_t kConnectRetryMs = 1000;
    static constexpr uint32_t kConnectAttemptTimeoutMs = 5000;
    static constexpr uint8_t kDiscoverMaxAttempts = 2;
    static constexpr uint32_t kDiscoverRetryMs = 1000;
    static constexpr int kFoundMax = 32;

    mutable portMUX_TYPE foundMux = portMUX_INITIALIZER_UNLOCKED;
    FoundDevice foundDevices[kFoundMax]{};
    int foundCount = 0;

    RingBuf<4096> rxBuf;
};

// Global singleton
extern BleTransport ble;
