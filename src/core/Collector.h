#pragma once
#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../bms/BleTransport.h"
#include "../bms/BmsRegistry.h"
#include "../config/Config.h"
#include "../bms/jbd/JbdDriver.h"
#include "../bms/neey/NeeyDriver.h"
#include "../bms/jk/JkDriver.h"
#include "../bms/daly/DalyDriver.h"
#include "../bms/seplos/SeplosDriver.h"
#include "../bms/seplos/SeplosV2Driver.h"
#include "../bms/pace/PaceDriver.h"
#include "../wifi/WifiManager.h"
#include "BmsLog.h"
#include "Log.h"
#include "Mutex.h"

/**
 * Main collector state machine — runs in its own FreeRTOS task.
 * BLE work is isolated from WiFi/WebServer.
 *
 * Current device identity is tracked by MAC (not array index), so concurrent
 * removal from the Web UI can never cause queries against a shifted entry.
 * Shared state is accessed via BmsRegistry/Config (both lock the global
 * recursive state mutex internally).
 */
class Collector {
public:
    enum State : uint8_t {
        ST_IDLE,
        ST_SCANNING,
        ST_CONNECTING,
        ST_QUERYING,
        ST_DISCONNECTING
    };

    Collector() : jbdDriver(), neeyDriver(), jkDriver(), dalyDriver(),
                  seplosDriver(), seplosV2Driver(), paceDriver() {}

    void begin() {
        ble.begin();
        state = ST_IDLE;
        // First automatic scan only after the full scan interval; the user
        // starts the initial scan via the Web UI button.
        lastScanMs = millis();
        lastScanEndMs = 0;
        currentMac = "";
        lastDataMs = 0;

        loadKnownMacs();

        BaseType_t ok = xTaskCreate(
            &Collector::taskTrampoline,
            "ble_task",
            12288,         // stack (BLE GATT + JSON/log formatting)
            this,
            1,             // priority (main=1, WiFi≈23)
            nullptr
        );
        if (ok != pdPASS) {
            LOGE("[BMS] >>> BLE task creation FAILED");
        } else {
            LOGLN("[BMS] >>> BLE task started (prio 1)");
        }
    }

    // --- Public API (called from main/Web task) ---
    void forceScan() {
        // Ignore repeated clicks while a scan is already running; queued
        // back-to-back NimBLE scans were unstable.
        if (state == ST_SCANNING) return;
        forceScanFlag = true;
    }

    State getState() const { return state; }

    String getCurrentMac() {
        StateLock lock;
        return currentMac;
    }

    uint32_t getLastScanMs() const { return lastScanMs; }
    BmsRegistry& getRegistry() { return registry; }

