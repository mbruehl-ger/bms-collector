#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "DalyProtocol.h"
#include "../../core/Log.h"
#include <Arduino.h>
#include <math.h>

/**
 * Daly Smart BMS driver (D2 / X81 Modbus-over-BLE) — non-blocking state machine.
 *
 * Probe: send D2 read of 62 registers from 0x0000. If the BMS answers with
 * slave id 0xD2, stay in D2 mode. Otherwise fall back to X81 (request id 0x81,
 * response id 0x51) and read the two register blocks.
 *
 * BLE GATT is 0xFFF0/0xFFF1/0xFFF2 on older firmware; newer boards expose
 * 0xFF00/0xFF01/0xFF02 (handled by BleTransport's alternate service).
 *
 * Protocol reference: patman15/aiobmsble (Apache-2.0), fl4p/batmon-ha (MIT).
 * See THIRD_PARTY_NOTICES.md and licenses/.
 */
class DalyDriver : public BmsDriver {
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
        ble.connectAsync(mac, BleTransport::kProtoDaly);
        data.reset();
        data.protocolId = "daly";
        data.address = mac;
        data.name = keepName;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;
        newData = false;
        rxLen = 0;
        frameReady = false;
        frameLen = 0;
        frameAddr = 0;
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

            case ST_WAIT_D2:
                if (!ble.isConnected()) break;
                processRx();
                if (frameReady) {
                    if (frameAddr == DalyProto::ADDR_D2 && frameLen == 129) {
                        const uint8_t* payload = frame + 3;
                        DalyProto::Data d;
                        if (DalyProto::decodeD2(payload, 124, d)) {
                            mode = MODE_D2;
                            applyData(d, now);
                            LOGF("[Daly] >>> D2 OK (V=%.2f I=%.2f SOC=%.1f%% cells=%d, %s)\n",
                                 d.voltage, d.current, d.soc, d.numCells,
                                 d.problemCode ? "ALARM" : "ok");
                            finishCycle(now);
                            break;
                        }
                        LOGLN("[Daly] >>> D2 frame rejected (implausible)");
                        finishCycle(now);
                    } else {
                        // Unexpected response (e.g. X81 replying 0x51) – try X81 next.
                        frameReady = false;
                    }
                } else if (now - stateStartMs > 1600) {
                    if (mode == MODE_UNKNOWN) {
                        LOGLN("[Daly] >>> no D2 reply, probing X81");
                        if (sendRead(DalyProto::ADDR_X81, 0x0000, 0x0040)) {
                            mode = MODE_X81;
                            rxLen = 0;
                            frameReady = false;
                            state = ST_WAIT_X81_1;
                            stateStartMs = now;
                        } else {
                            finishCycle(now);
                        }
                    } else {
                        LOGLN("[Daly] >>> D2 TIMEOUT");
                        finishCycle(now);
                    }
                }
                break;

            case ST_WAIT_X81_1:
                if (!ble.isConnected()) break;
                processRx();
                if (frameReady) {
                    if (frameAddr == DalyProto::RESP_X81 && frameLen == 133) {
                        memcpy(x81a, frame + 3, 128);
                        x81aLen = 128;
                        frameReady = false;
                        if (sendRead(DalyProto::ADDR_X81, 0x0041, 0x003E)) {
                            rxLen = 0;
                            state = ST_WAIT_X81_2;
                            stateStartMs = now;
                        } else {
                            finishCycle(now);
                        }
                    } else {
                        frameReady = false;
                    }
                } else if (now - stateStartMs > 2000) {
                    LOGLN("[Daly] >>> X81 block1 TIMEOUT");
                    finishCycle(now);
                }
                break;

