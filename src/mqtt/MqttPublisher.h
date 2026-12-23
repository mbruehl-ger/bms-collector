#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <PubSubClient.h>
#include <time.h>
#include "../core/BmsLog.h"
#include "../core/Log.h"
#include "../config/Config.h"
#include "../core/Mutex.h"
#include "../core/Collector.h"
#include "../wifi/WifiManager.h"
#include "MqttFormat.h"

/**
 * M4 — MQTT publisher in Victron D-Bus / VRM topic format.
 *
 * Topics per battery (instance = registry index), following the official
 * Venus OS D-Bus battery profile and the dbus-flashmq MQTT topic layout:
 *   N/<portal_id>/battery/<instance>/Soc
 *   N/<portal_id>/battery/<instance>/Dc/0/Voltage
 *   N/<portal_id>/battery/<instance>/Dc/0/Current
 *   N/<portal_id>/battery/<instance>/Dc/0/Power
 *   N/<portal_id>/battery/<instance>/Dc/0/Temperature
 *   N/<portal_id>/battery/<instance>/ConsumedAmphours
 *   N/<portal_id>/battery/<instance>/System/NrOfCellsPerBattery
 *   N/<portal_id>/battery/<instance>/System/MinCellVoltage
 *   N/<portal_id>/battery/<instance>/System/MaxCellVoltage
 *   N/<portal_id>/battery/<instance>/System/MinVoltageCellId
 *   N/<portal_id>/battery/<instance>/System/MaxVoltageCellId
 *   N/<portal_id>/battery/<instance>/Voltages/Sum
 *   N/<portal_id>/battery/<instance>/Voltages/Diff
 *   N/<portal_id>/battery/<instance>/Voltages/Cell1..N
 *   N/<portal_id>/battery/<instance>/Balances/Cell1..N
 *
 * Payload: {"value": ...} (QoS 0, not retained).
 * Publishing happens whenever a device completes a new query cycle.
 * Neey balancers are skipped as Victron battery instances: they provide no
 * SOC/current and would otherwise show up as empty 0% batteries.
 */
class MqttPublisher {
public:
    MqttPublisher() : client(netClient) {}

    void begin(Collector* col, WifiManager* wif) {
        collector = col;
        wifi = wif;

        // Keep blocking bounded: main loop also serves Web UI and WiFi.
        netClient.setTimeout(2);       // TCP connect timeout (seconds)
        client.setKeepAlive(15);
        client.setSocketTimeout(2);
        client.setBufferSize(512);

        for (int i = 0; i < kMaxTrackers; i++) resetTracker(i);

        CfgSnap c = readCfg();
        activeBroker = c.broker;
        activePort = c.port;
        activePortal = c.portal;
        if (activeBroker.length() > 0) {
            client.setServer(activeBroker.c_str(), activePort);
        }
        clientId = makeClientId();
        enabledCached = false;
        reconnectDelayMs = 5000;
        lastConnectAttemptMs = 0;
        lastPollMs = 0;
        forcePublish = false;
        lastError = "";
        publishCount = 0;
        lastPublishFailLogMs = 0;

        if (!c.enabled) {
            LOGLN("[MQTT] Disabled");
        } else {
            LOGF("[MQTT] Enabled: %s:%u portal=%s (client %s)\n",
                 activeBroker.c_str(), (unsigned)activePort,
                 activePortal.c_str(), clientId.c_str());
        }
        enabledCached = c.enabled;
    }

