#pragma once
#include <Arduino.h>
#include <vector>
#include <string.h>
#include "BmsData.h"
#include "jbd/JbdProtocol.h"
#include "../config/Config.h"
#include "../core/Mutex.h"

/**
 * Central BMS registry.
 *
 * Thread-safety: every method locks the global recursive state mutex.
 * Raw pointers are never handed out; callers get copies/snapshots.
 *
 * Device state separates user intent from connectivity:
 *   enabled : user wants this BMS queried (checkbox, persisted in NVS)
 *   online  : last connect/query or scan succeeded (informational only)
 *   known   : valid data has been received at least once
 */
struct Device {
    String mac;
    String name;
    String protocol = "unknown";
    bool enabled = false;
    bool online = false;
    bool known = false;
    bool queryOk = false;       // last completed query returned valid data
    uint32_t lastQueryMs = 0;   // last finished query attempt (success or fail)
    uint32_t lastSeenMs = 0;    // last scan discovery
    // Scan diagnostics (RAM only, from advertising packets)
    bool scanDiag = false;
    int rssi = 0;
    uint8_t addrType = 0;       // 0 = public, 1 = random
    uint8_t advLen = 0;
    uint8_t adv[62] = {};
    BmsData data;
};

class BmsRegistry {
public:
    static String sanitizeName(const String& in) {
        String out;
        out.reserve(20);
        for (size_t i = 0; i < in.length() && out.length() < 20; i++) {
            char c = in[i];
            if (c == '|' || c == ';') c = ' ';
            if ((uint8_t)c < 0x20 || (uint8_t)c >= 0x7F) continue;
            out += c;
        }
        out.trim();
        return out;
    }

    int count() const {
        StateLock lock;
        return (int)devices.size();
    }

    int indexOf(const String& rawMac) const {
        StateLock lock;
        String mac = Config::normMac(rawMac);
        for (size_t i = 0; i < devices.size(); i++) {
            if (devices[i].mac.equalsIgnoreCase(mac)) return (int)i;
        }
        return -1;
    }

