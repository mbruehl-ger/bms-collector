#pragma once
#include <stdint.h>
#include <string.h>

/**
 * Daly Smart BMS protocol helpers.
 *
 * Supports both Modbus-over-BLE dialects used by Daly / JHB / LC / Bulltron
 * battery packs:
 *   - D2 (slave id 0xD2): one 62-register block at 0x0000 (124 bytes)
 *   - X81 (request id 0x81, response id 0x51): block at 0x0000 (64 regs) +
 *     block at 0x0041 (62 regs)
 *
 * Framing is standard Modbus RTU: <id><03><bytecount><data><crc16-lo><crc16-hi>.
 * Reference: aiobmsble daly_bms (Apache-2.0, Copyright (c) 2024-present
 * Patrick Loschmidt), batmon-ha doc/dev/DALY_PROTOCOL.md (MIT, Copyright
 * (c) 2024 Fabian Schlieper). See THIRD_PARTY_NOTICES.md and licenses/.
 */
namespace DalyProto {

constexpr uint8_t ADDR_D2 = 0xD2;
constexpr uint8_t ADDR_X81 = 0x81;
constexpr uint8_t RESP_X81 = 0x51;
constexpr uint8_t FUNC_READ = 0x03;
constexpr uint8_t FUNC_WRITE_SINGLE = 0x06;

constexpr int MAX_CELLS = 48;
constexpr int MAX_TEMPS = 8;

inline uint16_t u16BE(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

inline uint16_t crc16Modbus(const uint8_t* data, int len) {
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 1) crc = (uint16_t)((crc >> 1) ^ 0xA001);
            else crc >>= 1;
        }
    }
    return crc;
}

/** Build a Modbus read-holding-registers request (8 bytes). */
inline int buildRead(uint8_t addr, uint16_t start, uint16_t count,
                     uint8_t* out, int outCap) {
    if (!out || outCap < 8) return 0;
    out[0] = addr;
    out[1] = FUNC_READ;
    out[2] = (uint8_t)(start >> 8);
    out[3] = (uint8_t)(start & 0xFF);
    out[4] = (uint8_t)(count >> 8);
    out[5] = (uint8_t)(count & 0xFF);
    uint16_t crc = crc16Modbus(out, 6);
    out[6] = (uint8_t)(crc & 0xFF);
    out[7] = (uint8_t)(crc >> 8);
    return 8;
}

/** Build a Modbus write-single-register request (8 bytes). */
inline int buildWriteSingle(uint8_t addr, uint16_t reg, uint16_t value,
                            uint8_t* out, int outCap) {
    if (!out || outCap < 8) return 0;
    out[0] = addr;
    out[1] = FUNC_WRITE_SINGLE;
    out[2] = (uint8_t)(reg >> 8);
    out[3] = (uint8_t)(reg & 0xFF);
    out[4] = (uint8_t)(value >> 8);
    out[5] = (uint8_t)(value & 0xFF);
    uint16_t crc = crc16Modbus(out, 6);
    out[6] = (uint8_t)(crc & 0xFF);
    out[7] = (uint8_t)(crc >> 8);
    return 8;
}

/**
 * Validate a Modbus read response and return a pointer to the payload.
 * frame = <respAddr><03><byteCount><payload...><crcLo><crcHi>
 * expectedPayload = required byte count, or -1 for any consistent length.
 */
inline bool parseReadResponse(const uint8_t* frame, int len, uint8_t respAddr,
                              int expectedPayload, const uint8_t** payload) {
    if (!frame || !payload || len < 5) return false;
    if (frame[0] != respAddr || frame[1] != FUNC_READ) return false;
    int byteCount = frame[2];
    if (byteCount != len - 5) return false;
    if (expectedPayload >= 0 && byteCount != expectedPayload) return false;
    uint16_t got = (uint16_t)(frame[len - 2] | ((uint16_t)frame[len - 1] << 8));
    uint16_t calc = crc16Modbus(frame, len - 2);
    if (got != calc) return false;
    *payload = frame + 3;
    return true;
}

struct Data {
    float voltage = 0.0f;            // V
    float current = 0.0f;            // A (+ charging)
    float soc = 0.0f;                // %
    float capacityRemaining = 0.0f;  // Ah
    float deltaCellVoltage = 0.0f;   // V
    int cycleCount = 0;
    int numCells = 0;
    int tempCount = 0;
    float cellVoltages[MAX_CELLS]{};
    float temperatures[MAX_TEMPS]{};
    uint64_t balancingMask = 0;
    bool chargeFet = false;
    bool dischargeFet = false;
    bool heater = false;
    bool hasHeater = false;
    uint64_t problemCode = 0;
    uint8_t alarm[8]{};              // normalized 0x98 alarm bytes (byte0..byte7)
};

/**
 * Decode the D2 62-register block (124-byte payload, without Modbus header).
 * Cell voltages at payload offset 0, temperature registers at 64, pack
 * voltage at 80, current at 82, SOC at 84, remaining capacity at 96, etc.
 */
