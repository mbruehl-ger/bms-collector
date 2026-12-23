#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_mac.h>
#include "../core/Mutex.h"

#ifndef BMS_MAX_DEVICES
#define BMS_MAX_DEVICES 16
#endif

/**
 * Persistent configuration stored in ESP32 NVS (namespace "bmscfg").
 * Namespace and key names are kept compatible with older firmware.
 *
 * List fields:
 *   knownMacs / enabledMacs: comma-separated lowercase MACs
 *   bmsNames: "aa:bb:...|Name;cc:dd:...|Name" (no '|' or ';' inside names)
 */
struct Config {
    // WiFi STA credentials (persisted only after a successful connection)
    String wifiSsid = "";
    String wifiPassword = "";

    // Device identity (shown in the Web UI header and advertised on the network)
    String deviceName = "";         // human-readable name; default bms-collector-<mac3>

    // AP fallback (active while STA is not connected)
    bool apEnabled = true;          // legacy key, AP is controlled by STA state
    String apSsid = "BLEBMS";
    String apPassword = "admin123"; // WPA2 needs >= 8 chars

    // Intervals (seconds)
    uint32_t queryIntervalSec = 30;   // 5..600
    uint32_t scanIntervalSec = 300;   // 0 = auto scan off, else 10..3600

    // MQTT (M4 — Victron D-Bus format)
    bool mqttEnabled = false;
    String mqttBroker = "";
    uint16_t mqttPort = 1883;
    String mqttPortalId = "venus";
    uint8_t mqttDeviceInstances = 4;

    // Device lists
    String knownMacs = "";            // persisted devices (known BMS list)
    String enabledMacs = "";          // subset of knownMacs that is actively queried
    String bmsNames = "";             // "mac|name;..." (BMS names)
    String bmsProtos = "";            // "mac|unknown;mac|jbd;mac|neey;mac|jk;mac|daly;mac|seplos;..." (BMS protocols)

    // Optional Web UI Basic Auth (empty webPassword = disabled / open)
    String webUser = "admin";
    String webPassword = "";

    // ---------- static helpers ----------

    static String normMac(String mac) {
        mac.trim();
        mac.toLowerCase();
        return mac;
    }

    static bool isValidMac(const String& mac) {
        if (mac.length() != 17) return false;
        for (int i = 0; i < 17; i++) {
            char c = mac[i];
            if (i % 3 == 2) {
                if (c != ':') return false;
            } else {
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
            }
        }
        return true;
    }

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

