#pragma once
#include <WebServer.h>
#include <ArduinoJson.h>
#include <Arduino.h>
#include <vector>
#include "../Version.h"
#include "../core/Collector.h"
#include "../wifi/WifiManager.h"
#include "../config/Config.h"
#include "../core/BmsLog.h"
#include "../core/Log.h"
#include "../core/Mutex.h"
#include "../mqtt/MqttPublisher.h"
#include "webui.h"

// Defined in main.ino
String millisToTimeStr(uint32_t ms);

/**
 * HTTP Web Server + JSON REST API.
 * Serves: / (HTML UI), /log (HTML log), /api/* (JSON endpoints).
 *
 * The registry is accessed via snapshots; config writes are clamped and
 * validated. Optional HTTP Basic Auth is active when cfg.webPassword is set.
 */
class BmsWebServer {
public:
    void begin(Collector* col, WifiManager* wif, MqttPublisher* mq = nullptr) {
        collector = col;
        wifi = wif;
        mqttPub = mq;

        server.on("/", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            server.send_P(200, "text/html", webUiHtml);
        });

        // --- API: Status ---
        server.on("/api/status", HTTP_GET, [this]() {
            if (!checkAuth()) return;

            DynamicJsonDocument doc(5120);
            doc["version"] = BMS_COLLECTOR_VERSION;
            doc["state"] = collector->getStateName();
            doc["lastScan"] = millisToTimeStr(collector->getLastScanMs());

            std::vector<Device> devs = collector->getRegistry().snapshot();
            String curMac = collector->getCurrentMac();
            Collector::State curState = collector->getState();

            JsonArray arr = doc.createNestedArray("devices");
            for (const Device& d : devs) {
                JsonObject o = arr.createNestedObject();
                o["mac"] = d.mac;
                o["name"] = d.name;
                o["protocol"] = d.protocol;
                o["enabled"] = d.enabled;
                o["online"] = d.online;
                o["reachable"] = d.online;  // backward compatible alias
                o["known"] = d.known;
                o["queryOk"] = d.queryOk;
                o["valid"] = d.data.valid;
                o["lastQuery"] = millisToTimeStr(d.lastQueryMs);
                if (d.scanDiag) o["rssi"] = d.rssi;
                o["querying"] = (d.mac == curMac &&
                                 (curState == Collector::ST_QUERYING ||
                                  curState == Collector::ST_CONNECTING));
            }

            String apSsid;
            String deviceName;
            {
                StateLock lock;
                apSsid = cfg.apSsid;
                deviceName = cfg.deviceName;
            }
            doc["deviceName"] = deviceName;
            doc["hostname"] = Config::sanitizeHostname(deviceName);
            bool sta = wifi->isStaConnected();
            JsonObject w = doc.createNestedObject("wifi");
            w["mode"] = sta ? "sta" : "ap";
            w["ssid"] = sta ? WiFi.SSID() : apSsid;
            w["ip"] = wifi->getIp();
            w["connecting"] = wifi->isStaAttemptActive() || wifi->isConnectPending();
            w["error"] = wifi->getLastConnectError();

            if (mqttPub) {
                JsonObject m = doc.createNestedObject("mqtt");
                m["enabled"] = mqttPub->isEnabled();
                m["connected"] = mqttPub->isConnected();
                m["broker"] = mqttPub->getBroker();
                m["port"] = mqttPub->getPort();
                m["portalId"] = mqttPub->getPortalId();
                m["error"] = mqttPub->getLastError();
                m["published"] = mqttPub->getPublishCount();
            }

            String out;
            serializeJson(doc, out);
            server.send(200, "application/json", out);
        });