inline bool decodeD2(const uint8_t* p, int len, Data& out) {
    if (!p || len < 124) return false;
    int cells = u16BE(p + 98);
    int temps = u16BE(p + 100);
    if (cells < 1 || cells > 32 || temps > MAX_TEMPS) return false;
    if (cells > MAX_CELLS) cells = MAX_CELLS;

    Data d;
    d.numCells = cells;
    for (int i = 0; i < cells; i++) {
        float v = (float)u16BE(p + i * 2) / 1000.0f;
        if (v < 0.1f || v > 5.0f) return false;
        d.cellVoltages[i] = v;
    }
    for (int i = 0; i < temps; i++) {
        uint16_t raw = u16BE(p + 64 + i * 2);
        if (raw == 0) continue;               // unconnected sensor
        if (d.tempCount < MAX_TEMPS) d.temperatures[d.tempCount++] = (float)raw - 40.0f;
    }

    d.voltage = (float)u16BE(p + 80) / 10.0f;
    d.current = ((float)u16BE(p + 82) - 30000.0f) / 10.0f;
    d.soc = (float)u16BE(p + 84) / 10.0f;
    d.capacityRemaining = (float)u16BE(p + 96) / 10.0f;
    d.cycleCount = (int)u16BE(p + 102);
    d.balancingMask = u16BE(p + 104);
    d.chargeFet = u16BE(p + 106) != 0;
    d.dischargeFet = u16BE(p + 108) != 0;
    d.deltaCellVoltage = (float)u16BE(p + 112) / 1000.0f;

    for (int i = 0; i < 8; i++) d.problemCode = (d.problemCode << 8) | p[116 + i];
    // D2 registers 0x3A..0x3D: low byte of each register holds the even
    // 0x98 alarm byte, high byte the odd one.
    d.alarm[0] = p[117];
    d.alarm[1] = p[116];
    d.alarm[2] = p[119];
    d.alarm[3] = p[118];
    d.alarm[4] = p[121];
    d.alarm[5] = p[120];
    d.alarm[6] = p[123];
    d.alarm[7] = p[122];
    out = d;
    return true;
}

/**
 * Decode the X81 two-block response. The first block (64 registers, 128
 * bytes payload) carries cells, temps, voltage/current/SOC/cell counts; the
 * second block (62 registers, 124 bytes payload) carries capacity, cycles,
 * MOSFET/heater flags and alarm bits.
 */
inline bool decodeX81(const uint8_t* p64, int len64,
                      const uint8_t* p62, int len62, Data& out) {
    if (!p64 || !p62 || len64 < 128 || len62 < 124) return false;
    int cells = u16BE(p64 + 120);
    int temps = u16BE(p64 + 122);
    if (cells < 1 || cells > MAX_CELLS || temps > MAX_TEMPS) return false;

    Data d;
    d.numCells = cells;
    for (int i = 0; i < cells; i++) {
        float v = (float)u16BE(p64 + i * 2) / 1000.0f;
        if (v < 0.1f || v > 5.0f) return false;
        d.cellVoltages[i] = v;
    }
    // Temperature register base is max_cells(48)*2 = 96 bytes into the block.
    for (int i = 0; i < temps; i++) {
        uint16_t raw = u16BE(p64 + 96 + i * 2);
        if (raw == 0) continue;
        if (d.tempCount < MAX_TEMPS) d.temperatures[d.tempCount++] = (float)raw - 40.0f;
    }

    d.voltage = (float)u16BE(p64 + 112) / 10.0f;
    d.current = ((float)u16BE(p64 + 114) - 30000.0f) / 10.0f;
    d.soc = (float)u16BE(p64 + 116) / 10.0f;

    d.capacityRemaining = (float)u16BE(p62 + 20) / 10.0f;
    d.cycleCount = (int)u16BE(p62 + 22);
    d.balancingMask = u16BE(p62 + 24);
    d.chargeFet = u16BE(p62 + 34) != 0;
    d.dischargeFet = u16BE(p62 + 36) != 0;
    d.heater = u16BE(p62 + 40) != 0;
    d.hasHeater = true;

    d.problemCode = ((uint64_t)p62[88] << 24) | ((uint64_t)p62[89] << 16) |
                    ((uint64_t)p62[90] << 8) | p62[91];
    // X81 registers 0x66..0x69: high byte holds the even 0x98 alarm byte.
    d.alarm[0] = p62[88];
    d.alarm[1] = p62[89];
    d.alarm[2] = p62[90];
    d.alarm[3] = p62[91];

    // Derived min/max difference from the decoded cells.
    float vmin = d.cellVoltages[0], vmax = d.cellVoltages[0];
    for (int i = 1; i < cells; i++) {
        if (d.cellVoltages[i] < vmin) vmin = d.cellVoltages[i];
        if (d.cellVoltages[i] > vmax) vmax = d.cellVoltages[i];
    }
    d.deltaCellVoltage = vmax - vmin;
    out = d;
    return true;
}

} // namespace DalyProto