            case ST_WAIT_X81_2:
                if (!ble.isConnected()) break;
                processRx();
                if (frameReady) {
                    if (frameAddr == DalyProto::RESP_X81 && frameLen == 129) {
                        DalyProto::Data d;
                        if (DalyProto::decodeX81(x81a, 128, frame + 3, 124, d)) {
                            mode = MODE_X81;
                            applyData(d, now);
                            LOGF("[Daly] >>> X81 OK (V=%.2f I=%.2f SOC=%.1f%% cells=%d, %s)\n",
                                 d.voltage, d.current, d.soc, d.numCells,
                                 d.problemCode ? "ALARM" : "ok");
                            finishCycle(now);
                            break;
                        }
                        LOGLN("[Daly] >>> X81 frame rejected (implausible)");
                        finishCycle(now);
                    } else {
                        frameReady = false;
                    }
                } else if (now - stateStartMs > 2000) {
                    LOGLN("[Daly] >>> X81 block2 TIMEOUT");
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
    String getProtocolId() override { return "daly"; }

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
        ST_WAIT_D2,
        ST_WAIT_X81_1,
        ST_WAIT_X81_2
    };
    enum Mode : uint8_t { MODE_UNKNOWN, MODE_D2, MODE_X81 };

    void startCycle(uint32_t now) {
        rxLen = 0;
        frameReady = false;
        if (mode == MODE_X81) {
            if (!sendRead(DalyProto::ADDR_X81, 0x0000, 0x0040)) {
                finishCycle(now);
                return;
            }
            state = ST_WAIT_X81_1;
        } else {
            if (!sendRead(DalyProto::ADDR_D2, 0x0000, 0x003E)) {
                finishCycle(now);
                return;
            }
            state = ST_WAIT_D2;
        }
        stateStartMs = now;
    }

    void finishCycle(uint32_t now) {
        state = ST_IDLE;
        nextQueryMs = now + queryIntervalMs;
    }

    bool sendRead(uint8_t addr, uint16_t start, uint16_t count) {
        uint8_t req[8];
        int n = DalyProto::buildRead(addr, start, count, req, sizeof(req));
        if (n != 8) return false;
        if (ble.write(req, 8) > 0) return true;
        LOGLN("[Daly] >>> write failed");
        return false;
    }

    void processRx() {
        while (ble.available() > 0) {
            int b = ble.read();
            if (b < 0) break;
            if (rxLen >= (int)sizeof(rx)) {
                memmove(rx, rx + 1, sizeof(rx) - 1);
                rxLen = (int)sizeof(rx) - 1;
            }
            rx[rxLen++] = (uint8_t)b;
        }
        frameReady = false;
        while (rxLen > 0) {
            while (rxLen > 0 && rx[0] != DalyProto::ADDR_D2 &&
                   rx[0] != DalyProto::RESP_X81) {
                memmove(rx, rx + 1, (size_t)(rxLen - 1));
                rxLen--;
            }
            if (rxLen < 5) return;
            if (rx[1] != DalyProto::FUNC_READ) {
                memmove(rx, rx + 1, (size_t)(rxLen - 1));
                rxLen--;
                continue;
            }
            int payload = rx[2];
            if (payload != 124 && payload != 128) {
                memmove(rx, rx + 1, (size_t)(rxLen - 1));
                rxLen--;
                continue;
            }
            int total = 5 + payload;
            if (rxLen < total) return;
            const uint8_t* p = nullptr;
            if (!DalyProto::parseReadResponse(rx, total, rx[0], payload, &p)) {
                memmove(rx, rx + 1, (size_t)(rxLen - 1));
                rxLen--;
                continue;
            }
            frameAddr = rx[0];
            frameLen = total;
            memcpy(frame, rx, (size_t)total);
            memmove(rx, rx + total, (size_t)(rxLen - total));
            rxLen -= total;
            frameReady = true;
            return;
        }
    }