    void loop() {
        if (!collector) return;
        uint32_t now = millis();
        CfgSnap c = readCfg();

        if (!c.enabled) {
            if (enabledCached) {
                LOGLN("[MQTT] Disabled");
                if (client.connected()) client.disconnect();
                resetTrackers();
            } else if (client.connected()) {
                // Defensive: config could have been disabled externally.
                client.disconnect();
                resetTrackers();
            }
            enabledCached = false;
            lastError = "";
            return;
        }

        if (!enabledCached) {
            enabledCached = true;
            LOGF("[MQTT] Enabled: %s:%u portal=%s (client %s)\n",
                 c.broker.c_str(), (unsigned)c.port, c.portal.c_str(),
                 clientId.c_str());
            lastConnectAttemptMs = 0;
            reconnectDelayMs = 5000;
            lastError = "";
        }

        // React to config changes (broker/port/portal) without reboot.
        if (c.broker != activeBroker || c.port != activePort ||
            c.portal != activePortal) {
            LOGF("[MQTT] Config changed -> reconnect (%s:%u, portal=%s)\n",
                 c.broker.c_str(), (unsigned)c.port, c.portal.c_str());
            if (client.connected()) client.disconnect();
            activeBroker = c.broker;
            activePort = c.port;
            activePortal = c.portal;
            if (activeBroker.length() > 0) {
                client.setServer(activeBroker.c_str(), activePort);
            }
            resetTrackers();
            lastConnectAttemptMs = 0;
            reconnectDelayMs = 5000;
            lastError = "";
            forcePublish = false;
        }

        if (activeBroker.length() == 0) {
            if (lastError != "broker not set") {
                lastError = "broker not set";
                LOGLN("[MQTT] Broker is empty — not connecting");
            }
            if (client.connected()) client.disconnect();
            return;
        }

        if (!wifi || !wifi->isStaConnected()) {
            if (client.connected()) {
                client.disconnect();
                connectedCached = false;
                LOGLN("[MQTT] WiFi STA lost — disconnected");
            }
            connectedCached = false;
            lastConnectAttemptMs = 0;
            if (lastError != "waiting for WiFi") lastError = "waiting for WiFi";
            return;
        }

        if (client.connected()) {
            if (!connectedCached) {
                connectedCached = true;
                LOGF("[MQTT] Connected to %s:%u (client %s)\n",
                     activeBroker.c_str(), (unsigned)activePort, clientId.c_str());
                lastError = "";
                forcePublish = true;
                lastPollMs = 0;
            }
            client.loop();
            if (!client.connected()) {
                LOGLN("[MQTT] Disconnected");
                connectedCached = false;
                return;
            }
            // Poll registry for fresh query cycles (at most every 500 ms).
            if ((lastPollMs == 0) || ((now - lastPollMs) >= 500)) {
                lastPollMs = now;
                pollPublish(now);
            }
            return;
        }

        connectedCached = false;
        if (lastConnectAttemptMs != 0 &&
            (now - lastConnectAttemptMs) < reconnectDelayMs) {
            return;
        }
        lastConnectAttemptMs = now;
        LOGF("[MQTT] Connecting to %s:%u ...\n",
             activeBroker.c_str(), (unsigned)activePort);
        if (client.connect(clientId.c_str())) {
            LOGF("[MQTT] Connected to %s:%u (client %s)\n",
                 activeBroker.c_str(), (unsigned)activePort, clientId.c_str());
            connectedCached = true;
            lastError = "";
            reconnectDelayMs = 5000;
            forcePublish = true;
            lastPollMs = 0;
        } else {
            int rc = client.state();
            reconnectDelayMs = (reconnectDelayMs >= 60000UL)
                                   ? 60000UL
                                   : (reconnectDelayMs * 2UL);
            if (reconnectDelayMs > 60000UL) reconnectDelayMs = 60000UL;
            lastError = String("connect failed (rc=") + String(rc) + ")";
            LOGF("[MQTT] Connect failed (rc=%d), retry in %lus\n",
                 rc, (unsigned long)(reconnectDelayMs / 1000UL));
        }
    }

    // --- status getters (called from main/Web task) ---
    bool isEnabled() const { return enabledCached; }
    bool isConnected() { return client.connected(); }
    String getBroker() const { return activeBroker; }
    uint16_t getPort() const { return activePort; }
    String getPortalId() const { return activePortal; }
    String getLastError() const { return lastError; }
    uint32_t getPublishCount() const { return publishCount; }

private:
    static const int kMaxTrackers = BMS_MAX_DEVICES;

