#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "SeplosV2Protocol.h"
#include "../../core/Log.h"
#include <Arduino.h>

/**
 * Seplos smart BMS V2 driver (BLE 0xFF00/0xFF01/0xFF02).
 *
 * Query cycle:
 *   0x51 (info, optional) -> 0x61 (single machine data)
 * Frames are parsed incrementally (CRC16-XMODEM) and mapped to BmsData.
 *
 * Protocol reference: patman15/aiobmsble (Apache-2.0),
 * syssi/esphome-seplos-bms (Apache-2.0). See THIRD_PARTY_NOTICES.md.
 */
class SeplosV2Driver : public BmsDriver {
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
        ble.connectAsync(mac, BleTransport::kProtoSeplosV2);
        parser.reset();
        data.reset();
        data.protocolId = "seplos_v2";
        data.address = mac;
        data.name = keepName;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;
        newData = false;
        gotInfo = false;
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
                    startCycle(now);
                }
                break;

            case ST_WAIT_INFO:
                if (!ble.isConnected()) break;
                processRx();
                if (gotInfo) {
                    gotInfo = false;
                    startMachineRead(now);
                } else if (now - stateStartMs > 1200) {
                    // Info command optional; continue with machine data.
                    startMachineRead(now);
                }
                break;

            case ST_WAIT_DATA:
                if (!ble.isConnected()) break;
                processRx();
                if (gotMachine) {
                    gotMachine = false;
                    finishCycle(now);
                } else if (now - stateStartMs > 2500) {
                    LOGLN("[SeplosV2] >>> 0x61 TIMEOUT");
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
    String getProtocolId() override { return "seplos_v2"; }

    bool isTimeout() override {
        return lastDataMs > 0 && (millis() - lastDataMs) > queryIntervalMs * 2;
    }

    uint32_t timeSinceLastData() override {
        return lastDataMs ? (millis() - lastDataMs) : 0;
    }

    String getServiceUUID() override { return "ff00"; }

    void setQueryInterval(uint32_t ms) override {
        queryIntervalMs = (ms < 1000) ? 1000 : ms;
    }
    void setName(const String& n) override { data.name = n; }

private:
    enum State : uint8_t { ST_IDLE, ST_WAIT_INFO, ST_WAIT_DATA };

    void startCycle(uint32_t now) {
        parser.reset();
        gotInfo = false;
        gotMachine = false;
        if (sendCommand(SeplosV2Proto::CMD_INFO, nullptr, 0)) {
            state = ST_WAIT_INFO;
            stateStartMs = now;
        } else {
            finishCycle(now);
        }
    }

    void startMachineRead(uint32_t now) {
        parser.reset();
        uint8_t dataByte = 0x00;
        if (sendCommand(SeplosV2Proto::CMD_MACHINE, &dataByte, 1)) {
            state = ST_WAIT_DATA;
            stateStartMs = now;
        } else {
            finishCycle(now);
        }
    }

    void finishCycle(uint32_t now) {
        state = ST_IDLE;
        nextQueryMs = now + queryIntervalMs;
    }

    bool sendCommand(uint8_t cmd, const uint8_t* payload, int payloadLen) {
        uint8_t req[64];
        int n = SeplosV2Proto::buildCommand(cmd, payload, payloadLen, req, sizeof(req));
        if (n <= 0) return false;
        if (ble.write(req, (size_t)n) > 0) return true;
        LOGLN("[SeplosV2] >>> write failed");
        return false;
    }

    void processRx() {
        while (ble.available() > 0) {
            int b = ble.read();
            if (b < 0) break;
            if (!parser.feed((uint8_t)b)) continue;
            const uint8_t* f = parser.frame();
            int n = parser.frameLen();
            if (n < 5) continue;
            uint8_t cmd = f[3];
            if (cmd == SeplosV2Proto::CMD_INFO) {
                SeplosV2Proto::Info info;
                if (SeplosV2Proto::parseInfo(f, n, info)) {
                    LOGF("[SeplosV2] >>> info: model=%s sw=%d.%d packs=%d\n",
                         info.model, info.swMajor, info.swMinor, info.packCount);
                    gotInfo = true;
                }
            } else if (cmd == SeplosV2Proto::CMD_MACHINE) {
                SeplosV2Proto::MachineData m;
                if (SeplosV2Proto::parseMachine(f, n, m)) {
                    applyMachine(m, millis());
                    LOGF("[SeplosV2] >>> 0x61 OK (V=%.2f I=%.2f SOC=%.1f%% cells=%d, %s)\n",
                         m.voltage, m.current, m.soc, m.numCells,
                         m.problemCode ? "ALARM" : "ok");
                    gotMachine = true;
                } else {
                    LOGLN("[SeplosV2] >>> 0x61 frame rejected");
                }
            }
        }
    }

    static bool flagBit(uint64_t v, int n) {
        return ((v >> n) & 1ULL) != 0;
    }

    void applyMachine(const SeplosV2Proto::MachineData& m, uint32_t now) {
        BmsData nd;
        nd.name = data.name;
        nd.address = data.address;
        nd.protocolId = "seplos_v2";
        nd.voltage = m.voltage;
        nd.current = m.current;
        int soc = (int)(m.soc + 0.5f);
        if (soc < 0) soc = 0;
        if (soc > 100) soc = 100;
        nd.soc = soc;
        nd.capacityRemaining = m.capacityRemaining;
        nd.designCapacity = m.designCapacity;
        nd.cycleCount = m.cycleCount;
        nd.temperature = (m.tempCount > 0) ? m.temperatures[0] : 0.0f;
        nd.temperature2 = (m.tempCount > 1) ? m.temperatures[1] : 0.0f;

        int n = m.numCells;
        if (n > BMS_MAX_CELLS) n = BMS_MAX_CELLS;
        nd.numCells = n;
        float sum = 0.0f, vmin = 1000.0f, vmax = 0.0f;
        for (int i = 0; i < n; i++) {
            nd.cellVoltages[i] = m.cellVoltages[i];
            sum += m.cellVoltages[i];
            if (m.cellVoltages[i] < vmin) vmin = m.cellVoltages[i];
            if (m.cellVoltages[i] > vmax) vmax = m.cellVoltages[i];
        }
        nd.avgCellVoltage = (n > 0) ? (sum / (float)n) : 0.0f;
        nd.deltaCellVoltage = (n > 0) ? (vmax - vmin) : 0.0f;
        nd.balancingActive = m.balancingMask != 0;
        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            nd.balancing[i] = (i < n) ? flagBit(m.balancingMask, i) : false;
        }
        nd.chargeFet = m.chargeFet;
        nd.dischargeFet = m.dischargeFet;

        uint64_t pc = m.problemCode;
        BmsProtection p{};
        // event 2: voltage
        p.cellOverVoltage = flagBit(pc, 48) || flagBit(pc, 49);
        p.cellUnderVoltage = flagBit(pc, 50) || flagBit(pc, 51);
        p.packOverVoltage = flagBit(pc, 52) || flagBit(pc, 53);
        p.packUnderVoltage = flagBit(pc, 54) || flagBit(pc, 55);
        // event 3: cell temperature
        p.chargeOverTemp = flagBit(pc, 40) || flagBit(pc, 41);
        p.chargeUnderTemp = flagBit(pc, 42) || flagBit(pc, 43);
        p.dischargeOverTemp = flagBit(pc, 44) || flagBit(pc, 45);
        p.dischargeUnderTemp = flagBit(pc, 46) || flagBit(pc, 47);
        // event 4: ambient / power temperature
        p.overTemperature = flagBit(pc, 32) || flagBit(pc, 33) ||
                            flagBit(pc, 36) || flagBit(pc, 37);
        // event 5: current
        p.chargeOverCurrent = flagBit(pc, 24) || flagBit(pc, 25);
        p.dischargeOverCurrent = flagBit(pc, 26) || flagBit(pc, 27) || flagBit(pc, 28);
        p.shortCircuit = flagBit(pc, 29);
        // event 1: sensing / switches
        p.afeError = flagBit(pc, 56) || flagBit(pc, 57) || flagBit(pc, 58);
        p.chargingFault = flagBit(pc, 61);
        p.dischargingFault = flagBit(pc, 62);
        p.softwareLock = flagBit(pc, 59) || flagBit(pc, 60) || flagBit(pc, 63) ||
                         flagBit(pc, 30) || flagBit(pc, 31) ||
                         flagBit(pc, 19) || flagBit(pc, 18) ||
                         (pc & 0x3FULL) != 0;
        // event 6: output faults
        p.polarityError = flagBit(pc, 21);
        if (flagBit(pc, 20)) p.cellUnderVoltage = true;
        if (flagBit(pc, 22)) p.dischargingFault = true;

        // Ignore info-only bits (heating / waiting states) for anyActive fallback.
        uint64_t infoBits = (1ULL << 38) | (1ULL << 17) |
                            (1ULL << 12) | (1ULL << 13);
        if ((pc & ~infoBits) != 0 && !p.anyActive()) p.softwareLock = true;
        nd.protection = p;

        nd.valid = true;
        nd.lastUpdateMs = now;
        time_t nowEpoch = time(nullptr);
        nd.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
        data = nd;
        lastDataMs = now;
        newData = true;
    }

    SeplosV2Proto::Parser parser;
    BmsData data;
    State state = ST_IDLE;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t queryIntervalMs = 30000;
    bool gotInfo = false;
    bool gotMachine = false;
    bool newData = false;
};