    const char* getStateName() const {
        switch (state) {
            case ST_IDLE: return "Idle";
            case ST_SCANNING: return "Scanning";
            case ST_CONNECTING: return "Connecting";
            case ST_QUERYING: return "Querying";
            case ST_DISCONNECTING: return "Disconnecting";
            default: return "?";
        }
    }

private:
    static void taskTrampoline(void* param) {
        auto* self = static_cast<Collector*>(param);
        for (;;) {
            ble.loop();       // pump BLE transport (async connect/discover/scan fallback)
            self->loop();
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }

    void loop() {
        uint32_t now = millis();

        uint32_t qIntMs, sIntMs;
        {
            StateLock lock;
            qIntMs = (uint32_t)cfg.queryIntervalSec * 1000UL;
            sIntMs = (uint32_t)cfg.scanIntervalSec * 1000UL;
        }

        switch (state) {
            case ST_IDLE: {
                // Never start a scan while a GATT connection/discovery is still
                // active; let the disconnect settle first.
                if (ble.isConnected() || ble.isDiscovering() || ble.isConnecting()) {
                    activeDriver->disconnect();
                    break;
                }
                // Manual scan (debounced 500ms after previous scan ended)
                if (forceScanFlag) {
                    if (lastScanEndMs == 0 || (now - lastScanEndMs) >= 500) {
                        forceScanFlag = false;
                        startScan();
                    }
                    // Wait for the cooldown; do not start a query in between.
                    break;
                }
                // Periodic auto scan (0 disables automatic scanning)
                if (sIntMs > 0 && (now - lastScanMs) >= sIntMs) {
                    startScan();
                    break;
                }
                // Query enabled devices in rotation
                String nextMac;
                if (registry.getNextQueryMac(now, qIntMs, nextMac)) {
                    startConnect(nextMac);
                }
                break;
            }

            case ST_SCANNING: {
                if (!ble.isScanRunning()) {
                    finishScan(now, sIntMs);
                }
                break;
            }

            case ST_CONNECTING: {
                if (currentMac.length() == 0) {
                    state = ST_IDLE;
                    break;
                }
                Device dev;
                if (!registry.find(currentMac, dev)) {
                    LOGF("[BMS] >>> Device %s removed, aborting connect\n", currentMac.c_str());
                    finishConnect();
                    break;
                }
                if (ble.isConnected()) {
                    LOGF("[BMS] >>> CONNECTED (%dms)\n", (int)(now - connectStartMs));
                    state = ST_QUERYING;
                    activeDriver->setName(dev.name);
                    queryStartMs = now;
                    lastDataMs = 0;
                } else if (ble.isDiscovering()) {
                    // service discovery in progress
                } else if (!ble.isConnecting()) {
                    LOGF("[BMS] >>> Connect FAILED (%s)\n", currentMac.c_str());
                    registry.markUnreachable(currentMac, now);
                    finishConnect();
                } else if (now - connectStartMs > 15000) {
                    LOGF("[BMS] >>> Connect TIMEOUT (%s)\n", currentMac.c_str());
                    registry.markUnreachable(currentMac, now);
                    finishConnect();
                }
                break;
            }

            case ST_QUERYING: {
                Device dev;
                if (!registry.find(currentMac, dev)) {
                    LOGF("[BMS] >>> Device %s removed, aborting query\n", currentMac.c_str());
                    finishConnect();
                    break;
                }
                activeDriver->poll();

                if (activeDriver->hasNewData()) {
                    BmsData d = activeDriver->getData();
                    d.name = dev.name;
                    if (registry.updateData(currentMac, d, now)) {
                        lastDataMs = now;
                    } else {
                        LOGF("[BMS] >>> Device %s removed, discard data\n", currentMac.c_str());
                        finishConnect();
                        break;
                    }
                }

                // BLE link dropped unexpectedly before we finished -> abort early
                if (!ble.isConnected() && !ble.isDiscovering() && !ble.isConnecting()) {
                    LOGLN("[BMS] >>> BLE link lost during query");
                    if (lastDataMs == 0) registry.markUnreachable(currentMac, now);
                    finishConnect();
                    break;
                }

                // Disconnect 5s after last data, or after 15s without any data.
                if (lastDataMs > 0 && (now - lastDataMs) > 5000) {
                    LOGF("[BMS] >>> Query done, disconnecting (data %ds ago)\n",
                         (int)((now - lastDataMs) / 1000));
                    finishConnect();
                } else if (lastDataMs == 0 && (now - queryStartMs) > 15000) {
                    LOGLN("[BMS] >>> No data after 15s, disconnecting");
                    registry.markUnreachable(currentMac, now);
                    finishConnect();
                }
                break;
            }

            case ST_DISCONNECTING: {
                if (now - disconnectStartMs > 500) {
                    state = ST_IDLE;
                }
                break;
            }
        }
    }

    void startScan() {
        LOGLN("[BMS] >>> Start scan (10s)");
        activeDriver->disconnect();
        currentMac = "";
        state = ST_SCANNING;
        ble.startScan(10000);
    }

    void finishScan(uint32_t now, uint32_t scanIntervalMs) {
        (void)scanIntervalMs;
        int found = ble.getFoundCount();
        LOGF("[BMS] >>> Scan done: %d devices\n", found);

        bool namesChanged = false;
        int skippedFull = 0;

        for (int i = 0; i < found; i++) {
            BleTransport::FoundDevice fd;
            if (!ble.getFoundDevice(i, fd)) continue;

            String mac = Config::normMac(String(fd.address));
            if (!Config::isValidMac(mac)) continue;
            String scanName(fd.name);
            scanName.trim();

            String scanProto = "unknown";
            if (fd.protocolHint == BleTransport::kProtoNeey) scanProto = "neey";
            else if (fd.protocolHint == BleTransport::kProtoJk) scanProto = "jk";
            else if (fd.protocolHint == BleTransport::kProtoDaly) scanProto = "daly";
            else if (fd.protocolHint == BleTransport::kProtoSeplos) scanProto = "seplos";
            else if (fd.protocolHint == BleTransport::kProtoSeplosV2) scanProto = "seplos_v2";
            else if (fd.protocolHint == BleTransport::kProtoPace) scanProto = "pace";
            else if (fd.protocolHint == BleTransport::kProtoJbd) scanProto = "jbd";

            if (scanProto == "unknown" && fd.advLen > 0) {
                for (int off = 0; off < fd.advLen; off += 24) {
                    int n = (int)fd.advLen - off;
                    if (n > 24) n = 24;
                    char hex[49];
                    for (int j = 0; j < n; j++) {
                        snprintf(hex + j * 2, 3, "%02x", fd.adv[off + j]);
                    }
                    hex[n * 2] = '\0';
                    LOGF("[ADV] %s: %s\n", fd.address, hex);
                }
            }

            if (cfg.hasKnownMac(mac)) {
                String storedName = cfg.getName(mac);
                String useName = storedName.length() ? storedName : scanName;
                String proto = cfg.getProtocol(mac);
                if (fd.protocolHint != BleTransport::kProtoUnknown) {
                    if (proto.length() == 0 || proto != scanProto) {
                        proto = scanProto;
                        cfg.setProtocol(mac, proto);
                        namesChanged = true;
                    }
                }
                if (proto.length() == 0) proto = "unknown";
                if (!registry.ensureDevice(mac, useName, cfg.isEnabled(mac), proto)) {
                    skippedFull++;
                } else if (storedName.length() == 0 && scanName.length() > 0) {
                    cfg.setName(mac, scanName);
                    registry.updateName(mac, scanName);
                    namesChanged = true;
                }
            } else {
                // Unknown advertiser: show it in the list, unchecked, not persisted.
                if (!registry.upsertScanned(mac, scanName, scanProto)) {
                    // Existing entry or registry full
                    if (registry.indexOf(mac) < 0) skippedFull++;
                }
            }
            registry.updateScanDiag(mac, fd.adv, fd.advLen, fd.addrType, fd.rssi);
        }

        if (namesChanged) cfg.save();
        if (skippedFull > 0) {
            LOGF("[BMS] >>> Registry full (%d devices), %d scan entries skipped\n",
                 BMS_MAX_DEVICES, skippedFull);
        }

        lastScanMs = now;
        lastScanEndMs = now;
        state = ST_IDLE;
    }

    void startConnect(const String& mac) {
        Device dev;
        if (!registry.find(mac, dev)) return;

        LOGF("[BMS] >>> Connect: %s (%s, %s)\n", dev.name.c_str(), dev.mac.c_str(),
             dev.protocol.c_str());
        {
            StateLock lock;
            currentMac = dev.mac;
        }
        state = ST_CONNECTING;
        connectStartMs = millis();
        lastDataMs = 0;
        uint32_t qInt;
        {
            StateLock lock;
            qInt = (uint32_t)cfg.queryIntervalSec * 1000UL;
        }
        if (dev.protocol == "neey") activeDriver = &neeyDriver;
        else if (dev.protocol == "jk") activeDriver = &jkDriver;
        else if (dev.protocol == "daly") activeDriver = &dalyDriver;
        else if (dev.protocol == "seplos") activeDriver = &seplosDriver;
        else if (dev.protocol == "seplos_v2") activeDriver = &seplosV2Driver;
        else if (dev.protocol == "pace") activeDriver = &paceDriver;
        else activeDriver = &jbdDriver;
        activeDriver->setQueryInterval(qInt);
        activeDriver->connectByMac(dev.mac);
    }

    void finishConnect() {
        LOGF("[BMS] >>> Disconnect BMS %s\n", currentMac.c_str());
        if (currentMac.length() > 0) {
            registry.markQueryAttempt(currentMac, millis());
        }
        activeDriver->disconnect();
        {
            StateLock lock;
            currentMac = "";
        }
        lastDataMs = 0;
        state = ST_DISCONNECTING;
        disconnectStartMs = millis();
    }

    void loadKnownMacs() {
        String known;
        String enabledSet;
        {
            StateLock lock;
            known = cfg.knownMacs;
            enabledSet = cfg.enabledMacs;
        }
        if (known.length() == 0) return;

        int start = 0;
        while (start <= (int)known.length()) {
            int end = known.indexOf(',', start);
            if (end < 0) end = known.length();
            String mac = Config::normMac(known.substring(start, end));
            if (end >= (int)known.length()) start = known.length() + 1;
            else start = end + 1;
            if (!Config::isValidMac(mac)) continue;

            bool enabled = Config::csvContains(enabledSet, mac);
            String name = cfg.getName(mac);
            String proto = cfg.getProtocol(mac);
            if (proto.length() == 0) proto = "jbd";
            if (registry.ensureDevice(mac, name, enabled, proto)) {
                LOGF("[BMS] >>> %s: %s (enabled=%d)\n",
                     enabled ? "Enabled" : "Disabled", mac.c_str(), (int)enabled);
            } else {
                LOGF("[BMS] >>> Registry full, cannot load %s\n", mac.c_str());
            }
        }
    }

    // --- Members ---
    JbdDriver jbdDriver;
    NeeyDriver neeyDriver;
    JkDriver jkDriver;
    DalyDriver dalyDriver;
    SeplosDriver seplosDriver;
    SeplosV2Driver seplosV2Driver;
    PaceDriver paceDriver;
    BmsDriver* activeDriver = &jbdDriver;
    BmsRegistry registry;
    volatile State state = ST_IDLE;
    String currentMac;              // guarded by state mutex for cross-task reads
    volatile bool forceScanFlag = false;
    volatile uint32_t lastScanMs = 0;
    volatile uint32_t lastScanEndMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t connectStartMs = 0;
    uint32_t queryStartMs = 0;
    uint32_t disconnectStartMs = 0;
};
