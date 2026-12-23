#pragma once
#include <stdint.h>
#include <string.h>

/**
 * Seplos smart BMS V3 protocol helpers (BLE service 0xFFF0, chars
 * 0xFFF1 notify / 0xFFF2 write).
 *
 * Modbus RTU frames:
 *   request : <device><func 01|04><start hi lo><count hi lo><crc lo hi>
 *   response: <device><func><byteCount><payload...><crc lo hi>
 *
 * System data is read from device 0 (EIA 0x2000, EIB 0x2100, EIC 0x2200
 * coils); pack 1 data from device 1 (PIA 0x1000, PIB 0x1100).
 * Reference: aiobmsble seplos_bms (Apache-2.0, Copyright (c) 2024-present
 * Patrick Loschmidt), syssi/esphome-seplos-bms (Apache-2.0, Copyright syssi and
 * contributors). See THIRD_PARTY_NOTICES.md and licenses/.
 */
namespace SeplosV3Proto {

constexpr uint8_t FUNC_READ_COILS = 0x01;
constexpr uint8_t FUNC_READ_REGS = 0x04;

constexpr uint16_t REG_EIA = 0x2000;
constexpr uint16_t REG_EIB = 0x2100;
constexpr uint16_t REG_EIC = 0x2200;
constexpr uint16_t REG_PIA = 0x1000;
constexpr uint16_t REG_PIB = 0x1100;

// Register counts as sent in requests. For func 0x01 the count is in coils.
constexpr uint16_t CNT_EIA = 0x1A;  // 26 regs -> 52 bytes
constexpr uint16_t CNT_EIB = 0x16;  // 22 regs -> 44 bytes
constexpr uint16_t CNT_EIC = 0x05;  // 5*16 coils -> 10 bytes
constexpr uint16_t CNT_PIA = 0x11;  // 17 regs -> 34 bytes
constexpr uint16_t CNT_PIB = 0x1A;  // 26 regs -> 52 bytes

constexpr int LEN_EIA = 52;
constexpr int LEN_EIB = 44;
constexpr int LEN_EIC = 10;
constexpr int LEN_PIA = 34;
constexpr int LEN_PIB = 52;

constexpr int MAX_CELLS = 16;
constexpr int MAX_TEMPS = 6;
constexpr int MAX_FRAME = 220;
// 9 alarm event bytes (TB02, TB03, TB05, TB06, TB15); clears status/internal bits.
constexpr uint8_t PRB_MASK[9] = {0xFF, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0x00, 0xFF};

inline uint16_t u16BE(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
inline int16_t s16BE(const uint8_t* p) {
    return (int16_t)u16BE(p);
}

/** Seplos V3 32-bit values use word-swapped big-endian byte order. */
inline uint32_t swap32(const uint8_t* p) {
    return ((uint32_t)p[2] << 24) | ((uint32_t)p[3] << 16) |
           ((uint32_t)p[0] << 8) | p[1];
}
inline int32_t swap32Signed(const uint8_t* p) {
    return (int32_t)swap32(p);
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

/** Build a V3 read request (8 bytes). */
inline int buildRead(uint8_t device, uint8_t func, uint16_t start, uint16_t count,
                     uint8_t* out, int outCap) {
    if (!out || outCap < 8) return 0;
    if (device > 0x10 && device != 0xC0 && device != 0xE0) return 0;
    if (func != FUNC_READ_COILS && func != FUNC_READ_REGS) return 0;
    out[0] = device;
    out[1] = func;
    out[2] = (uint8_t)(start >> 8);
    out[3] = (uint8_t)(start & 0xFF);
    out[4] = (uint8_t)(count >> 8);
    out[5] = (uint8_t)(count & 0xFF);
    uint16_t crc = crc16Modbus(out, 6);
    out[6] = (uint8_t)(crc & 0xFF);
    out[7] = (uint8_t)(crc >> 8);
    return 8;
}

struct SystemData {
    float voltage = 0.0f;
    float current = 0.0f;
    float soc = 0.0f;
    float capacityRemaining = 0.0f;
    float designCapacity = 0.0f;
    float soh = 0.0f;
    int packCount = 0;
    int cycleCount = 0;
    uint8_t problem[9]{}; // masked alarm event bytes (0 = none)
    bool hasProblem() const {
        for (int i = 0; i < 9; i++) if (problem[i]) return true;
        return false;
    }
    bool chargeFet = false;
    bool dischargeFet = false;
    bool heater = false;
    bool balancer = false;
    // EIB extrema (optional)
    float maxCellVoltage = 0.0f;
    float minCellVoltage = 0.0f;
    int maxCellId = 0;
    int minCellId = 0;
    float maxCellTemp = 0.0f;
    float minCellTemp = 0.0f;
    float avgCellTemp = 0.0f;
};

inline bool parseEIA(const uint8_t* p, int len, SystemData& out) {
    if (!p || len < LEN_EIA) return false;
    SystemData d;
    d.voltage = (float)swap32(p + 0) / 100.0f;
    d.current = (float)swap32Signed(p + 4) / 10.0f;
    d.capacityRemaining = (float)swap32(p + 8) / 100.0f;
    d.designCapacity = (float)(swap32(p + 20) / 100);
    d.packCount = (int)u16BE(p + 44);
    d.cycleCount = (int)u16BE(p + 46);
    d.soc = (float)u16BE(p + 48) / 10.0f;
    d.soh = (float)u16BE(p + 50) / 10.0f;
    if (d.packCount < 0 || d.packCount > 16) return false;
    if (d.voltage < 1.0f || d.voltage > 1000.0f) return false;
    out = d;
    return true;
}

inline bool parseEIB(const uint8_t* p, int len, SystemData& out) {
    if (!p || len < LEN_EIB) return false;
    SystemData& d = out;
    d.maxCellVoltage = (float)u16BE(p + 0) / 1000.0f;
    d.minCellVoltage = (float)u16BE(p + 2) / 1000.0f;
    d.maxCellId = (int)u16BE(p + 4);
    d.minCellId = (int)u16BE(p + 6);
    d.maxCellTemp = ((float)u16BE(p + 16) - 2731.0f) / 10.0f;
    d.minCellTemp = ((float)u16BE(p + 18) - 2731.0f) / 10.0f;
    d.avgCellTemp = ((float)u16BE(p + 20) - 2731.0f) / 10.0f;
    return true;
}

inline bool parseEIC(const uint8_t* p, int len, SystemData& out) {
    if (!p || len < LEN_EIC) return false;
    for (int i = 0; i < 9; i++) out.problem[i] = p[1 + i] & PRB_MASK[i];
    uint8_t st = p[7];
    out.dischargeFet = (st & 0x01) != 0;
    out.chargeFet = (st & 0x02) != 0;
    out.balancer = (st & 0x04) != 0;
    out.heater = (st & 0x08) != 0;
    return true;
}

struct PackData {
    float voltage = 0.0f;
    float current = 0.0f;
    float capacityRemaining = 0.0f;
    float designCapacity = 0.0f;
    float soc = 0.0f;
    float soh = 0.0f;
    int cycleCount = 0;
    int numCells = 0;
    int tempCount = 0;
    float cellVoltages[MAX_CELLS]{};
    float temperatures[MAX_TEMPS]{};
};

inline bool parsePIA(const uint8_t* p, int len, PackData& out) {
    if (!p || len < LEN_PIA) return false;
    PackData d;
    d.voltage = (float)u16BE(p + 0) / 100.0f;
    d.current = (float)s16BE(p + 2) / 100.0f;
    d.capacityRemaining = (float)u16BE(p + 4) / 100.0f;
    d.designCapacity = (float)(u16BE(p + 6) / 100);
    d.soc = (float)u16BE(p + 10) / 10.0f;
    d.soh = (float)u16BE(p + 12) / 10.0f;
    d.cycleCount = (int)u16BE(p + 14);
    if (d.voltage < 1.0f || d.voltage > 1000.0f) return false;
    out = d;
    return true;
}

inline bool parsePIB(const uint8_t* p, int len, PackData& out) {
    if (!p || len < LEN_PIB) return false;
    PackData& d = out;
    d.numCells = 16;
    for (int i = 0; i < 16; i++) {
        float v = (float)u16BE(p + i * 2) / 1000.0f;
        if (v < 0.1f || v > 5.0f) return false;
        d.cellVoltages[i] = v;
    }
    // 4 cell temps at offsets 32..39, ambient+MOSFET at 48..51
    static const int kTempOffsets[MAX_TEMPS] = {32, 34, 36, 38, 48, 50};
    d.tempCount = 0;
    for (int i = 0; i < MAX_TEMPS; i++) {
        uint16_t raw = u16BE(p + kTempOffsets[i]);
        if (raw == 0) continue;
        if (d.tempCount < MAX_TEMPS) {
            d.temperatures[d.tempCount++] = ((float)raw - 2731.0f) / 10.0f;
        }
    }
    return true;
}

struct Frame {
    uint8_t device = 0;
    uint8_t func = 0;
    const uint8_t* payload = nullptr;
    int payloadLen = 0;
};

/** Streaming Modbus-RTU parser (handles BLE fragmentation and junk). */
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
            if (len_ < 3) return false;
            if (buf_[0] > 0x10 ||
                ((buf_[1] & 0x7F) != FUNC_READ_COILS &&
                 (buf_[1] & 0x7F) != FUNC_READ_REGS)) {
                dropOne();
                continue;
            }
            // Modbus exception response: device, func|0x80, code, crc2 (5 bytes)
            if (buf_[1] & 0x80) {
                if (len_ < 5) return false;
                uint16_t got = (uint16_t)(buf_[3] | ((uint16_t)buf_[4] << 8));
                uint16_t calc = crc16Modbus(buf_, 3);
                if (got != calc) {
                    dropOne();
                    continue;
                }
                // Ignore exception replies (caller will time out / retry).
                dropOne();
                return false;
            }
            int n = buf_[2];
            if (n <= 0 || n > MAX_FRAME - 5) {
                dropOne();
                continue;
            }
            int total = n + 5;
            if (len_ < total) return false;
            uint16_t got = (uint16_t)(buf_[total - 2] | ((uint16_t)buf_[total - 1] << 8));
            uint16_t calc = crc16Modbus(buf_, total - 2);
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
    out.device = f[0];
    out.func = f[1];
    out.payload = f + 3;
    out.payloadLen = f[2];
}

} // namespace SeplosV3Proto
