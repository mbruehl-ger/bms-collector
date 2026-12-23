#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "PaceProtocol.h"
#include "../../core/Log.h"
#include <Arduino.h>

/**
 * PACEEX BLE BMS driver (0x9A frames, service 0xFFF0/0xFFF1/0xFFF2).
 *
 * Query cycle:
 *   PACK_INFO (0x0a01) -> CELL_INFO (0x0a02) -> SYS_INFO (0x0a00) ->
 *   BALANCE (0x0a03)
 *
 * All four replies are needed for a full sample; frames are reassembled
 * across BLE notifications.
 *
 * Protocol reference: patman15/aiobmsble (Apache-2.0).
 * See THIRD_PARTY_NOTICES.md and licenses/.
 */
class PaceDriver : public BmsDriver {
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
        ble.connectAsync(mac, BleTransport::kProtoPace);
        parser.reset();
        data.reset();
        data.protocolId = "pace";
        data.address = mac;
        data.name = keepName;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;
        newData = false;
        sys = PaceProto::SysData{};
        pack = PaceProto::PackData{};
        cells = PaceProto::CellData{};
        bal = PaceProto::BalanceData{};
        havePack = false;
        haveCells = false;
        haveSys = false;
        haveBal = false;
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

            case ST_WAIT_PACK:
            case ST_WAIT_CELL:
            case ST_WAIT_SYS:
            case ST_WAIT_BAL:
                if (!ble.isConnected()) break;
                processRx();
                if (state == ST_WAIT_PACK || state == ST_WAIT_CELL ||
                    state == ST_WAIT_SYS || state == ST_WAIT_BAL) {
                    if (now - stateStartMs > 2000) {
                        LOGF("[Pace] >>> timeout in state %d\n", (int)state);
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
    String getProtocolId() override { return "pace"; }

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
        ST_WAIT_PACK,
        ST_WAIT_CELL,
        ST_WAIT_SYS,
        ST_WAIT_BAL
    };

    void startCycle(uint32_t now) {
        parser.reset();
        sys = PaceProto::SysData{};
        pack = PaceProto::PackData{};
        cells = PaceProto::CellData{};
        bal = PaceProto::BalanceData{};
        havePack = haveCells = haveSys = haveBal = false;
        static const uint8_t k0101[2] = {0x01, 0x01};
        if (sendCommand(PaceProto::CMD_PACK_INFO, k0101, 2)) {
            state = ST_WAIT_PACK;
            stateStartMs = now;
        } else {
            finishCycle(now);
        }
    }

    void finishCycle(uint32_t now) {
        state = ST_IDLE;
        nextQueryMs = now + queryIntervalMs;
    }

    bool sendCommand(const uint8_t cmd[6], const uint8_t* payload, int payloadLen) {
        uint8_t req[32];
        int n = PaceProto::buildCommand(cmd, payload, payloadLen, req, sizeof(req));
        if (n <= 0) return false;
        if (ble.write(req, (size_t)n) > 0) return true;
        LOGLN("[Pace] >>> write failed");
        return false;
    }

    bool typeIs(const uint8_t type[6], const uint8_t expected[6]) const {
        return memcmp(type, expected, 6) == 0;
    }

    void processRx() {
        static const uint8_t k0101[2] = {0x01, 0x01};
        while (ble.available() > 0) {
            int b = ble.read();
            if (b < 0) break;
            if (!parser.feed((uint8_t)b)) continue;
            PaceProto::Frame f;
            PaceProto::fillFrame(parser, f);
            switch (state) {
                case ST_WAIT_PACK:
                    if (!typeIs(f.type, PaceProto::CMD_PACK_INFO)) break;
                    if (!PaceProto::parsePackInfo(f.payload, f.payloadLen, pack)) {
                        LOGLN("[Pace] >>> PACK_INFO rejected");
                        break;
                    }
                    havePack = true;
                    LOGF("[Pace] >>> PACK_OK (V=%.2f I=%.2f SOC=%.0f%%)\n",
                         pack.voltage, pack.current, pack.soc);
                    if (sendCommand(PaceProto::CMD_CELL_INFO, k0101, 2)) {
                        state = ST_WAIT_CELL;
                        stateStartMs = millis();
                    } else {
                        finishCycle(millis());
                    }
                    break;

                case ST_WAIT_CELL:
                    if (!typeIs(f.type, PaceProto::CMD_CELL_INFO)) break;
                    if (!PaceProto::parseCellInfo(f.payload, f.payloadLen, cells)) {
                        LOGLN("[Pace] >>> CELL_INFO rejected");
                        break;
                    }
                    haveCells = true;
                    LOGF("[Pace] >>> CELL_OK (cells=%d temps=%d)\n",
                         cells.numCells, cells.tempCount);
                    if (sendCommand(PaceProto::CMD_SYS_INFO, nullptr, 0)) {
                        state = ST_WAIT_SYS;
                        stateStartMs = millis();
                    } else {
                        finishCycle(millis());
                    }
                    break;

                case ST_WAIT_SYS:
                    if (!typeIs(f.type, PaceProto::CMD_SYS_INFO)) break;
                    if (!PaceProto::parseSysInfo(f.payload, f.payloadLen, sys)) {
                        LOGLN("[Pace] >>> SYS_INFO rejected");
                        break;
                    }
                    haveSys = true;
                    LOGF("[Pace] >>> SYS_OK (V=%.2f I=%.2f SOC=%.0f%% packs=%d)\n",
                         sys.voltage, sys.current, sys.soc, sys.packCount);
                    if (sendCommand(PaceProto::CMD_BALANCE, k0101, 2)) {
                        state = ST_WAIT_BAL;
                        stateStartMs = millis();
                    } else {
                        applyData(millis());
                        finishCycle(millis());
                    }
                    break;

                case ST_WAIT_BAL:
                    if (!typeIs(f.type, PaceProto::CMD_BALANCE)) break;
                    if (!PaceProto::parseBalance(f.payload, f.payloadLen, bal)) {
                        LOGLN("[Pace] >>> BALANCE rejected");
                        break;
                    }
                    haveBal = true;
                    applyData(millis());
                    finishCycle(millis());
                    break;

                default:
                    break;
            }
        }
    }

    void applyData(uint32_t now) {
        if (!haveSys && !havePack) return;

        // Master reports system totals; a non-master pack reports its own
        // values in PACK_INFO.
        const bool useSys = haveSys && sys.packCount > 0;
        BmsData nd;
        nd.name = data.name;
        nd.address = data.address;
        nd.protocolId = "pace";
        if (useSys) {
            nd.voltage = sys.voltage;
            nd.current = sys.current;
            nd.capacityRemaining = sys.capacityRemaining;
            nd.designCapacity = sys.designCapacity;
            int soc = (int)(sys.soc + 0.5f);
            if (soc < 0) soc = 0;
            if (soc > 100) soc = 100;
            nd.soc = soc;
            nd.cycleCount = sys.cycleCount;
        } else if (havePack) {
            nd.voltage = pack.voltage;
            nd.current = pack.current;
            nd.capacityRemaining = pack.capacityRemaining;
            nd.designCapacity = pack.designCapacity;
            int soc = (int)(pack.soc + 0.5f);
            if (soc < 0) soc = 0;
            if (soc > 100) soc = 100;
            nd.soc = soc;
            nd.cycleCount = pack.cycleCount;
        }

        if (haveSys && sys.hasTemps) {
            nd.temperature = sys.maxCellTemp;
            nd.temperature2 = sys.minCellTemp;
        } else if (cells.tempCount > 0) {
            nd.temperature = cells.temperatures[0];
            nd.temperature2 = (cells.tempCount > 1) ? cells.temperatures[1] : 0.0f;
        }

        int n = haveCells ? cells.numCells : 0;
        if (n > BMS_MAX_CELLS) n = BMS_MAX_CELLS;
        nd.numCells = n;
        float sum = 0.0f, vmin = 1000.0f, vmax = 0.0f;
        for (int i = 0; i < n; i++) {
            nd.cellVoltages[i] = cells.cellVoltages[i];
            sum += cells.cellVoltages[i];
            if (cells.cellVoltages[i] < vmin) vmin = cells.cellVoltages[i];
            if (cells.cellVoltages[i] > vmax) vmax = cells.cellVoltages[i];
        }
        nd.avgCellVoltage = (n > 0) ? (sum / (float)n) : 0.0f;
        nd.deltaCellVoltage = (n > 0) ? (vmax - vmin) : 0.0f;

        nd.balancingActive = haveBal && bal.mask != 0;
        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            nd.balancing[i] = (i < n) ? (((bal.mask >> i) & 1U) != 0) : false;
        }
        nd.chargeFet = false;
        nd.dischargeFet = false;

        nd.valid = true;
        nd.lastUpdateMs = now;
        time_t nowEpoch = time(nullptr);
        nd.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
        data = nd;
        lastDataMs = now;
        newData = true;
        LOGF("[Pace] >>> data valid (V=%.2f I=%.2f SOC=%u%% cells=%d)\n",
             nd.voltage, nd.current, (unsigned)nd.soc, nd.numCells);
    }

    PaceProto::Parser parser;
    PaceProto::SysData sys;
    PaceProto::PackData pack;
    PaceProto::CellData cells;
    PaceProto::BalanceData bal;
    BmsData data;
    State state = ST_IDLE;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t queryIntervalMs = 30000;
    bool havePack = false;
    bool haveCells = false;
    bool haveSys = false;
    bool haveBal = false;
    bool newData = false;
};
