#pragma once
#include <stdint.h>
#include <string.h>

/**
 * PACEEX (PeiCheng Technology) BLE BMS protocol helpers.
 * BLE service 0xFFF0, chars 0xFFF1 notify / 0xFFF2 write.
 *
 * Frame:
 *   0x9A | TYPE(6 bytes, echoed in reply) | LEN(1) | DATA(LEN) |
 *   CRC16-Modbus(2 BE) | 0x9D
 *
 * Reference: aiobmsble pace_bms (Apache-2.0, Copyright (c) 2024-present
 * Patrick Loschmidt), BMS_BLE-HA issue #521 (Apache-2.0).
 * See THIRD_PARTY_NOTICES.md and licenses/.
 */
namespace PaceProto {

constexpr uint8_t HEAD = 0x9A;
constexpr uint8_t TAIL = 0x9D;
constexpr int MAX_CELLS = 32;
constexpr int MAX_TEMPS = 6;
constexpr int MAX_FRAME = 240;

// 6-byte command/type identifiers
constexpr uint8_t CMD_SERIAL[6]   = {0x00, 0x00, 0x00, 0x02, 0x00, 0x00};
constexpr uint8_t CMD_VERSIONS[6] = {0x00, 0x00, 0x00, 0x01, 0x00, 0x00};
constexpr uint8_t CMD_SYS_INFO[6] = {0x00, 0x00, 0x0A, 0x00, 0x00, 0x00};
constexpr uint8_t CMD_PACK_INFO[6]= {0x00, 0x00, 0x0A, 0x01, 0x00, 0x00};
constexpr uint8_t CMD_CELL_INFO[6]= {0x00, 0x00, 0x0A, 0x02, 0x00, 0x00};
constexpr uint8_t CMD_BALANCE[6]  = {0x00, 0x00, 0x0A, 0x03, 0x00, 0x00};

inline uint16_t u16BE(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
inline int16_t s16BE(const uint8_t* p) {
    return (int16_t)u16BE(p);
}
inline uint32_t u32BE(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}
inline int32_t s32BE(const uint8_t* p) {
    return (int32_t)u32BE(p);
}
inline uint16_t u16LE(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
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

/** Build a Pace command frame. Returns total length (0 on error). */
inline int buildCommand(const uint8_t cmd[6], const uint8_t* data, int dataLen,
                        uint8_t* out, int outCap) {
    int total = 11 + dataLen;
    if (!out || !cmd || dataLen < 0 || outCap < total) return 0;
    out[0] = HEAD;
    memcpy(out + 1, cmd, 6);
    out[7] = (uint8_t)dataLen;
    if (dataLen > 0 && data) memcpy(out + 8, data, (size_t)dataLen);
    uint16_t crc = crc16Modbus(out, 8 + dataLen);
    out[8 + dataLen] = (uint8_t)(crc >> 8);
    out[9 + dataLen] = (uint8_t)(crc & 0xFF);
    out[10 + dataLen] = TAIL;
    return total;
}

struct SysData {
    int packCount = 0;
    float current = 0.0f;
    float voltage = 0.0f;
    float capacityRemaining = 0.0f;
    float designCapacity = 0.0f;
    float soc = 0.0f;
    float soh = 0.0f;
    int cycleCount = 0;
    float maxCellTemp = 0.0f;
    float minCellTemp = 0.0f;
    bool hasTemps = false;
};

struct PackData {
    float current = 0.0f;
    float voltage = 0.0f;
    float capacityRemaining = 0.0f;
    float designCapacity = 0.0f;
    float soc = 0.0f;
    float soh = 0.0f;
    int cycleCount = 0;
};

struct CellData {
    int numCells = 0;
    float cellVoltages[MAX_CELLS]{};
    float temperatures[MAX_TEMPS]{};
    int tempCount = 0;
};

struct BalanceData {
    uint16_t mask = 0;
};

inline bool parseSysInfo(const uint8_t* p, int len, SysData& out) {
    if (!p || len < 27) return false;
    SysData d;
    d.packCount = p[0];
    d.current = (float)s32BE(p + 1) / 100.0f;
    d.voltage = (float)u32BE(p + 5) / 100.0f;
    d.capacityRemaining = (float)u32BE(p + 9) / 100.0f;
    d.designCapacity = (float)(u32BE(p + 17) / 100);
    d.soc = (float)p[21];
    d.soh = (float)p[22];
    d.cycleCount = (int)u32BE(p + 23);
    if (len >= 51) {
        uint16_t rawMax = u16BE(p + 45);
        uint16_t rawMin = u16BE(p + 49);
        if (rawMax != 0) d.maxCellTemp = ((float)rawMax - 2731.0f) / 10.0f;
        if (rawMin != 0) d.minCellTemp = ((float)rawMin - 2731.0f) / 10.0f;
        d.hasTemps = (rawMax != 0 || rawMin != 0);
    }
    if (d.voltage < 1.0f || d.voltage > 1000.0f) return false;
    out = d;
    return true;
}

inline bool parsePackInfo(const uint8_t* p, int len, PackData& out) {
    if (!p || len < 15) return false;
    PackData d;
    d.current = (float)s16BE(p + 1) / 100.0f;
    d.voltage = (float)u16BE(p + 3) / 100.0f;
    d.capacityRemaining = (float)u16BE(p + 5) / 100.0f;
    d.designCapacity = (float)(u16BE(p + 9) / 100);
    d.soc = (float)p[11];
    d.soh = (float)p[12];
    d.cycleCount = (int)u16BE(p + 13);
    if (d.voltage < 1.0f || d.voltage > 1000.0f) return false;
    out = d;
    return true;
}

inline bool parseCellInfo(const uint8_t* p, int len, CellData& out) {
    if (!p || len < 8) return false;
    int n = p[3];
    if (n < 1 || n > MAX_CELLS) return false;
    if (4 + (n - 1) * 4 + 2 > len) return false;
    CellData d;
    d.numCells = n;
    for (int i = 0; i < n; i++) {
        float v = (float)u16BE(p + 4 + i * 4) / 1000.0f;
        if (v < 0.1f || v > 5.0f) return false;
        d.cellVoltages[i] = v;
    }
    // Temperatures are interleaved between cell voltages (2 bytes each,
    // stride 4), first 4 are cells, then MOSFET and ambient.
    for (int i = 0; i < MAX_TEMPS; i++) {
        int pos = 6 + i * 4;
        if (pos + 2 > len) break;
        uint16_t raw = u16BE(p + pos);
        if (raw == 0) continue;
        float t = ((float)raw - 2731.0f) / 10.0f;
        if (d.tempCount < MAX_TEMPS) d.temperatures[d.tempCount++] = t;
    }
    out = d;
    return true;
}

inline bool parseBalance(const uint8_t* p, int len, BalanceData& out) {
    if (!p || len < 8) return false;
    out.mask = u16LE(p + 6);
    return true;
}

struct Frame {
    uint8_t type[6]{};
    const uint8_t* payload = nullptr;
    int payloadLen = 0;
};

/** Streaming parser for Pace frames. */
class Parser {
public:
    void reset() { len_ = 0; frameLen_ = 0; }
    bool feed(uint8_t byte) {
        if (len_ >= (int)sizeof(buf_)) dropOne();
        buf_[len_++] = byte;
        return tryExtract();
    }
    const uint8_t* frame() const { return out_; }
    int frameLen() const { return frameLen_; }

private:
    bool tryExtract() {
        while (len_ > 0) {
            int head = 0;
            while (head < len_ && buf_[head] != HEAD) head++;
            if (head > 0) {
                memmove(buf_, buf_ + head, (size_t)(len_ - head));
                len_ -= head;
            }
            if (len_ < 8) return false;
            int dataLen = buf_[7];
            if (dataLen > MAX_FRAME - 11) {
                dropOne();
                continue;
            }
            int total = 11 + dataLen;
            if (len_ < total) return false;
            if (buf_[total - 1] != TAIL) {
                dropOne();
                continue;
            }
            uint16_t got = u16BE(buf_ + total - 3);
            uint16_t calc = crc16Modbus(buf_, total - 3);
            if (got != calc) {
                dropOne();
                continue;
            }
            memcpy(out_, buf_, (size_t)total);
            memmove(buf_, buf_ + total, (size_t)(len_ - total));
            len_ -= total;
            frameLen_ = total;
            return true;
        }
        return false;
    }

    void dropOne() {
        memmove(buf_, buf_ + 1, (size_t)(len_ - 1));
        len_--;
    }

    uint8_t buf_[MAX_FRAME + 16]{};
    uint8_t out_[MAX_FRAME]{};
    int len_ = 0;
    int frameLen_ = 0;
};

inline void fillFrame(const Parser& parser, Frame& out) {
    const uint8_t* f = parser.frame();
    memcpy(out.type, f + 1, 6);
    out.payload = f + 8;
    out.payloadLen = f[7];
}

} // namespace PaceProto