        // --- API: All BMS data ---
        // Stream one JSON object per device instead of building one huge
        // DynamicJsonDocument (malloc can fail with 16 devices + diagnostics).
        server.on("/api/bms", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            std::vector<Device> devs = collector->getRegistry().snapshot();
            server.setContentLength(CONTENT_LENGTH_UNKNOWN);
            server.send(200, "application/json", "");
            server.sendContent("[");
            for (size_t i = 0; i < devs.size(); i++) {
                DynamicJsonDocument doc(2048);
                JsonObject o = doc.to<JsonObject>();
                fillBmsJson(o, devs[i].data);
                fillDiagJson(o, devs[i]);
                String item;
                serializeJson(doc, item);
                if (i > 0) server.sendContent(",");
                server.sendContent(item);
            }
            server.sendContent("]");
            server.sendContent("");
        });

        // --- API: Single BMS by MAC ---
        server.on("/api/bms/:id", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            String mac = Config::normMac(server.arg("id"));
            Device d;
            if (collector->getRegistry().find(mac, d)) {
                DynamicJsonDocument doc(2600);
                JsonObject o = doc.to<JsonObject>();
                fillBmsJson(o, d.data);
                fillDiagJson(o, d);
                String out;
                serializeJson(doc, out);
                server.send(200, "application/json", out);
                return;
            }
            server.send(404, "text/plain", "BMS not found");
        });

        // --- API: Config (GET) ---
        server.on("/api/config", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            DynamicJsonDocument doc(1536);
            {
                StateLock lock;
                doc["deviceName"] = cfg.deviceName;
                doc["hostname"] = Config::sanitizeHostname(cfg.deviceName);
                doc["queryIntervalSec"] = cfg.queryIntervalSec;
                doc["scanIntervalSec"] = cfg.scanIntervalSec;
                doc["wifiSsid"] = cfg.wifiSsid;
                doc["wifiPasswordSet"] = cfg.wifiPassword.length() > 0;
                doc["mqttEnabled"] = cfg.mqttEnabled;
                doc["mqttBroker"] = cfg.mqttBroker;
                doc["mqttPort"] = cfg.mqttPort;
                doc["mqttPortalId"] = cfg.mqttPortalId;
                doc["webUser"] = cfg.webUser;
                doc["webAuthEnabled"] = cfg.webPassword.length() > 0;
            }
            String out;
            serializeJson(doc, out);
            server.send(200, "application/json", out);
        });

        // --- API: Config (POST) ---
        server.on("/api/config", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            bool nameChanged = false;
            {
            StateLock lock;
            if (server.hasArg("deviceName")) {
                String n = Config::sanitizeDeviceName(server.arg("deviceName"));
                if (n != cfg.deviceName) {
                    cfg.deviceName = n;
                    nameChanged = true;
                }
            }
            if (server.hasArg("queryIntervalSec")) {
                long v = server.arg("queryIntervalSec").toInt();
                cfg.queryIntervalSec = (uint32_t)constrain(v, 5L, 600L);
            }
            if (server.hasArg("scanIntervalSec")) {
                long v = server.arg("scanIntervalSec").toInt();
                cfg.scanIntervalSec = (v == 0) ? 0 : (uint32_t)constrain(v, 10L, 3600L);
            }
            if (server.hasArg("mqttEnabled"))
                cfg.mqttEnabled = (server.arg("mqttEnabled") == "true");
            if (server.hasArg("mqttBroker")) {
                String b = server.arg("mqttBroker");
                b.trim();
                if (b.length() > 64) b = b.substring(0, 64);
                cfg.mqttBroker = b;
            }
            if (server.hasArg("mqttPort")) {
                long v = server.arg("mqttPort").toInt();
                cfg.mqttPort = (uint16_t)constrain(v, 1L, 65535L);
            }
            if (server.hasArg("mqttPortalId")) {
                cfg.mqttPortalId = Config::sanitizePortalId(server.arg("mqttPortalId"));
            }
            if (server.hasArg("webUser")) {
                String u = server.arg("webUser");
                u.trim();
                if (u.length() > 0) cfg.webUser = u;
            }
            if (server.hasArg("webPassword")) {
                String p = server.arg("webPassword");
                if (p.length() > 0) cfg.webPassword = p;
            }
            if (server.hasArg("webPasswordClear") &&
                server.arg("webPasswordClear") == "true") {
                cfg.webPassword = "";
            }
            cfg.save();
            }
            if (nameChanged) wifi->applyDeviceName();
            server.send(200, "text/plain", "OK");
        });

        // --- API: WiFi scan (async, returns cached results + scanning flag) ---
        server.on("/api/wifi/scan", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            wifi->startWifiScan();
            WifiManager::WifiResult results[WifiManager::kScanCacheMax];
            int n = wifi->getScanResults(results, WifiManager::kScanCacheMax);
            DynamicJsonDocument doc(3072);
            doc["scanning"] = wifi->isWifiScanRunning();
            JsonArray arr = doc.createNestedArray("networks");
            for (int i = 0; i < n; i++) {
                JsonObject o = arr.createNestedObject();
                o["ssid"] = results[i].ssid;
                o["rssi"] = results[i].rssi;
            }
            String out;
            serializeJson(doc, out);
            server.send(200, "application/json", out);
        });

        // --- API: WiFi connect (async, credentials persisted on success) ---
        server.on("/api/wifi/connect", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            String ssid = server.arg("ssid");
            String pass = server.arg("password");
            ssid.trim();
            if (ssid.length() == 0) {
                server.send(400, "text/plain", "Need ssid");
                return;
            }
            if (!wifi->requestConnect(ssid, pass)) {
                server.send(400, "text/plain", "Invalid SSID/password");
                return;
            }
            server.send(202, "text/plain", "connecting");
        });

        // --- API: Force scan ---
        server.on("/api/scan", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            collector->forceScan();
            server.send(200, "text/plain", "Scan started");
        });

        // --- API: Known MACs (GET) ---
        server.on("/api/macs", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            std::vector<Device> devs = collector->getRegistry().snapshot();
            DynamicJsonDocument doc(devs.size() * 160 + 512);
            JsonArray arr = doc.createNestedArray("macs");
            for (const Device& d : devs) {
                JsonObject o = arr.createNestedObject();
                o["mac"] = d.mac;
                o["name"] = d.name;
                o["enabled"] = d.enabled;
                o["online"] = d.online;
                o["reachable"] = d.online;
                o["known"] = d.known;
            }
            String out;
            serializeJson(doc, out);
            server.send(200, "application/json", out);
        });

        // --- API: Add MAC (POST) ---
        server.on("/api/macs/add", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            String mac = Config::normMac(server.arg("mac"));
            if (!Config::isValidMac(mac)) {
                server.send(400, "text/plain", "Invalid MAC (need aa:bb:cc:dd:ee:ff)");
                return;
            }
            String name = cfg.getName(mac);
            String proto = cfg.getProtocol(mac);
            if (proto.length() == 0) proto = "unknown";
            if (!collector->getRegistry().ensureDevice(mac, name, true, proto)) {
                server.send(409, "text/plain", "Registry full");
                return;
            }
            cfg.addKnownMac(mac);
            cfg.setEnabled(mac, true);
            if (name.length() > 0) cfg.setName(mac, name);
            cfg.setProtocol(mac, proto);
            cfg.save();
            LOGF("[BMS] >>> MAC added: %s\n", mac.c_str());
            server.send(200, "text/plain", "OK");
        });

        // --- API: Remove MAC (POST) ---
        server.on("/api/macs/remove", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            String mac = Config::normMac(server.arg("mac"));
            if (!Config::isValidMac(mac)) {
                server.send(400, "text/plain", "Invalid MAC");
                return;
            }
            cfg.removeKnownMac(mac);
            cfg.setEnabled(mac, false);
            cfg.removeName(mac);
            cfg.removeProtocol(mac);
            cfg.save();
            collector->getRegistry().remove(mac);
            LOGF("[BMS] >>> MAC removed: %s\n", mac.c_str());
            server.send(200, "text/plain", "OK");
        });

        // --- API: Remove all unused (unchecked) devices (POST) ---
        server.on("/api/macs/remove-unused", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            std::vector<Device> devs = collector->getRegistry().snapshot();
            int removed = 0;
            for (const Device& d : devs) {
                if (d.enabled) continue;
                cfg.removeKnownMac(d.mac);
                cfg.setEnabled(d.mac, false);
                cfg.removeName(d.mac);
                cfg.removeProtocol(d.mac);
                if (collector->getRegistry().remove(d.mac)) removed++;
            }
            cfg.save();
            LOGF("[BMS] >>> Removed %d unused devices\n", removed);
            server.send(200, "text/plain", String(removed));
        });

        // --- API: Toggle MAC enabled (POST) ---
        server.on("/api/macs/toggle", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            String mac = Config::normMac(server.arg("mac"));
            if (!Config::isValidMac(mac)) {
                server.send(400, "text/plain", "Invalid MAC");
                return;
            }
            Device d;
            if (!collector->getRegistry().find(mac, d)) {
                server.send(404, "text/plain", "MAC not found");
                return;
            }
            bool nowEnabled = !d.enabled;
            collector->getRegistry().setEnabled(mac, nowEnabled);
            if (nowEnabled) {
                // Persist checked BMS so it is queried directly after reboot.
                cfg.addKnownMac(mac);
                cfg.setEnabled(mac, true);
                if (d.name.length() > 0) cfg.setName(mac, d.name);
                String proto = d.protocol;
                if (proto.length() == 0) proto = "unknown";
                cfg.setProtocol(mac, proto);
            } else {
                cfg.setEnabled(mac, false);
            }
            cfg.save();
            LOGF("[BMS] >>> MAC %s: %s\n", mac.c_str(), nowEnabled ? "enabled" : "disabled");
            server.send(200, "text/plain", nowEnabled ? "enabled" : "disabled");
        });

        // --- Log page (HTML, chunked) ---
        server.on("/log", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            server.setContentLength(CONTENT_LENGTH_UNKNOWN);
            server.send(200, "text/html", "");
            server.sendContent("<!DOCTYPE html><html><head><meta charset='utf-8'>");
            server.sendContent("<title>Log</title><style>");
            server.sendContent("body{background:#101418;color:#e8eef4;font-family:ui-monospace,monospace;padding:16px;font-size:13px}");
            server.sendContent("a{color:#3b82f6}");
            server.sendContent("pre{background:#1a2129;padding:12px;border-radius:8px;overflow-x:auto;white-space:pre-wrap;max-height:80vh;overflow-y:auto}");
            server.sendContent("</style></head><body>");
            server.sendContent("<p><a href='/'>← Back</a> &nbsp; | &nbsp; Lines: ");
            server.sendContent(String(bmsLog.getCount()) + " / " + String(BMS_LOG_LINES) + "</p><pre>");

            int n = bmsLog.getCount();
            String batch;
            batch.reserve(2048);
            for (int i = 0; i < n; i++) {
                String line;
                if (!bmsLog.getLine(i, line)) continue;
                appendHtmlEscaped(batch, line);
                batch += '\n';
                if (batch.length() >= 1500) {
                    server.sendContent(batch);
                    batch = "";
                }
            }
            if (batch.length()) server.sendContent(batch);
            server.sendContent("</pre></body></html>");
            server.sendContent("");
        });

        // --- API: Log (JSON, chunked) ---
        server.on("/api/log", HTTP_GET, [this]() {
            if (!checkAuth()) return;
            server.setContentLength(CONTENT_LENGTH_UNKNOWN);
            server.send(200, "application/json", "");
            int n = bmsLog.getCount();
            server.sendContent("{\"count\":" + String(n) + ",\"lines\":[");
            String batch;
            batch.reserve(2048);
            for (int i = 0; i < n; i++) {
                String line;
                if (!bmsLog.getLine(i, line)) continue;
                if (i > 0) batch += ',';
                appendJsonString(batch, line);
                if (batch.length() >= 1500) {
                    server.sendContent(batch);
                    batch = "";
                }
            }
            if (batch.length()) server.sendContent(batch);
            server.sendContent("]}");
            server.sendContent("");
        });

        // --- API: Log clear ---
        server.on("/api/log/clear", HTTP_POST, [this]() {
            if (!checkAuth()) return;
            bmsLog.clear();
            server.send(200, "text/plain", "OK");
        });

        server.begin();
        LOGLN("[Web] HTTP server started");
    }

    void handleClient() {
        server.handleClient();
    }

