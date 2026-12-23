#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "SeplosV3Protocol.h"
#include "../../core/Log.h"
#include <Arduino.h>

/**
 * Seplos smart BMS V3 driver (BLE 0xFFF0/0xFFF1/0xFFF2).
 *
 * Query cycle:
 *   device 0: EIA (0x2000, 52 bytes), EIC (0x2200 coils, 10 bytes)
 *   device 1: PIA (0x1000, 34 bytes), PIB (0x1100, 52 bytes) for pack 1
 *
 * All responses are Modbus RTU frames parsed incrementally.
 *
 * Protocol reference: patman15/aiobmsble (Apache-2.0),
 * syssi/esphome-seplos-bms (Apache-2.0). See THIRD_PARTY_NOTICES.md.
 */
class SeplosDriver : public BmsDriver {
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
        ble.connectAsync(mac, BleTransport::kProtoSeplos);
        parser.reset();
        data.reset();
        data.protocolId = "seplos";
        data.address = mac;
        data.name = keepName;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;
        newData = false;
        sys = SeplosV3Proto::SystemData{};
        pack = SeplosV3Proto::PackData{};
        haveSys = false;
        havePack = false;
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

            case ST_WAIT_EIA:
            case ST_WAIT_EIC:
            case ST_WAIT_PIA:
            case ST_WAIT_PIB:
                if (!ble.isConnected()) break;
                processRx();
                if (state == ST_WAIT_EIA || state == ST_WAIT_EIC ||
                    state == ST_WAIT_PIA || state == ST_WAIT_PIB) {
                    if (now - stateStartMs > 2000) {
                        LOGF("[Seplos] >>> timeout in state %d\n", (int)state);
                        if (haveSys && sys.voltage > 1.0f) {
                            applyData(now);
                        }
                        finishCycle(now);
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
    String getProtocolId() override { return "seplos"; }

    bool isTimeout() override {
        return lastDataMs > 0 && (millis() - lastDataMs) > queryIntervalMs * 2;
    }

    uint32_t timeSinceLastData() override {
        return lastDataMs ? (millis() - lastDataMs) : 0;
    }

    String getServiceUUID() override { return "fff0"; }

    void setQueryInterval(uint32_t ms) override {
        queryIntervalMs = (ms < 1000) ? 1000 : ms;
    }
    void setName(const String& n) override { data.name = n; }

private:
    enum State : uint8_t {
        ST_IDLE,
        ST_WAIT_EIA,
        ST_WAIT_EIC,
        ST_WAIT_PIA,
        ST_WAIT_PIB
    };

    void startCycle(uint32_t now) {
        parser.reset();
        sys = SeplosV3Proto::SystemData{};
        pack = SeplosV3Proto::PackData{};
        haveSys = false;
        havePack = false;
        if (sendRead(0, SeplosV3Proto::FUNC_READ_REGS,
                     SeplosV3Proto::REG_EIA, SeplosV3Proto::CNT_EIA)) {
            state = ST_WAIT_EIA;
            stateStartMs = now;
        } else {
            finishCycle(now);
        }
    }

    void finishCycle(uint32_t now) {
        state = ST_IDLE;
        nextQueryMs = now + queryIntervalMs;
    }

    bool sendRead(uint8_t device, uint8_t func, uint16_t start, uint16_t count) {
        uint8_t req[8];
        int n = SeplosV3Proto::buildRead(device, func, start, count, req, sizeof(req));
        if (n != 8) return false;
        if (ble.write(req, 8) > 0) return true;
        LOGLN("[Seplos] >>> write failed");
        return false;
    }

    void processRx() {
        while (ble.available() > 0) {
            int b = ble.read();
            if (b < 0) break;
            if (!parser.feed((uint8_t)b)) continue;
            SeplosV3Proto::Frame f;
            SeplosV3Proto::fillFrame(parser, f);
            switch (state) {
                case ST_WAIT_EIA:
                    if (f.device != 0 || f.payloadLen != SeplosV3Proto::LEN_EIA) break;
                    if (!SeplosV3Proto::parseEIA(f.payload, f.payloadLen, sys)) {
                        LOGLN("[Seplos] >>> EIA frame rejected");
                        break;
                    }
                    haveSys = true;
                    LOGF("[Seplos] >>> EIA OK (V=%.2f I=%.2f SOC=%.1f%% packs=%d)\n",
                         sys.voltage, sys.current, sys.soc, sys.packCount);
                    if (sendRead(0, SeplosV3Proto::FUNC_READ_COILS,
                                 SeplosV3Proto::REG_EIC, SeplosV3Proto::CNT_EIC)) {
                        state = ST_WAIT_EIC;
                        stateStartMs = millis();
                    } else {
                        applyData(millis());
                        finishCycle(millis());
                    }
                    break;

                case ST_WAIT_EIC:
                    if (f.device != 0 || f.payloadLen != SeplosV3Proto::LEN_EIC) break;
                    if (!SeplosV3Proto::parseEIC(f.payload, f.payloadLen, sys)) {
                        LOGLN("[Seplos] >>> EIC frame rejected");
                        break;
                    }
                    LOGF("[Seplos] >>> EIC OK (problem=%d fets=%d/%d)\n",
                         (int)sys.hasProblem(), (int)sys.chargeFet,
                         (int)sys.dischargeFet);
                    if (sys.packCount > 0) {
                        if (sendRead(1, SeplosV3Proto::FUNC_READ_REGS,
                                     SeplosV3Proto::REG_PIA, SeplosV3Proto::CNT_PIA)) {
                            state = ST_WAIT_PIA;
                            stateStartMs = millis();
                        } else {
                            applyData(millis());
                            finishCycle(millis());
                        }
                    } else {
                        applyData(millis());
                        finishCycle(millis());
                    }
                    break;

                case ST_WAIT_PIA:
                    if (f.device != 1 || f.payloadLen != SeplosV3Proto::LEN_PIA) break;
                    if (!SeplosV3Proto::parsePIA(f.payload, f.payloadLen, pack)) {
                        LOGLN("[Seplos] >>> PIA frame rejected");
                        break;
                    }
                    LOGF("[Seplos] >>> PIA OK (V=%.2f I=%.2f SOC=%.1f%%)\n",
                         pack.voltage, pack.current, pack.soc);
                    if (sendRead(1, SeplosV3Proto::FUNC_READ_REGS,
                                 SeplosV3Proto::REG_PIB, SeplosV3Proto::CNT_PIB)) {
                        state = ST_WAIT_PIB;
                        stateStartMs = millis();
                    } else {
                        applyData(millis());
                        finishCycle(millis());
                    }
                    break;

                case ST_WAIT_PIB:
                    if (f.device != 1 || f.payloadLen != SeplosV3Proto::LEN_PIB) break;
                    if (!SeplosV3Proto::parsePIB(f.payload, f.payloadLen, pack)) {
                        LOGLN("[Seplos] >>> PIB frame rejected");
                        break;
                    }
                    havePack = true;
                    LOGF("[Seplos] >>> PIB OK (cells=%d temps=%d)\n",
                         pack.numCells, pack.tempCount);
                    applyData(millis());
                    finishCycle(millis());
                    break;

                default:
                    break;
            }
        }
    }

    static bool byteBit(const uint8_t* p, int byteIdx, int bitIdx) {
        return ((p[byteIdx] >> bitIdx) & 1U) != 0;
    }

    void applyData(uint32_t now) {
        if (!haveSys || sys.voltage <= 1.0f) return;

        BmsData nd;
        nd.name = data.name;
        nd.address = data.address;
        nd.protocolId = "seplos";
        nd.voltage = sys.voltage;
        nd.current = sys.current;
        int soc = (int)(sys.soc + 0.5f);
        if (soc < 0) soc = 0;
        if (soc > 100) soc = 100;
        nd.soc = soc;
        nd.capacityRemaining = sys.capacityRemaining;
        nd.designCapacity = sys.designCapacity;
        nd.cycleCount = sys.cycleCount;
        nd.chargeFet = sys.chargeFet;
        nd.dischargeFet = sys.dischargeFet;
        nd.balancingActive = sys.balancer;

        int n = havePack ? pack.numCells : 0;
        if (n > BMS_MAX_CELLS) n = BMS_MAX_CELLS;
        nd.numCells = n;
        float sum = 0.0f, vmin = 1000.0f, vmax = 0.0f;
        for (int i = 0; i < n; i++) {
            nd.cellVoltages[i] = pack.cellVoltages[i];
            sum += pack.cellVoltages[i];
            if (pack.cellVoltages[i] < vmin) vmin = pack.cellVoltages[i];
            if (pack.cellVoltages[i] > vmax) vmax = pack.cellVoltages[i];
        }
        nd.avgCellVoltage = (n > 0) ? (sum / (float)n) : 0.0f;
        nd.deltaCellVoltage = (n > 0) ? (vmax - vmin) : 0.0f;

        if (havePack && pack.tempCount > 0) {
            nd.temperature = pack.temperatures[0];
            nd.temperature2 = (pack.tempCount > 1) ? pack.temperatures[1] : 0.0f;
        }

        // EIC problem bytes (already masked): byte0 TB02, byte1 TB03,
        // byte3 TB05, byte8 TB15.
        const uint8_t* pr = sys.problem;
        BmsProtection p{};
        p.cellOverVoltage = byteBit(pr, 0, 0) || byteBit(pr, 0, 1);
        p.cellUnderVoltage = byteBit(pr, 0, 2) || byteBit(pr, 0, 3);
        p.packOverVoltage = byteBit(pr, 0, 4) || byteBit(pr, 0, 5);
        p.packUnderVoltage = byteBit(pr, 0, 6) || byteBit(pr, 0, 7);
        p.chargeOverTemp = byteBit(pr, 1, 0) || byteBit(pr, 1, 1);
        p.chargeUnderTemp = byteBit(pr, 1, 2) || byteBit(pr, 1, 3);
        p.dischargeOverTemp = byteBit(pr, 1, 4) || byteBit(pr, 1, 5);
        p.dischargeUnderTemp = byteBit(pr, 1, 6) || byteBit(pr, 1, 7);
        p.chargeOverCurrent = byteBit(pr, 3, 0) || byteBit(pr, 3, 1) ||
                              byteBit(pr, 3, 2);
        p.dischargeOverCurrent = byteBit(pr, 3, 3) || byteBit(pr, 3, 4) ||
                                 byteBit(pr, 3, 5);
        p.shortCircuit = byteBit(pr, 3, 6);
        p.overTemperature = byteBit(pr, 8, 0); // NTC sensor failure
        p.afeError = byteBit(pr, 8, 1) || byteBit(pr, 8, 4) || byteBit(pr, 8, 5);
        p.chargingFault = byteBit(pr, 8, 2);
        p.dischargingFault = byteBit(pr, 8, 3);
        p.softwareLock = byteBit(pr, 8, 6) || byteBit(pr, 8, 7);
        if (sys.hasProblem() && !p.anyActive()) p.softwareLock = true;
        nd.protection = p;

        nd.valid = true;
        nd.lastUpdateMs = now;
        time_t nowEpoch = time(nullptr);
        nd.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
        data = nd;
        lastDataMs = now;
        newData = true;
        LOGF("[Seplos] >>> data valid (V=%.2f I=%.2f SOC=%u%% cells=%d)\n",
             nd.voltage, nd.current, (unsigned)nd.soc, nd.numCells);
    }

    SeplosV3Proto::Parser parser;
    SeplosV3Proto::SystemData sys;
    SeplosV3Proto::PackData pack;
    BmsData data;
    State state = ST_IDLE;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t queryIntervalMs = 30000;
    bool haveSys = false;
    bool havePack = false;
    bool newData = false;
};
