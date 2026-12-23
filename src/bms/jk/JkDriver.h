#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "JkProtocol.h"
#include "../../core/Log.h"
#include <Arduino.h>

/**
 * JK / Jikong BMS driver (JK02 BLE protocol) — non-blocking state machine.
 *
 * Query cycle:
 *   1. Send 0x97, wait for 0x03 device info frame (firmware major decides layout)
 *   2. Send 0x96, wait for 0x01 settings (cell count/capacity) + first 0x02 status
 *   3. Decode status into normalized BmsData and emit once per query cycle
 *
 * Both JK02_32S (firmware >= 11, up to 32 cells) and legacy JK02_24S
 * (firmware < 11, up to 24 cells) layouts are supported. BLE service 0xFFE0,
 * characteristic 0xFFE1 (write + notify).
 *
 * Protocol reference: patman15/aiobmsble (Apache-2.0),
 * syssi/esphome-jk-bms (Apache-2.0). See THIRD_PARTY_NOTICES.md.
 */
class JkDriver : public BmsDriver {
public:
    bool connect(NimBLEAdvertisedDevice* device) override {
        if (device) {
            std::string macStd = device->getAddress().toString();
            connectByMac(String(macStd.c_str()));
        }
        return true;
    }

    void connectByMac(const String& mac) override {
        String keepName = data.name;
        ble.connectAsync(mac, BleTransport::kProtoJk);
        parser.reset();
        data.reset();
        data.protocolId = "jk";
        data.address = mac;
        data.name = keepName;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;
        gotInfo = false;
        gotSettings = false;
        gotStatus = false;
        newData = false;
        swMajor = -1;
        newLayout = true;
        settings = JkProto::Settings{};
    }

    void disconnect() override {
        ble.disconnect();
        state = ST_IDLE;
    }

    bool isConnected() override { return ble.isConnected(); }
    bool isConnecting() override { return ble.isConnecting(); }

    void poll() override {
        uint32_t now = millis();

        switch (state) {
            case ST_IDLE:
                if (ble.isConnected() &&
                    (nextQueryMs == 0 || (int32_t)(now - nextQueryMs) >= 0)) {
                    startCycle();
                }
                break;

            case ST_WAIT_INFO:
                if (!ble.isConnected()) break;
                processRx();
                if (gotInfo) {
                    if (sendRequest(JK_CMD_SETTINGS_STATUS)) {
                        state = ST_WAIT_DATA;
                        stateStartMs = now;
                    } else {
                        LOGLN("[JK] >>> send 0x96 failed");
                        finishCycle(now);
                    }
                } else if (now - stateStartMs > 2500) {
                    LOGLN("[JK] >>> 0x03 device info TIMEOUT");
                    finishCycle(now);
                }
                break;

            case ST_WAIT_DATA:
                if (!ble.isConnected()) break;
                processRx();
                if (gotSettings && gotStatus) {
                    JkProto::Status st;
                    if (JkProto::decodeStatus(statusFrame, newLayout,
                                              settings.numCells, st)) {
                        applyStatus(st, now);
                        LOGF("[JK] >>> 0x02 OK, data valid (V=%.2f I=%.2f SOC=%u%% cells=%d, %s layout)\n",
                             st.packVoltage, st.current, (unsigned)st.soc,
                             st.numCells, newLayout ? "32S" : "24S");
                        finishCycle(now);
                    } else {
                        LOGLN("[JK] >>> 0x02 frame rejected (implausible/corrupt)");
                        finishCycle(now);
                    }
                } else if (now - stateStartMs > 4000) {
                    LOGF("[JK] >>> TIMEOUT waiting for data (settings=%d status=%d)\n",
                         (int)gotSettings, (int)gotStatus);
                    finishCycle(now);
                }
                break;
        }
    }

    bool hasNewData() override {
        bool r = newData;
        newData = false;
        return r;
    }

    BmsData& getData() override { return data; }

    String getName() override { return data.name; }
    String getAddress() override { return data.address; }
    String getProtocolId() override { return "jk"; }

    bool isTimeout() override {
        return lastDataMs > 0 && (millis() - lastDataMs) > queryIntervalMs * 2;
    }

    uint32_t timeSinceLastData() override {
        return lastDataMs ? (millis() - lastDataMs) : 0;
    }

    String getServiceUUID() override { return "ffe0"; }

    void setQueryInterval(uint32_t ms) override {
        queryIntervalMs = (ms < 1000) ? 1000 : ms;
    }
    void setName(const String& n) override { data.name = n; }

private:
    enum State : uint8_t { ST_IDLE, ST_WAIT_INFO, ST_WAIT_DATA };

    void startCycle() {
        parser.reset();
        gotInfo = false;
        gotSettings = false;
        gotStatus = false;
        settings = JkProto::Settings{};
        newLayout = (swMajor < 0) ? true : (swMajor >= 11);
        if (!sendRequest(JK_CMD_DEVICE_INFO)) {
            LOGLN("[JK] >>> send 0x97 failed");
            nextQueryMs = millis() + 1000;
            return;
        }
        state = ST_WAIT_INFO;
        stateStartMs = millis();
    }

    void finishCycle(uint32_t now) {
        state = ST_IDLE;
        nextQueryMs = now + queryIntervalMs;
    }

    bool sendRequest(uint8_t cmd) {
        uint8_t frame[JK_REQUEST_LEN];
        JkProto::buildRequest(cmd, frame);
        return ble.write(frame, JK_REQUEST_LEN) > 0;
    }

    void processRx() {
        while (ble.available() > 0) {
            int b = ble.read();
            if (b < 0) break;
            const uint8_t* frame = nullptr;
            uint16_t n = 0;
            if (parser.feed((uint8_t)b, frame, n)) {
                handleFrame(frame, n);
            }
        }
    }

