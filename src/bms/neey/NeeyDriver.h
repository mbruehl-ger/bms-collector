#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "NeeyProtocol.h"
#include "../../core/Log.h"
#include <Arduino.h>
#include <math.h>

/**
 * Neey / EnerKey active balancer driver — non-blocking protocol state machine.
 *
 * Query sequence:
 *   1. Send READ 0x02 (cell info, 300-byte response)
 *   2. Wait up to 2.5s; older GW firmware needs XOR checksum instead of sum
 *   3. Parse voltages, resistances, temperatures, balancing state and faults
 *
 * Protocol implementation written for BMS Collector; see THIRD_PARTY_NOTICES.md.
 */
class NeeyDriver : public BmsDriver {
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
        ble.connectAsync(mac, BleTransport::kProtoNeey);
        parser.reset();
        data.reset();
        data.protocolId = "neey";
        data.address = mac;
        data.name = keepName;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;
        gotCell = false;
        newData = false;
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
                    LOGLN("[Neey] >>> startQuery (0x02 cell info)");
                    startQuery();
                }
                break;

            case ST_AWAITING:
                if (!ble.isConnected()) break;
                processRx();
                if (gotCell) {
                    LOGF("[Neey] >>> 0x02 OK, data valid (V=%.2f, cells=%d, T=%.1f)\n",
                         data.voltage, data.numCells, data.temperature);
                    gotCell = false;
                    data.valid = true;
                    data.lastUpdateMs = now;
                    time_t nowEpoch = time(nullptr);
                    data.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
                    lastDataMs = now;
                    newData = true;
                    state = ST_IDLE;
                    nextQueryMs = now + queryIntervalMs;
                } else if (now - stateStartMs > 2500) {
                    if (!triedXor) {
                        triedXor = true;
                        LOGLN("[Neey] >>> timeout, retry with XOR checksum (GW firmware)");
                        sendFrame(true);
                        stateStartMs = now;
                    } else {
                        LOGLN("[Neey] >>> 0x02 TIMEOUT (no response)");
                        state = ST_IDLE;
                        nextQueryMs = now + queryIntervalMs;
                    }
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
    String getProtocolId() override { return "neey"; }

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
    enum State : uint8_t { ST_IDLE, ST_AWAITING };

    void startQuery() {
        gotCell = false;
        triedXor = false;
        parser.reset();
        sendFrame(false);
    }

    void sendFrame(bool useXor) {
        uint8_t frame[NEEY_REQUEST_LEN];
        NeeyProto::buildReadFrame(NEEY_CMD_CELL_INFO, frame, useXor);
        if (ble.write(frame, NEEY_REQUEST_LEN) > 0) {
            state = ST_AWAITING;
            stateStartMs = millis();
        } else {
            state = ST_AWAITING;
            stateStartMs = millis();
            LOGLN("[Neey] >>> write failed");
        }
    }

    void processRx() {
        while (ble.available() > 0) {
            int b = ble.read();
            if (b < 0) break;
            const uint8_t* frame = nullptr;
            uint16_t n = 0;
            if (parser.feed((uint8_t)b, frame, n)) {
                if (n >= 5 && frame[4] == NEEY_CMD_CELL_INFO) {
                    if (parseCellInfo(frame, n)) gotCell = true;
                }
            }
        }
    }

    static bool plausibleFloat(float f, float lo, float hi) {
        return isfinite(f) && f >= lo && f <= hi;
    }

    bool parseCellInfo(const uint8_t* d, int len) {
        if (len < 247) {
            LOGF("[Neey] >>> cell info frame too short (%d bytes, need >= 247)\n", len);
            return false;
        }

#if BMS_DEBUG_RAW
        LOGF("[Neey] >>> 0x02 RAW (%d bytes): ", len);
        for (int i = 0; i < len && i < 32; i++) LOGF("%02x ", d[i]);
        LOGF("\n");
#endif

        float v[BMS_MAX_CELLS];
        float r[BMS_MAX_CELLS];
        int maxIdx = 0;
        int active = 0;
        float sum = 0.0f;
        float minV = 1000.0f, maxV = 0.0f;

        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            float cv = 0.0f, cr = 0.0f;
            if (i < 24) {
                cv = NeeyProto::f32LE(d, 9 + i * 4);
                cr = NeeyProto::f32LE(d, 105 + i * 4);
                if (!plausibleFloat(cv, 0.0f, 10.0f)) cv = 0.0f;
                if (!plausibleFloat(cr, 0.0f, 1000.0f)) cr = 0.0f;
            }
            v[i] = cv;
            r[i] = cr;
            if (cv > 0.1f) {
                active++;
                sum += cv;
                if (cv < minV) minV = cv;
                if (cv > maxV) maxV = cv;
                maxIdx = i + 1;
            }
        }

        if (active == 0) {
            LOGLN("[Neey] >>> no active cells in frame");
            return false;
        }

        float total = NeeyProto::f32LE(d, 201);
        if (!plausibleFloat(total, 0.5f, 1000.0f)) total = sum;
        float avg = NeeyProto::f32LE(d, 205);
        if (!plausibleFloat(avg, 0.1f, 10.0f)) avg = sum / (float)active;
        float delta = NeeyProto::f32LE(d, 209);
        if (!plausibleFloat(delta, 0.0f, 10.0f)) delta = maxV - minV;

        float t1 = NeeyProto::f32LE(d, 221);
        float t2 = NeeyProto::f32LE(d, 225);
        if (!plausibleFloat(t1, -60.0f, 150.0f)) t1 = 0.0f;
        if (!plausibleFloat(t2, -60.0f, 150.0f)) t2 = 0.0f;
        float balCurrent = NeeyProto::f32LE(d, 217);
        if (!plausibleFloat(balCurrent, -100.0f, 100.0f)) balCurrent = 0.0f;

        uint8_t opStatus = d[216];
        bool balancing = (opStatus == 0x05);

        data.voltage = total;
        data.avgCellVoltage = avg;
        data.deltaCellVoltage = delta;
        data.current = 0.0f;
        data.soc = 0;
        data.capacityRemaining = 0.0f;
        data.designCapacity = 0.0f;
        data.cycleCount = 0;
        data.temperature = t1;
        data.temperature2 = t2;
        data.balancingCurrent = balCurrent;
        data.balancingActive = balancing;
        data.operationStatus = opStatus;
        data.chargeFet = false;
        data.dischargeFet = false;
        data.numCells = maxIdx;

        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            data.cellVoltages[i] = v[i];
            data.cellResistances[i] = r[i];
            data.balancing[i] = balancing && v[i] > 0.1f;
        }

        // Faults / protection bitmasks (24 bits = one bit per cell)
        uint32_t failMask = NeeyProto::u24LE(d, 229);
        uint32_t ovMask = NeeyProto::u24LE(d, 232);
        uint32_t uvMask = NeeyProto::u24LE(d, 235);
        uint32_t polMask = NeeyProto::u24LE(d, 238);
        uint32_t lineMask = NeeyProto::u24LE(d, 241);

        BmsProtection p{};
        p.cellOverVoltage = ovMask != 0;
        p.cellUnderVoltage = uvMask != 0;
        p.lineResistance = lineMask != 0;
        p.cellDetectionFailed = failMask != 0;
        p.polarityError = polMask != 0;
        p.overTemperature = d[244] != 0;
        p.chargingFault = d[245] != 0;
        p.dischargingFault = d[246] != 0;
        p.commError = (d[247] & 0x03) != 0;
        data.protection = p;

        return true;
    }

    NeeyProto::Parser parser;
    BmsData data;
    State state = ST_IDLE;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t queryIntervalMs = 30000;
    bool gotCell = false;
    bool triedXor = false;
    bool newData = false;
};