    void applyData(const DalyProto::Data& d, uint32_t now) {
        BmsData nd;
        nd.name = data.name;
        nd.address = data.address;
        nd.protocolId = "daly";
        nd.voltage = d.voltage;
        nd.current = d.current;
        int soc = (int)(d.soc + 0.5f);
        if (soc < 0) soc = 0;
        if (soc > 100) soc = 100;
        nd.soc = soc;
        nd.capacityRemaining = d.capacityRemaining;
        nd.designCapacity = 0.0f; // Daly D2/X81 base block has no design capacity
        nd.cycleCount = d.cycleCount;
        nd.temperature = (d.tempCount > 0) ? d.temperatures[0] : 0.0f;
        nd.temperature2 = (d.tempCount > 1) ? d.temperatures[1] : 0.0f;

        int n = d.numCells;
        if (n > BMS_MAX_CELLS) n = BMS_MAX_CELLS;
        nd.numCells = n;
        float sum = 0.0f, vmin = 1000.0f, vmax = 0.0f;
        for (int i = 0; i < n; i++) {
            nd.cellVoltages[i] = d.cellVoltages[i];
            sum += d.cellVoltages[i];
            if (d.cellVoltages[i] < vmin) vmin = d.cellVoltages[i];
            if (d.cellVoltages[i] > vmax) vmax = d.cellVoltages[i];
        }
        nd.avgCellVoltage = (n > 0) ? (sum / (float)n) : 0.0f;
        nd.deltaCellVoltage = (n > 0) ? (vmax - vmin) : 0.0f;
        nd.balancingActive = d.balancingMask != 0;
        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            nd.balancing[i] = false; // Daly reports a single balancing flag, not per cell
        }

        nd.chargeFet = d.chargeFet;
        nd.dischargeFet = d.dischargeFet;

        // 0x98 alarm bytes (normalized in DalyProto::Data::alarm)
        const uint8_t* a = d.alarm;
        BmsProtection p{};
        p.cellOverVoltage = (a[0] & 0x03) != 0;
        p.cellUnderVoltage = (a[0] & 0x0C) != 0;
        p.packOverVoltage = (a[0] & 0x30) != 0;
        p.packUnderVoltage = (a[0] & 0xC0) != 0;
        p.chargeOverTemp = (a[1] & 0x03) != 0;
        p.chargeUnderTemp = (a[1] & 0x0C) != 0;
        p.dischargeOverTemp = (a[1] & 0x30) != 0;
        p.dischargeUnderTemp = (a[1] & 0xC0) != 0;
        p.chargeOverCurrent = (a[2] & 0x03) != 0;
        p.dischargeOverCurrent = (a[2] & 0x0C) != 0;
        p.overTemperature = (a[4] & 0x03) != 0;
        p.chargingFault = (a[4] & 0x50) != 0 || (a[4] & 0x40) != 0;
        p.dischargingFault = (a[4] & 0xA0) != 0;
        p.afeError = (a[5] & 0x01) != 0;
        p.cellDetectionFailed = (a[5] & 0x02) != 0;
        p.shortCircuit = (a[6] & 0x04) != 0 || (a[6] & 0x40) != 0;
        p.commError = (a[5] & 0xC0) != 0 || (a[6] & 0x30) != 0 || (a[7] & 0x01) != 0;
        p.softwareLock = (a[6] & 0x08) != 0;
        if ((d.problemCode != 0 || a[0] || a[1] || a[2] || a[3] ||
             a[4] || a[5] || a[6] || a[7]) && !p.anyActive()) {
            p.softwareLock = true;
        }
        nd.protection = p;

        nd.valid = true;
        nd.lastUpdateMs = now;
        time_t nowEpoch = time(nullptr);
        nd.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
        data = nd;
        lastDataMs = now;
        newData = true;
    }

    BmsData data;
    State state = ST_IDLE;
    Mode mode = MODE_UNKNOWN;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t queryIntervalMs = 30000;
    bool newData = false;
    uint8_t rx[300]{};
    int rxLen = 0;
    uint8_t frame[140]{};
    int frameLen = 0;
    uint8_t frameAddr = 0;
    bool frameReady = false;
    uint8_t x81a[128]{};
    int x81aLen = 0;
};
