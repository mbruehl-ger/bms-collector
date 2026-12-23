#pragma once
#include "../BmsDriver.h"
#include "../BleTransport.h"
#include "JbdProtocol.h"
#include "../../core/Log.h"
#include <Arduino.h>

/**
 * JBD BMS driver — non-blocking protocol state machine.
 * Uses the global BleTransport singleton.
 *
 * Query sequence per poll cycle:
 *   1. Send READ 0x03 (Basic System Info)
 *   2. Wait for response (timeout 2s)
 *   3. Send READ 0x04 (Cell Voltages)
 *   4. Wait for response (timeout 2s)
 *   5. Data ready → IDLE until next query interval
 *
 * Protocol details cross-checked against syssi/esphome-jbd-bms (Apache-2.0).
 * See THIRD_PARTY_NOTICES.md and licenses/.
 */
class JbdDriver : public BmsDriver {
public:
    // --- BmsDriver interface ---

    bool connect(NimBLEAdvertisedDevice* device) override {
        if (device) {
            std::string macStd = device->getAddress().toString();
            String mac(macStd.c_str());
            connectByMac(mac);
        }
        return true;
    }

    void connectByMac(const String& mac) override {
        ble.connectAsync(mac, BleTransport::kProtoJbd);
        data.reset();
        data.address = mac;
        state = ST_IDLE;
        stateStartMs = millis();
        lastDataMs = 0;
        nextQueryMs = 0;      // every new connection starts querying immediately
        readyAtMs = 0;
        got03 = false;
        got04 = false;
        newData = false;
        queryAttempts = 0;
        parser.reset();
        authParser.reset();
        rxRoute = 0;
        authProbed = false;
        authPwdIdx = 0;
        randomByte = 0;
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
                if (ble.isConnected() && (nextQueryMs == 0 || (int32_t)(now - nextQueryMs) >= 0)) {
                    // Old JBD BLE modules (e.g. SP04S028/SP04S034) drop writes
                    // sent right after CCCD subscribe. The official app waits
                    // ~500 ms after subscribing and authenticates (FF AA) before
                    // sending any DD query.
                    if (readyAtMs == 0) { readyAtMs = now; break; }
                    if (now - readyAtMs < 500) break;
                    if (!authProbed) {
                        startAuthProbe();
                    } else {
                        LOGF("[JBD] >>> startQuery (0x03+0x04)\n");
                        startQuery();
                    }
                }
                break;

            case ST_SENDING_03: {
                uint8_t frame[7];
                JbdProto::buildReadFrame(JBD_REG_BASIC_INFO, frame);
                if (ble.write(frame, 7) > 0) {
                    state = ST_AWAITING_03;
                    stateStartMs = now;
                } else if (now - stateStartMs > 3000) {
                    LOGLN("[JBD] >>> send 0x03 TIMEOUT");
                    handleTimeout();
                }
                break;
            }

            case ST_AWAITING_03:
                processRx();
                if (got03) {
                    LOGLN("[JBD] >>> 0x03 OK, sending 0x04");
                    got03 = false;
                    state = ST_SENDING_04;
                    stateStartMs = now;
                } else if (now - stateStartMs > 2000) {
                    if (queryAttempts < 3) {
                        queryAttempts++;
                        LOGF("[JBD] >>> 0x03 TIMEOUT, retry %u/3\n", (unsigned)queryAttempts);
                        parser.reset();
                        authParser.reset();
                        rxRoute = 0;
                        got03 = false;
                        state = ST_SENDING_03;
                        stateStartMs = now;
                    } else {
                        LOGLN("[JBD] >>> 0x03 TIMEOUT (no response)");
                        handleTimeout();
                    }
                }
                break;

            case ST_SENDING_04: {
                uint8_t frame[7];
                JbdProto::buildReadFrame(JBD_REG_CELL_VOLTAGES, frame);
                if (ble.write(frame, 7) > 0) {
                    state = ST_AWAITING_04;
                    stateStartMs = now;
                } else if (now - stateStartMs > 3000) {
                    LOGLN("[JBD] >>> send 0x04 TIMEOUT");
                    handleTimeout();
                }
                break;
            }

            case ST_AWAITING_04:
                processRx();
                if (got04) {
                    LOGF("[JBD] >>> 0x04 OK, data valid (V=%.2f, SOC=%u%%)\n",
                        data.voltage, (unsigned)data.soc);
                    got04 = false;
                    data.valid = true;
                    data.lastUpdateMs = now;
                    time_t nowEpoch = time(nullptr);
                    data.lastUpdateEpoch = (nowEpoch > 1600000000) ? (uint32_t)nowEpoch : 0;
                    lastDataMs = now;
                    newData = true;
                    state = ST_IDLE;
                    nextQueryMs = now + queryIntervalMs;
                } else if (now - stateStartMs > 2000) {
                    LOGLN("[JBD] >>> 0x04 TIMEOUT (no response)");
                    handleTimeout();
                }
                break;

            case ST_AUTH_SEND_APPKEY: {
                uint8_t frame[22];
                size_t n = JbdAuthProto::buildAppKeyFrame(frame);
                if (ble.write(frame, n) > 0) {
                    LOGLN("[JBD] >>> AUTH send app-key");
                    state = ST_AUTH_WAIT_APPKEY;
                    stateStartMs = now;
                } else if (now - stateStartMs > 3000) {
                    authFail("app-key write failed");
                }
                break;
            }
            case ST_AUTH_WAIT_APPKEY:
                processRx();
                if (state == ST_AUTH_WAIT_APPKEY && now - stateStartMs > kAuthStepTimeoutMs)
                    authFallback("app-key timeout");
                break;

            case ST_AUTH_SEND_RANDOM_USER:
            case ST_AUTH_SEND_RANDOM_ROOT: {
                uint8_t frame[8];
                size_t n = JbdAuthProto::buildGetRandomFrame(frame);
                if (ble.write(frame, n) > 0) {
                    bool user = (state == ST_AUTH_SEND_RANDOM_USER);
                    LOGF("[JBD] >>> AUTH send random request (%s)\n", user ? "user" : "root");
                    state = user ? ST_AUTH_WAIT_RANDOM_USER : ST_AUTH_WAIT_RANDOM_ROOT;
                    stateStartMs = now;
                } else if (now - stateStartMs > 3000) {
                    authFail("random request write failed");
                }
                break;
            }
            case ST_AUTH_WAIT_RANDOM_USER:
            case ST_AUTH_WAIT_RANDOM_ROOT:
                processRx();
                if ((state == ST_AUTH_WAIT_RANDOM_USER || state == ST_AUTH_WAIT_RANDOM_ROOT) &&
                    now - stateStartMs > kAuthStepTimeoutMs)
                    authFail("random request timeout");
                break;

            case ST_AUTH_SEND_PWD: {
                uint8_t mac[6] = {};
                parseMacBytes(data.address, mac);
                static const char* const kPasswords[] = {"123456", "123123", "000000"};
                uint8_t frame[16];
                size_t n = JbdAuthProto::buildUserPasswordFrame(
                    frame, mac, kPasswords[authPwdIdx], randomByte);
                if (ble.write(frame, n) > 0) {
                    LOGF("[JBD] >>> AUTH send user password candidate %u/3\n",
                         (unsigned)(authPwdIdx + 1));
                    state = ST_AUTH_WAIT_PWD;
                    stateStartMs = now;
                } else if (now - stateStartMs > 3000) {
                    authFail("password write failed");
                }
                break;
            }
            case ST_AUTH_WAIT_PWD:
                processRx();
                if (state == ST_AUTH_WAIT_PWD && now - stateStartMs > kAuthStepTimeoutMs)
                    authFail("password response timeout");
                break;

            case ST_AUTH_SEND_ROOTPWD: {
                uint8_t mac[6] = {};
                parseMacBytes(data.address, mac);
                uint8_t frame[24];
                size_t n = JbdAuthProto::buildRootPasswordFrame(frame, mac, randomByte);
                if (ble.write(frame, n) > 0) {
                    LOGLN("[JBD] >>> AUTH send root password");
                    state = ST_AUTH_WAIT_ROOTPWD;
                    stateStartMs = now;
                } else if (now - stateStartMs > 3000) {
                    authFail("root password write failed");
                }
                break;
            }
            case ST_AUTH_WAIT_ROOTPWD:
                processRx();
                if (state == ST_AUTH_WAIT_ROOTPWD && now - stateStartMs > kAuthStepTimeoutMs)
                    authFail("root password timeout");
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
    String getProtocolId() override { return "jbd"; }

    bool isTimeout() override {
        return lastDataMs > 0 && (millis() - lastDataMs) > queryIntervalMs * 2;
    }

    uint32_t timeSinceLastData() override {
        return lastDataMs ? (millis() - lastDataMs) : 0;
    }

    String getServiceUUID() override { return JBD_BLE_SERVICE_UUID; }

    void setQueryInterval(uint32_t ms) override {
        queryIntervalMs = (ms < 1000) ? 1000 : ms;
    }
    void setName(const String& n) override { data.name = n; }

private:
    enum State : uint8_t {
        ST_IDLE,
        ST_SENDING_03,
        ST_AWAITING_03,
        ST_SENDING_04,
        ST_AWAITING_04,
        ST_AUTH_SEND_APPKEY,
        ST_AUTH_WAIT_APPKEY,
        ST_AUTH_SEND_RANDOM_USER,
        ST_AUTH_WAIT_RANDOM_USER,
        ST_AUTH_SEND_PWD,
        ST_AUTH_WAIT_PWD,
        ST_AUTH_SEND_RANDOM_ROOT,
        ST_AUTH_WAIT_RANDOM_ROOT,
        ST_AUTH_SEND_ROOTPWD,
        ST_AUTH_WAIT_ROOTPWD
    };

    static const uint8_t kAuthPwdCount = 3;
    static constexpr uint32_t kAuthStepTimeoutMs = 1500;

    void startQuery() {
        state = ST_SENDING_03;
        stateStartMs = millis();
        got03 = false;
        got04 = false;
        queryAttempts = 0;
        parser.reset();
        authParser.reset();
        rxRoute = 0;
    }

    void handleTimeout() {
        state = ST_IDLE;
        parser.reset();
        authParser.reset();
        rxRoute = 0;
        // Do NOT update lastDataMs here — it tracks successful data only.
        nextQueryMs = millis() + queryIntervalMs;
    }

    void startAuthProbe() {
        authProbed = true;
        authPwdIdx = 0;
        randomByte = 0;
        parser.reset();
        authParser.reset();
        rxRoute = 0;
        LOGLN("[JBD] >>> AUTH probe start (app-key)");
        state = ST_AUTH_SEND_APPKEY;
        stateStartMs = millis();
    }

    void authSuccess() {
        LOGLN("[JBD] >>> AUTH OK, authenticated");
        parser.reset();
        authParser.reset();
        rxRoute = 0;
        got03 = false;
        got04 = false;
        queryAttempts = 0;
        state = ST_SENDING_03;
        stateStartMs = millis();
    }

    void authFail(const char* reason) {
        LOGF("[JBD] >>> AUTH FAILED: %s\n", reason);
        handleTimeout();
    }

    // Some (newer) JBD modules do not implement the FF AA handshake and
    // answer plain DD queries directly; fall back to the normal query path.
    void authFallback(const char* reason) {
        LOGF("[JBD] >>> AUTH not available (%s), falling back to plain query\n", reason);
        parser.reset();
        authParser.reset();
        rxRoute = 0;
        got03 = false;
        got04 = false;
        state = ST_SENDING_03;
        stateStartMs = millis();
    }

    void handleAuthFrame(uint8_t cmd, const uint8_t* d, uint8_t len) {
        if (len < 1) {
            LOGF("[JBD] >>> AUTH frame without status (cmd=0x%02X)\n", cmd);
            return;
        }
        uint8_t status = d[0];
        switch (state) {
            case ST_AUTH_WAIT_APPKEY:
                if (cmd != JBD_AUTH_CMD_APP_KEY) break;
                LOGF("[JBD] >>> AUTH app-key status=0x%02X\n", status);
                if (status == 0x00) {
                    state = ST_AUTH_SEND_RANDOM_USER;
                } else if (status == 0x02) {
                    authSuccess();
                } else if (status == 0x01) {
                    authFallback("app-key rejected");
                } else {
                    authFail("app-key rejected");
                }
                break;

            case ST_AUTH_WAIT_RANDOM_USER:
                if (cmd != JBD_AUTH_CMD_GET_RAND) break;
                randomByte = status;
                LOGF("[JBD] >>> AUTH random=0x%02X\n", randomByte);
                state = ST_AUTH_SEND_PWD;
                break;

            case ST_AUTH_WAIT_PWD:
                if (cmd != JBD_AUTH_CMD_PASSWORD) break;
                if (status == 0x00) {
                    LOGLN("[JBD] >>> AUTH user password accepted");
                    state = ST_AUTH_SEND_RANDOM_ROOT;
                } else {
                    LOGF("[JBD] >>> AUTH user password rejected (candidate %u/%u)\n",
                         (unsigned)(authPwdIdx + 1), (unsigned)kAuthPwdCount);
                    authPwdIdx++;
                    if (authPwdIdx < kAuthPwdCount) {
                        LOGF("[JBD] >>> AUTH retry with candidate %u\n",
                             (unsigned)(authPwdIdx + 1));
                        state = ST_AUTH_SEND_APPKEY;
                    } else {
                        authFail("all password candidates rejected");
                    }
                }
                break;

            case ST_AUTH_WAIT_RANDOM_ROOT:
                if (cmd != JBD_AUTH_CMD_GET_RAND) break;
                randomByte = status;
                LOGF("[JBD] >>> AUTH root random=0x%02X\n", randomByte);
                state = ST_AUTH_SEND_ROOTPWD;
                break;

            case ST_AUTH_WAIT_ROOTPWD:
                if (cmd != JBD_AUTH_CMD_ROOT_PWD) break;
                if (status == 0x00) {
                    LOGLN("[JBD] >>> AUTH root password accepted");
                    authSuccess();
                } else {
                    authFail("root password rejected");
                }
                break;

            default:
                LOGF("[JBD] >>> AUTH unexpected frame cmd=0x%02X\n", cmd);
                break;
        }
        if (state >= ST_AUTH_SEND_APPKEY && state <= ST_AUTH_WAIT_ROOTPWD) {
            stateStartMs = millis();
        }
    }

    void processRx() {
        while (ble.available() > 0) {
            int bi = ble.read();
            if (bi < 0) break;
            uint8_t b = (uint8_t)bi;
            if (rxRoute == 0) {
                if (b == JBD_START_BYTE) {
                    rxRoute = 1;
                    parser.reset();
                    parser.feed(b);
                } else if (b == JBD_AUTH_START) {
                    rxRoute = 2;
                    authParser.reset();
                    authParser.feed(b);
                }
            } else if (rxRoute == 1) {
                if (parser.feed(b)) {
                    if (parser.isResponse) {
                        if (parser.addr == JBD_REG_BASIC_INFO) {
                            if (parseBasicInfo()) got03 = true;
                        } else if (parser.addr == JBD_REG_CELL_VOLTAGES) {
                            if (parseCellVoltages()) got04 = true;
                        }
                    }
                    parser.reset();
                    rxRoute = 0;
                } else if (parser.state == JbdProto::RX_WAIT_START) {
                    rxRoute = 0;
                }
            } else {
                if (authParser.feed(b)) {
                    if (authParser.crcOk)
                        handleAuthFrame(authParser.cmd, authParser.data, authParser.len);
                    authParser.reset();
                    rxRoute = 0;
                } else if (authParser.state == JbdAuthProto::ARX_WAIT_START) {
                    rxRoute = 0;
                }
            }
        }
    }

    static int hexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    static bool parseMacBytes(const String& mac, uint8_t out[6]) {
        const char* p = mac.c_str();
        int idx = 0;
        while (*p && idx < 6) {
            int hi = hexVal(*p++);
            if (hi < 0) continue;
            if (!*p) return false;
            int lo = hexVal(*p++);
            if (lo < 0) return false;
            out[idx++] = (uint8_t)((hi << 4) | lo);
        }
        return idx == 6;
    }

    bool parseBasicInfo() {
        const uint8_t* d = parser.data;
        int len = parser.len;

        // Minimum frame: bytes 0..22 (num NTCs). Temperature needs 25 bytes.
        if (len < 23) {
            LOGF("[JBD] >>> 0x03 frame too short (%d bytes, need >= 23)\n", len);
            return false;
        }

#if BMS_DEBUG_RAW
        LOGF("[JBD] >>> 0x03 RAW (%d bytes): ", len);
        for (int i = 0; i < len && i < 24; i++) LOGF("%02x ", d[i]);
        LOGF("\n");
#endif

        data.voltage = rU16(d, 0) * 0.01f;
        data.current = JbdProto::s16BE(d, 2) * 0.01f;
        data.capacityRemaining = rU16(d, 4) * 0.01f;
        data.designCapacity = rU16(d, 6) * 0.01f;
        data.cycleCount = rU16(d, 8);

        uint32_t bal = (uint32_t)rU16(d, 12) | ((uint32_t)rU16(d, 14) << 16);
        uint16_t prot = rU16(d, 16);
        data.soc = d[19];
        uint8_t mos = d[20];
        int nc = d[21];
        data.numCells = (nc > BMS_MAX_CELLS) ? BMS_MAX_CELLS : nc;
        uint8_t nNtc = d[22];

        for (int i = 0; i < BMS_MAX_CELLS; i++)
            data.balancing[i] = (i < data.numCells) ? ((bal >> i) & 1) : false;

        data.protection.cellOverVoltage      = prot & (1 << 0);
        data.protection.cellUnderVoltage     = prot & (1 << 1);
        data.protection.packOverVoltage      = prot & (1 << 2);
        data.protection.packUnderVoltage     = prot & (1 << 3);
        data.protection.chargeOverTemp       = prot & (1 << 4);
        data.protection.chargeUnderTemp      = prot & (1 << 5);
        data.protection.dischargeOverTemp    = prot & (1 << 6);
        data.protection.dischargeUnderTemp   = prot & (1 << 7);
        data.protection.chargeOverCurrent    = prot & (1 << 8);
        data.protection.dischargeOverCurrent = prot & (1 << 9);
        data.protection.shortCircuit         = prot & (1 << 10);
        data.protection.afeError             = prot & (1 << 11);
        data.protection.softwareLock         = prot & (1 << 12);

        data.chargeFet    = mos & 1;
        data.dischargeFet = (mos >> 1) & 1;

        if (nNtc > 0 && len >= 25) {
            data.temperature = JbdProto::u16BE(d, 23) * 0.1f - 273.15f;
        } else {
            data.temperature = 0.0f;
        }
        return true;
    }

    bool parseCellVoltages() {
        const uint8_t* d = parser.data;
        int len = parser.len;

#if BMS_DEBUG_RAW
        LOGF("[JBD] >>> 0x04 RAW (%d bytes): ", len);
        for (int i = 0; i < len && i < 12; i++) LOGF("%02x ", d[i]);
        LOGF("\n");
#endif

        int n = len / 2;
        if (n > BMS_MAX_CELLS) n = BMS_MAX_CELLS;
        if (n <= 0) {
            LOGF("[JBD] >>> 0x04 frame without cell data (%d bytes)\n", len);
            return false;
        }
        for (int i = 0; i < BMS_MAX_CELLS; i++) {
            if (i < n) {
                data.cellVoltages[i] = rU16(d, i * 2) * 0.001f;
            } else {
                data.cellVoltages[i] = 0.0f;
                data.balancing[i] = false;
            }
        }
        // The actual number of cells in 0x04 is authoritative.
        data.numCells = n;
        return true;
    }

    static uint16_t rU16(const uint8_t* p, int off) {
        return JbdProto::u16BE(p, off);  // big-endian (MSB first)
    }

    JbdProto::RxParser parser;
    JbdAuthProto::RxParser authParser;
    BmsData data;
    State state = ST_IDLE;
    uint32_t stateStartMs = 0;
    uint32_t lastDataMs = 0;
    uint32_t nextQueryMs = 0;
    uint32_t readyAtMs = 0;
    uint32_t queryIntervalMs = 30000;
    bool got03 = false;
    bool got04 = false;
    bool newData = false;
    uint8_t rxRoute = 0;          // 0=search, 1=DD frame, 2=FF AA auth frame
    bool authProbed = false;
    uint8_t queryAttempts = 0;
    uint8_t authPwdIdx = 0;
    uint8_t randomByte = 0;
};