    struct CfgSnap {
        bool enabled = false;
        String broker;
        uint16_t port = 1883;
        String portal;
    };

    struct Tracker {
        bool valid = false;
        String mac;
        uint32_t lastUpdateMs = 0;
        uint32_t lastUpdateEpoch = 0;
    };

    CfgSnap readCfg() {
        CfgSnap c;
        StateLock lock;
        c.enabled = cfg.mqttEnabled;
        c.broker = cfg.mqttBroker;
        c.port = cfg.mqttPort;
        c.portal = cfg.mqttPortalId.length() ? cfg.mqttPortalId : String("venus");
        return c;
    }

    String makeClientId() {
        uint64_t mac = ESP.getEfuseMac();
        char buf[40];
        snprintf(buf, sizeof(buf), "bms-collector-%06llX",
                 (unsigned long long)(mac & 0xFFFFFFULL));
        return String(buf);
    }

    static bool isPublishable(const Device& d) {
        if (!d.enabled || !d.data.valid) return false;
        String proto = d.data.protocolId.length() ? d.data.protocolId : d.protocol;
        proto.toLowerCase();
        // Neey/EnerKey is a balancer without SOC/current/capacity.
        if (proto == "neey") return false;
        return true;
    }

    void resetTracker(int i) {
        trackers[i].valid = false;
        trackers[i].mac = "";
        trackers[i].lastUpdateMs = 0;
        trackers[i].lastUpdateEpoch = 0;
    }

    void resetTrackers() {
        for (int i = 0; i < kMaxTrackers; i++) resetTracker(i);
        forcePublish = false;
    }

    bool publishFloat(const char* base, const char* suffix, float value, int decimals) {
        char topic[128];
        char payload[48];
        snprintf(topic, sizeof(topic), "%s/%s", base, suffix);
        MqttFormat::formatFloat(payload, sizeof(payload), value, decimals);
        return client.publish(topic, payload);
    }

    bool publishUnsigned(const char* base, const char* suffix, uint32_t value) {
        char topic[128];
        char payload[48];
        snprintf(topic, sizeof(topic), "%s/%s", base, suffix);
        MqttFormat::formatUnsigned(payload, sizeof(payload), value);
        return client.publish(topic, payload);
    }

    bool publishCellId(const char* base, const char* suffix, int cellIndex) {
        char topic[128];
        char payload[48];
        snprintf(topic, sizeof(topic), "%s/%s", base, suffix);
        MqttFormat::formatCellId(payload, sizeof(payload), cellIndex);
        return client.publish(topic, payload);
    }