    bool find(const String& rawMac, Device& out) const {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0) return false;
        out = devices[idx];
        return true;
    }

    std::vector<Device> snapshot() const {
        StateLock lock;
        return devices;
    }

    // Add a device discovered during a BLE scan.
    // New devices start disabled (unchecked) so random BLE advertisements are
    // never queried until the user explicitly enables them.
    // Returns true if a new entry was added.
    bool upsertScanned(const String& rawMac, const String& rawName,
                       const String& rawProtocol = "unknown") {
        StateLock lock;
        String mac = Config::normMac(rawMac);
        if (!Config::isValidMac(mac)) return false;
        String proto = Config::sanitizeProtocol(rawProtocol);
        if (proto.length() == 0) proto = "unknown";

        int idx = findIdxLocked(mac);
        if (idx >= 0) {
            devices[idx].online = true;
            devices[idx].lastSeenMs = millis();
            if (rawName.length() > 0) {
                // Keep the persisted/known name if one exists.
                if (!devices[idx].known && !cfg.hasKnownMac(mac)) {
                    setNameLocked(idx, rawName);
                }
            }
            if (devices[idx].protocol != proto) {
                devices[idx].protocol = proto;
                devices[idx].data.protocolId = proto;
            }
            return false;
        }

        if ((int)devices.size() >= BMS_MAX_DEVICES) return false;

        Device d;
        d.mac = mac;
        d.name = sanitizeName(rawName);
        d.protocol = proto;
        d.enabled = false;
        d.online = true;
        d.known = false;
        d.lastQueryMs = 0;
        d.lastSeenMs = millis();
        d.data.reset();
        d.data.address = mac;
        d.data.name = d.name;
        d.data.protocolId = proto;
        devices.push_back(d);
        return true;
    }

    // Store raw advertising diagnostics for a scanned device (RAM only).
    bool updateScanDiag(const String& rawMac, const uint8_t* adv, uint8_t advLen,
                        uint8_t addrType, int rssi) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0) return false;
        Device& d = devices[idx];
        d.rssi = rssi;
        d.addrType = addrType;
        if (adv && advLen > 0) {
            uint8_t n = advLen;
            if (n > sizeof(d.adv)) n = sizeof(d.adv);
            memcpy(d.adv, adv, n);
            d.advLen = n;
        }
        d.scanDiag = true;
        return true;
    }

    // Ensure a persisted (known) device exists, optionally update name/enabled/protocol.
    bool ensureDevice(const String& rawMac, const String& rawName, bool enabled,
                      const String& rawProtocol = "") {
        StateLock lock;
        String mac = Config::normMac(rawMac);
        if (!Config::isValidMac(mac)) return false;
        String proto = Config::sanitizeProtocol(rawProtocol);

        int idx = findIdxLocked(mac);
        if (idx < 0) {
            if ((int)devices.size() >= BMS_MAX_DEVICES) return false;
            Device d;
            d.mac = mac;
            d.name = sanitizeName(rawName.length() ? rawName : cfg.getName(mac));
            d.protocol = proto.length() ? proto : "unknown";
            d.enabled = enabled;
            d.online = false;
            d.known = false;
            d.data.reset();
            d.data.address = mac;
            d.data.name = d.name;
            d.data.protocolId = d.protocol;
            devices.push_back(d);
            return true;
        }

        devices[idx].enabled = enabled;
        if (rawName.length() > 0) setNameLocked(idx, rawName);
        if (proto.length() > 0 && devices[idx].protocol != proto) {
            devices[idx].protocol = proto;
            devices[idx].data.protocolId = proto;
        }
        return true;
    }

    void updateName(const String& rawMac, const String& rawName) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx >= 0) setNameLocked(idx, rawName);
    }

    void setEnabled(const String& rawMac, bool en) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx >= 0) devices[idx].enabled = en;
    }

    void setOnline(const String& rawMac, bool online) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx >= 0) devices[idx].online = online;
    }

    // Mark a successful query: copy data, mark online/known, schedule next query.
    bool updateData(const String& rawMac, const BmsData& newData, uint32_t now) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0) return false;
        Device& d = devices[idx];
        d.data = newData;
        d.data.address = d.mac;
        d.data.name = d.name;
        if (d.data.protocolId.length() == 0) d.data.protocolId = d.protocol;
        d.protocol = d.data.protocolId;
        d.online = true;
        d.known = true;
        d.queryOk = true;
        d.lastQueryMs = now;
        return true;
    }

    // Mark a failed query attempt: informational only, never disables the device.
    bool markUnreachable(const String& rawMac, uint32_t now) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0) return false;
        devices[idx].online = false;
        devices[idx].queryOk = false;
        devices[idx].lastQueryMs = now;
        return true;
    }

    // Record that a query cycle started (connect initiated).
    bool markQueryAttempt(const String& rawMac, uint32_t now) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0) return false;
        devices[idx].lastQueryMs = now;
        return true;
    }

    bool remove(const String& rawMac) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0) return false;
        devices.erase(devices.begin() + idx);
        return true;
    }

    // Pick the enabled device that is most overdue (oldest lastQueryMs).
    // Never-queried enabled devices (lastQueryMs == 0) are served first.
    bool getNextQueryMac(uint32_t now, uint32_t intervalMs, String& macOut) const {
        StateLock lock;
        int best = -1;
        uint32_t bestAge = 0;
        for (size_t i = 0; i < devices.size(); i++) {
            const Device& d = devices[i];
            if (!d.enabled) continue;
            if (d.lastQueryMs == 0) {
                macOut = d.mac;
                return true;
            }
            uint32_t age = now - d.lastQueryMs;  // wrap-safe unsigned diff
            if (age >= intervalMs) {
                if (best < 0 || age > bestAge) {
                    best = (int)i;
                    bestAge = age;
                }
            }
        }
        if (best < 0) return false;
        macOut = devices[best].mac;
        return true;
    }

    // Update the stored BMS-side name for a scanned/persisted device.
    void refreshNameFromScan(const String& rawMac, const String& rawName) {
        StateLock lock;
        int idx = findIdxLocked(rawMac);
        if (idx < 0 || rawName.length() == 0) return;
        // Only replace if not customized by a known device name.
        if (!cfg.hasKnownMac(rawMac)) {
            setNameLocked(idx, rawName);
        }
    }

private:
    int findIdxLocked(const String& rawMac) const {
        String mac = Config::normMac(rawMac);
        for (size_t i = 0; i < devices.size(); i++) {
            if (devices[i].mac.equalsIgnoreCase(mac)) return (int)i;
        }
        return -1;
    }

    void setNameLocked(int idx, const String& rawName) {
        String n = sanitizeName(rawName);
        devices[idx].name = n;
        devices[idx].data.name = n;
    }

    std::vector<Device> devices;
};