private:
    bool checkAuth() {
        String user, pw;
        {
            StateLock lock;
            user = cfg.webUser;
            pw = cfg.webPassword;
        }
        if (pw.length() == 0) return true;
        if (server.authenticate(user.c_str(), pw.c_str())) return true;
        server.requestAuthentication(BASIC_AUTH, "BMS Collector");
        return false;
    }

    static void appendHtmlEscaped(String& out, const String& s) {
        for (int i = 0; i < (int)s.length(); i++) {
            char c = s[i];
            switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += "&quot;"; break;
                case '\'': out += "&#39;"; break;
                default: out += c; break;
            }
        }
    }

    static void appendJsonString(String& out, const String& s) {
        out += '"';
        for (int i = 0; i < (int)s.length(); i++) {
            unsigned char c = (unsigned char)s[i];
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out += buf;
                    } else {
                        out += (char)c;
                    }
                    break;
            }
        }
        out += '"';
    }

    static String bytesToHex(const uint8_t* p, uint8_t n) {
        static const char hexChars[] = "0123456789abcdef";
        String out;
        out.reserve((size_t)n * 2);
        for (uint8_t i = 0; i < n; i++) {
            out += hexChars[p[i] >> 4];
            out += hexChars[p[i] & 0x0F];
        }
        return out;
    }

    void fillDiagJson(JsonObject o, const Device& d) {
        if (!d.scanDiag) return;
        o["rssi"] = d.rssi;
        o["addrType"] = (d.addrType == 0) ? "public" : "random";
        if (d.advLen > 0) o["adv"] = bytesToHex(d.adv, d.advLen);
    }

    void fillBmsJson(JsonObject o, const BmsData& d) {
        o["mac"] = d.address;
        o["name"] = d.name;
        o["protocol"] = d.protocolId;
        o["lastUpdate"] = millisToTimeStr(d.lastUpdateMs);
        o["ageSec"] = d.lastUpdateMs ? (int)((millis() - d.lastUpdateMs) / 1000) : -1;
        o["valid"] = d.valid;
        int nCells = d.numCells;
        if (nCells < 0) nCells = 0;
        if (nCells > BMS_MAX_CELLS) nCells = BMS_MAX_CELLS;

        o["voltage"] = roundf(d.voltage * 100.0f) / 100.0f;
        o["current"] = roundf(d.current * 100.0f) / 100.0f;
        o["soc"] = d.soc;
        o["capacityRemaining"] = roundf(d.capacityRemaining * 10.0f) / 10.0f;
        o["designCapacity"] = roundf(d.designCapacity * 10.0f) / 10.0f;
        o["cycleCount"] = d.cycleCount;
        o["temperature"] = roundf(d.temperature * 10.0f) / 10.0f;
        o["temperature2"] = roundf(d.temperature2 * 10.0f) / 10.0f;
        o["avgCellVoltage"] = roundf(d.avgCellVoltage * 10000.0f) / 10000.0f;
        o["deltaCellVoltage"] = roundf(d.deltaCellVoltage * 10000.0f) / 10000.0f;
        o["balancingCurrent"] = roundf(d.balancingCurrent * 1000.0f) / 1000.0f;
        o["balancingActive"] = d.balancingActive;
        o["operationStatus"] = d.operationStatus;
        o["numCells"] = nCells;

        JsonArray cells = o.createNestedArray("cellVoltages");
        for (int i = 0; i < nCells; i++)
            cells.add(roundf(d.cellVoltages[i] * 1000.0f) / 1000.0f);

        JsonArray res = o.createNestedArray("cellResistances");
        for (int i = 0; i < nCells; i++)
            res.add(roundf(d.cellResistances[i] * 10000.0f) / 10000.0f);

        JsonArray bal = o.createNestedArray("balancing");
        for (int i = 0; i < nCells; i++)
            bal.add(d.balancing[i]);

        JsonObject prot = o.createNestedObject("protection");
        prot["cellOV"] = d.protection.cellOverVoltage;
        prot["cellUV"] = d.protection.cellUnderVoltage;
        prot["packOV"] = d.protection.packOverVoltage;
        prot["packUV"] = d.protection.packUnderVoltage;
        prot["chgOverTemp"] = d.protection.chargeOverTemp;
        prot["chgUnderTemp"] = d.protection.chargeUnderTemp;
        prot["dsgOverTemp"] = d.protection.dischargeOverTemp;
        prot["dsgUnderTemp"] = d.protection.dischargeUnderTemp;
        prot["chgOverCur"] = d.protection.chargeOverCurrent;
        prot["dsgOverCur"] = d.protection.dischargeOverCurrent;
        prot["shortCircuit"] = d.protection.shortCircuit;
        prot["afeError"] = d.protection.afeError;
        prot["softwareLock"] = d.protection.softwareLock;
        prot["lineResistance"] = d.protection.lineResistance;
        prot["overTemperature"] = d.protection.overTemperature;
        prot["chargingFault"] = d.protection.chargingFault;
        prot["dischargingFault"] = d.protection.dischargingFault;
        prot["cellDetectionFailed"] = d.protection.cellDetectionFailed;
        prot["polarityError"] = d.protection.polarityError;
        prot["commError"] = d.protection.commError;

        JsonObject mos = o.createNestedObject("mosfet");
        mos["charge"] = d.chargeFet;
        mos["discharge"] = d.dischargeFet;
    }

    WebServer server;
    Collector* collector = nullptr;
    WifiManager* wifi = nullptr;
    MqttPublisher* mqttPub = nullptr;
};