    void handleFrame(const uint8_t* frame, uint16_t n) {
        if (!frame || n != JK_FRAME_LEN) return;
        uint8_t type = frame[4];
        if (type == 0x03 && state == ST_WAIT_INFO) {
            JkProto::DeviceInfo di;
            if (JkProto::parseDeviceInfo(frame, di)) {
                devInfo = di;
                swMajor = di.swMajor;
                newLayout = (di.swMajor >= 11);
                gotInfo = true;
                LOGF("[JK] >>> device info: model=%s sw=%s (major %d, %s layout)\n",
                     di.model, di.swVersion, di.swMajor,
                     newLayout ? "32S" : "24S");
            }
        } else if (type == 0x01 && state == ST_WAIT_DATA) {
            JkProto::Settings st;
            if (JkProto::parseSettings(frame, st)) {
                settings = st;
                gotSettings = true;
                LOGF("[JK] >>> settings: cells=%d capacity=%.1fAh\n",
                     st.numCells, st.capacityAh);
            }
        } else if (type == 0x02 && state == ST_WAIT_DATA) {
            if (!gotStatus) {
                memcpy(statusFrame, frame, JK_FRAME_LEN);
                gotStatus = true;
            }
            // Subsequent streamed 0x02 frames in this cycle are ignored.
        }
    }

    static bool alarmBit(uint32_t v, int bit) { return ((v >> bit) & 1U) != 0; }

    void applyStatus(const JkProto::Status& st, uint32_t now) {
        BmsData nd;
        nd.name = data.name;
        nd.address = data.address;
        nd.protocolId = "jk";
        nd.voltage = st.packVoltage;
        nd.current = st.current;
        nd.soc = st.soc;
        nd.capacityRemaining = st.capacityRemaining;
        nd.designCapacity = (settings.capacityAh > 0.0f) ? settings.capacityAh
                                                         : st.capacityFull;
        nd.cycleCount = (int)st.cycleCount;
        nd.temperature = st.hasTemp1 ? st.temperature1
                                    : (st.hasTemp2 ? st.temperature2 : 0.0f);
        nd.temperature2 = st.hasTemp2 ? st.temperature2 : 0.0f;
        nd.avgCellVoltage = st.avgCellVoltage;
        nd.deltaCellVoltage = st.deltaCellVoltage;
        nd.balancingCurrent = st.balanceCurrent;
        nd.balancingActive = (st.balancerAction != 0);
        nd.operationStatus = st.balancerAction;
        nd.numCells = (st.numCells > BMS_MAX_CELLS) ? BMS_MAX_CELLS : st.numCells;

        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            if (i < nd.numCells) {
                nd.cellVoltages[i] = st.cellVoltages[i];
                nd.cellResistances[i] = st.cellResistances[i];
                nd.balancing[i] = false;
            }
        }
        if (st.balancerAction == 1 && st.maxCellIndex >= 0 &&
            st.maxCellIndex < nd.numCells) {
            nd.balancing[st.maxCellIndex] = true;
        } else if (st.balancerAction == 2 && st.minCellIndex >= 0 &&
                   st.minCellIndex < nd.numCells) {
            nd.balancing[st.minCellIndex] = true;
        }

        BmsProtection p{};
        p.cellOverVoltage = alarmBit(st.alarms, 4);
        p.cellUnderVoltage = alarmBit(st.alarms, 11);
        p.packOverVoltage = alarmBit(st.alarms, 5);
        p.packUnderVoltage = alarmBit(st.alarms, 12);
        p.chargeOverTemp = alarmBit(st.alarms, 8);
        p.chargeUnderTemp = alarmBit(st.alarms, 9);
        p.dischargeOverTemp = alarmBit(st.alarms, 15);
        p.dischargeUnderTemp = alarmBit(st.alarms, 27);
        p.chargeOverCurrent = alarmBit(st.alarms, 6);
        p.dischargeOverCurrent = alarmBit(st.alarms, 13) || alarmBit(st.alarms, 25) ||
                                 alarmBit(st.alarms, 26);
        p.shortCircuit = alarmBit(st.alarms, 7) || alarmBit(st.alarms, 14) ||
                         alarmBit(st.alarms, 24);
        p.afeError = alarmBit(st.alarms, 3) || alarmBit(st.alarms, 22);
        p.softwareLock = alarmBit(st.alarms, 28);
        p.lineResistance = st.wireResistanceAlarm || alarmBit(st.alarms, 0);
        p.overTemperature = alarmBit(st.alarms, 1) || alarmBit(st.alarms, 21);
        p.chargingFault = alarmBit(st.alarms, 16);
        p.dischargingFault = alarmBit(st.alarms, 17) || alarmBit(st.alarms, 20);
        p.cellDetectionFailed = alarmBit(st.alarms, 2);
        p.commError = alarmBit(st.alarms, 10);
        nd.protection = p;

        nd.chargeFet = st.chargeFet;
        nd.dischargeFet = st.dischargeFet;

        nd.valid = true;
        nd.lastUpdateMs = now;
        time_t nowEpoch = time(nullptr);
        nd.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
        data = nd;
        lastDataMs = now;
        newData = true;
    }

    JkProto::Parser parser;
    BmsData data;
    JkProto::DeviceInfo devInfo;
    JkProto::Settings settings;
    uint8_t statusFrame[JK_FRAME_LEN]{};
    State state = ST_IDLE;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t queryIntervalMs = 30000;
    int swMajor = -1;
    bool newLayout = true;
    bool gotInfo = false;
    bool gotSettings = false;
    bool gotStatus = false;
    bool newData = false;
};