    bool publishDevice(int instance, const Device& dev) {
        const BmsData& d = dev.data;
        char base[96];
        MqttFormat::baseTopic(base, sizeof(base), activePortal.c_str(), instance);

        int cells = d.numCells;
        if (cells <= 0 || cells > BMS_MAX_CELLS) cells = BMS_MAX_CELLS;
        float vmin = MqttFormat::cellMin(d.cellVoltages, cells);
        float vmax = MqttFormat::cellMax(d.cellVoltages, cells);
        int minIdx = MqttFormat::cellMinIndex(d.cellVoltages, cells);
        int maxIdx = MqttFormat::cellMaxIndex(d.cellVoltages, cells);
        float vsum = MqttFormat::cellSum(d.cellVoltages, cells);
        float vdiff = vmax - vmin;
        if (vdiff < 0.0f) vdiff = 0.0f;
        float power = d.voltage * d.current;
        float consumed = d.designCapacity - d.capacityRemaining;
        if (consumed < 0.0f) consumed = 0.0f;

        // Official Venus OS battery D-Bus paths.
        if (!publishFloat(base, "Soc", (float)d.soc, 1)) return false;
        if (!publishFloat(base, "Dc/0/Voltage", d.voltage, 2)) return false;
        if (!publishFloat(base, "Dc/0/Current", d.current, 2)) return false;
        if (!publishFloat(base, "Dc/0/Power", power, 1)) return false;
        if (!publishFloat(base, "Dc/0/Temperature", d.temperature, 1)) return false;
        if (!publishFloat(base, "ConsumedAmphours", consumed, 2)) return false;
        if (!publishUnsigned(base, "System/NrOfCellsPerBattery", (uint32_t)cells)) return false;
        if (!publishFloat(base, "System/MinCellVoltage", vmin, 3)) return false;
        if (!publishFloat(base, "System/MaxCellVoltage", vmax, 3)) return false;
        if (!publishCellId(base, "System/MinVoltageCellId", minIdx)) return false;
        if (!publishCellId(base, "System/MaxVoltageCellId", maxIdx)) return false;
        if (!publishFloat(base, "Voltages/Sum", vsum, 2)) return false;
        if (!publishFloat(base, "Voltages/Diff", vdiff, 3)) return false;

        // Individual cell voltages + balancing flags (Cell1..CellN).
        char suffix[32];
        for (int i = 0; i < cells; i++) {
            float v = MqttFormat::sanitize(d.cellVoltages[i]);
            if (v > 0.1f) {
                snprintf(suffix, sizeof(suffix), "Voltages/Cell%d", i + 1);
                if (!publishFloat(base, suffix, v, 3)) return false;
            }
            snprintf(suffix, sizeof(suffix), "Balances/Cell%d", i + 1);
            if (!publishUnsigned(base, suffix, d.balancing[i] ? 1U : 0U)) return false;
        }

        LOGF("[MQTT] <<< %s (instance %d): SOC=%d%% V=%.2f I=%.2f cells=%d min=%.3f max=%.3f\n",
             dev.name.c_str(), instance, d.soc, d.voltage, d.current,
             cells, vmin, vmax);
        return true;
    }

    void pollPublish(uint32_t now) {
        if (!collector) return;
        std::vector<Device> devs = collector->getRegistry().snapshot();
        int n = (int)devs.size();
        if (n > kMaxTrackers) n = kMaxTrackers;

        for (int i = 0; i < kMaxTrackers; i++) {
            if (i >= n) {
                resetTracker(i);
                continue;
            }
            const Device& d = devs[i];
            if (!isPublishable(d)) {
                resetTracker(i);
                continue;
            }
            bool changed = forcePublish || !trackers[i].valid ||
                           trackers[i].mac != d.mac ||
                           trackers[i].lastUpdateMs != d.data.lastUpdateMs ||
                           trackers[i].lastUpdateEpoch != d.data.lastUpdateEpoch;
            if (!changed) continue;

            if (!publishDevice(i, d)) {
                if (lastPublishFailLogMs == 0 ||
                    (now - lastPublishFailLogMs) >= 5000) {
                    lastPublishFailLogMs = now;
                    LOGF("[MQTT] Publish failed (state=%d)\n", client.state());
                }
                return; // keep trackers untouched -> retry after reconnect
            }
            trackers[i].valid = true;
            trackers[i].mac = d.mac;
            trackers[i].lastUpdateMs = d.data.lastUpdateMs;
            trackers[i].lastUpdateEpoch = d.data.lastUpdateEpoch;
            publishCount++;
        }
        forcePublish = false;
    }

    // --- members (netClient must be declared before client) ---
    WiFiClient netClient;
    PubSubClient client;
    Collector* collector = nullptr;
    WifiManager* wifi = nullptr;

    String activeBroker;
    uint16_t activePort = 1883;
    String activePortal = "venus";
    String clientId;

    bool enabledCached = false;
    bool connectedCached = false;
    bool forcePublish = false;
    uint32_t lastConnectAttemptMs = 0;
    uint32_t reconnectDelayMs = 5000;
    uint32_t lastPollMs = 0;
    uint32_t lastPublishFailLogMs = 0;
    uint32_t publishCount = 0;
    String lastError;

    Tracker trackers[kMaxTrackers];
};