    static String defaultDeviceName() {
        uint8_t mac[6] = {0};
        char buf[32];
        if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
            snprintf(buf, sizeof(buf), "bms-collector-%02x%02x%02x", mac[3], mac[4], mac[5]);
        } else {
            snprintf(buf, sizeof(buf), "bms-collector");
        }
        return String(buf);
    }

    static String sanitizeDeviceName(const String& in) {
        String out;
        out.reserve(32);
        for (size_t i = 0; i < in.length() && out.length() < 32; i++) {
            char c = in[i];
            if ((uint8_t)c < 0x20 || (uint8_t)c >= 0x7F) continue;
            out += c;
        }
        out.trim();
        if (out.length() == 0) out = defaultDeviceName();
        return out;
    }

    // DNS/DHCP-safe hostname derived from the human-readable device name:
    // lowercase [a-z0-9-], max 31 chars, no leading/trailing or doubled hyphen.
    static String sanitizeHostname(const String& in) {
        String name = sanitizeDeviceName(in);
        String out;
        out.reserve(31);
        bool lastDash = true;
        for (size_t i = 0; i < name.length() && out.length() < 31; i++) {
            char c = name[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                out += c;
                lastDash = false;
            } else if (!lastDash && out.length() < 31) {
                out += '-';
                lastDash = true;
            }
        }
        while (out.length() > 0 && out.endsWith("-")) out.remove(out.length() - 1);
        if (out.length() == 0) out = "bms-collector";
        return out;
    }

    static String sanitizePortalId(const String& in) {
        String out;
        out.reserve(32);
        for (size_t i = 0; i < in.length() && out.length() < 32; i++) {
            char c = in[i];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') {
                out += c;
            }
        }
        if (out.length() == 0) out = "venus";
        return out;
    }

    static bool csvContains(const String& list, const String& mac) {
        if (mac.length() == 0) return false;
        int start = 0;
        while (start <= (int)list.length()) {
            int end = list.indexOf(',', start);
            if (end < 0) end = list.length();
            String item = list.substring(start, end);
            item.trim();
            if (item.length() > 0 && item.equalsIgnoreCase(mac)) return true;
            if (end >= (int)list.length()) break;
            start = end + 1;
        }
        return false;
    }

    static void csvAdd(String& list, const String& rawMac) {
        String mac = normMac(rawMac);
        if (mac.length() == 0 || csvContains(list, mac)) return;
        if (list.length() > 0 && !list.endsWith(",")) list += ",";
        list += mac;
    }

    static void csvRemove(String& list, const String& rawMac) {
        String mac = normMac(rawMac);
        if (mac.length() == 0) return;
        String out;
        int start = 0;
        while (start <= (int)list.length()) {
            int end = list.indexOf(',', start);
            if (end < 0) end = list.length();
            String item = list.substring(start, end);
            item.trim();
            if (item.length() > 0 && !item.equalsIgnoreCase(mac)) {
                item.toLowerCase();
                if (out.length() > 0) out += ",";
                out += item;
            }
            if (end >= (int)list.length()) break;
            start = end + 1;
        }
        list = out;
    }

    static String cleanMacList(const String& in, bool onlyValid) {
        String out;
        int start = 0;
        while (start <= (int)in.length()) {
            int end = in.indexOf(',', start);
            if (end < 0) end = in.length();
            String item = normMac(in.substring(start, end));
            if (item.length() > 0 && (!onlyValid || isValidMac(item))) {
                csvAdd(out, item);
            }
            if (end >= (int)in.length()) break;
            start = end + 1;
        }
        return out;
    }

    // ---------- load / save ----------

    void load() {
        StateLock lock;
        Preferences pref;
        pref.begin("bmscfg", true);

        wifiSsid = pref.getString("wifi_ssid", "");
        wifiPassword = pref.getString("wifi_pw", "");
        deviceName = sanitizeDeviceName(pref.getString("dev_name", ""));
        apEnabled = pref.getBool("ap_en", true);
        apSsid = pref.getString("ap_ssid", "BLEBMS");
        apPassword = pref.getString("ap_pw", "admin123");
        if (apSsid.length() == 0) apSsid = "BLEBMS";
        if (apPassword.length() < 8) apPassword = "admin123";

        queryIntervalSec = constrain((uint32_t)pref.getUShort("q_int", 30), 5UL, 600UL);
        {
            uint32_t raw = (uint32_t)pref.getUShort("s_int", 300);
            scanIntervalSec = (raw == 0) ? 0 : constrain(raw, 10UL, 3600UL);
        }

        mqttEnabled = pref.getBool("mqtt_en", false);
        mqttBroker = pref.getString("mqtt_broker", "");
        mqttBroker.trim();
        mqttPort = (uint16_t)constrain((uint32_t)pref.getUShort("mqtt_port", 1883), 1UL, 65535UL);
        mqttPortalId = sanitizePortalId(pref.getString("mqtt_pid", "venus"));
        mqttDeviceInstances = (uint8_t)constrain((uint32_t)pref.getUInt("mqtt_inst", 4), 1UL, 16UL);

        knownMacs = cleanMacList(pref.getString("known_mac", ""), true);
        enabledMacs = cleanMacList(pref.getString("enabled_mac", ""), true);
        bmsNames = pref.getString("bms_names", "");
        bmsProtos = pref.getString("bms_protos", "");

        webUser = pref.getString("web_user", "admin");
        if (webUser.length() == 0) webUser = "admin";
        webPassword = pref.getString("web_pw", "");

        pref.end();

        // Keep enabledMacs consistent: only known devices can be enabled.
        String en = cleanMacList(enabledMacs, true);
        String filtered;
        int start = 0;
        while (start <= (int)en.length()) {
            int end = en.indexOf(',', start);
            if (end < 0) end = en.length();
            String m = en.substring(start, end);
            m.trim();
            if (m.length() && csvContains(knownMacs, m)) csvAdd(filtered, m);
            if (end >= (int)en.length()) break;
            start = end + 1;
        }
        enabledMacs = filtered;
    }

    void save() {
        StateLock lock;
        Preferences pref;
        if (!pref.begin("bmscfg", false)) return;
        pref.putString("wifi_ssid", wifiSsid);
        pref.putString("wifi_pw", wifiPassword);
        pref.putString("dev_name", deviceName);
        pref.putBool("ap_en", apEnabled);
        pref.putString("ap_ssid", apSsid);
        pref.putString("ap_pw", apPassword);
        pref.putUShort("q_int", queryIntervalSec);
        pref.putUShort("s_int", scanIntervalSec);
        pref.putBool("mqtt_en", mqttEnabled);
        pref.putString("mqtt_broker", mqttBroker);
        pref.putUShort("mqtt_port", mqttPort);
        pref.putString("mqtt_pid", mqttPortalId);
        pref.putUInt("mqtt_inst", mqttDeviceInstances);
        pref.putString("known_mac", knownMacs);
        pref.putString("enabled_mac", enabledMacs);
        pref.putString("bms_names", bmsNames);
        pref.putString("bms_protos", bmsProtos);
        pref.putString("web_user", webUser);
        pref.putString("web_pw", webPassword);
        pref.end();
    }

    // ---------- device list helpers ----------

    bool hasKnownMac(const String& rawMac) const {
        StateLock lock;
        return csvContains(knownMacs, normMac(rawMac));
    }

    void addKnownMac(const String& rawMac) {
        StateLock lock;
        String mac = normMac(rawMac);
        if (!isValidMac(mac)) return;
        csvAdd(knownMacs, mac);
    }

    void removeKnownMac(const String& rawMac) {
        StateLock lock;
        csvRemove(knownMacs, rawMac);
    }

    bool isEnabled(const String& rawMac) const {
        StateLock lock;
        return csvContains(enabledMacs, normMac(rawMac));
    }

    void setEnabled(const String& rawMac, bool en) {
        StateLock lock;
        String mac = normMac(rawMac);
        if (en) csvAdd(enabledMacs, mac);
        else csvRemove(enabledMacs, mac);
    }

    // ---------- name helpers ("mac|name;...") ----------

    String getName(const String& rawMac) const {
        StateLock lock;
        String mac = normMac(rawMac);
        if (mac.length() == 0) return "";
        int start = 0;
        while (start <= (int)bmsNames.length()) {
            int end = bmsNames.indexOf(';', start);
            if (end < 0) end = bmsNames.length();
            String entry = bmsNames.substring(start, end);
            int sep = entry.indexOf('|');
            if (sep > 0) {
                String entryMac = entry.substring(0, sep);
                entryMac.trim();
                if (entryMac.equalsIgnoreCase(mac)) {
                    String n = entry.substring(sep + 1);
                    n.trim();
                    return n;
                }
            }
            if (end >= (int)bmsNames.length()) break;
            start = end + 1;
        }
        return "";
    }

    void setName(const String& rawMac, const String& rawName) {
        StateLock lock;
        String mac = normMac(rawMac);
        if (!isValidMac(mac)) return;
        String name = sanitizeName(rawName);
        if (name.length() == 0) return;

        String out;
        bool replaced = false;
        int start = 0;
        while (start <= (int)bmsNames.length()) {
            int end = bmsNames.indexOf(';', start);
            if (end < 0) end = bmsNames.length();
            String entry = bmsNames.substring(start, end);
            int sep = entry.indexOf('|');
            if (sep > 0) {
                String entryMac = entry.substring(0, sep);
                entryMac.trim();
                if (entryMac.equalsIgnoreCase(mac)) {
                    if (out.length() > 0) out += ";";
                    out += mac + "|" + name;
                    replaced = true;
                } else {
                    if (out.length() > 0) out += ";";
                    out += entry;
                }
            }
            if (end >= (int)bmsNames.length()) break;
            start = end + 1;
        }
        if (!replaced) {
            if (out.length() > 0) out += ";";
            out += mac + "|" + name;
        }
        bmsNames = out;
    }

    void removeName(const String& rawMac) {
        StateLock lock;
        String mac = normMac(rawMac);
        String out;
        int start = 0;
        while (start <= (int)bmsNames.length()) {
            int end = bmsNames.indexOf(';', start);
            if (end < 0) end = bmsNames.length();
            String entry = bmsNames.substring(start, end);
            int sep = entry.indexOf('|');
            bool keep = true;
            if (sep > 0) {
                String entryMac = entry.substring(0, sep);
                entryMac.trim();
                if (entryMac.equalsIgnoreCase(mac)) keep = false;
            }
            if (keep && entry.length() > 0) {
                if (out.length() > 0) out += ";";
                out += entry;
            }
            if (end >= (int)bmsNames.length()) break;
            start = end + 1;
        }
        bmsNames = out;
    }

    // ---------- protocol helpers ("mac|proto;...") ----------

    static String sanitizeProtocol(const String& in) {
        String p = in;
        p.trim();
        p.toLowerCase();
        if (p == "neey") return "neey";
        if (p == "jbd") return "jbd";
        if (p == "jk") return "jk";
        if (p == "daly") return "daly";
        if (p == "seplos") return "seplos";
        if (p == "seplos_v2") return "seplos_v2";
        if (p == "pace") return "pace";
        if (p == "unknown") return "unknown";
        return "";
    }

    String getProtocol(const String& rawMac) const {
        StateLock lock;
        String mac = normMac(rawMac);
        if (mac.length() == 0) return "";
        int start = 0;
        while (start <= (int)bmsProtos.length()) {
            int end = bmsProtos.indexOf(';', start);
            if (end < 0) end = bmsProtos.length();
            String entry = bmsProtos.substring(start, end);
            int sep = entry.indexOf('|');
            if (sep > 0) {
                String entryMac = entry.substring(0, sep);
                entryMac.trim();
                if (entryMac.equalsIgnoreCase(mac)) {
                    String proto = entry.substring(sep + 1);
                    proto.trim();
                    return sanitizeProtocol(proto);
                }
            }
            if (end >= (int)bmsProtos.length()) break;
            start = end + 1;
        }
        return "";
    }

    void setProtocol(const String& rawMac, const String& rawProto) {
        StateLock lock;
        String mac = normMac(rawMac);
        if (!isValidMac(mac)) return;
        String proto = sanitizeProtocol(rawProto);
        if (proto.length() == 0) return;

        String out;
        bool replaced = false;
        int start = 0;
        while (start <= (int)bmsProtos.length()) {
            int end = bmsProtos.indexOf(';', start);
            if (end < 0) end = bmsProtos.length();
            String entry = bmsProtos.substring(start, end);
            int sep = entry.indexOf('|');
            if (sep > 0) {
                String entryMac = entry.substring(0, sep);
                entryMac.trim();
                if (entryMac.equalsIgnoreCase(mac)) {
                    if (out.length() > 0) out += ";";
                    out += mac + "|" + proto;
                    replaced = true;
                } else {
                    if (out.length() > 0) out += ";";
                    out += entry;
                }
            }
            if (end >= (int)bmsProtos.length()) break;
            start = end + 1;
        }
        if (!replaced) {
            if (out.length() > 0) out += ";";
            out += mac + "|" + proto;
        }
        bmsProtos = out;
    }

    void removeProtocol(const String& rawMac) {
        StateLock lock;
        String mac = normMac(rawMac);
        String out;
        int start = 0;
        while (start <= (int)bmsProtos.length()) {
            int end = bmsProtos.indexOf(';', start);
            if (end < 0) end = bmsProtos.length();
            String entry = bmsProtos.substring(start, end);
            int sep = entry.indexOf('|');
            bool keep = true;
            if (sep > 0) {
                String entryMac = entry.substring(0, sep);
                entryMac.trim();
                if (entryMac.equalsIgnoreCase(mac)) keep = false;
            }
            if (keep && entry.length() > 0) {
                if (out.length() > 0) out += ";";
                out += entry;
            }
            if (end >= (int)bmsProtos.length()) break;
            start = end + 1;
        }
        bmsProtos = out;
    }
};

extern Config cfg;
