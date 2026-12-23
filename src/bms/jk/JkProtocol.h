#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

// JK / Jikong BMS BLE protocol (JK02, 300-byte response frames).
//
// Request (20 bytes):
//   AA 55 90 EB | cmd | len | data[13] (zero padded) | checksum
// Response (300 bytes):
//   55 AA EB 90 | type | counter | payload[293] | checksum
// checksum = 8-bit sum of all preceding bytes.
//
// Response types:
//   0x01 settings frame (request with 0x96)
//   0x02 status frame, streamed after 0x96
//   0x03 device info (request with 0x97)
//
// Two layouts exist:
//   JK02_32S (firmware >= 11): up to 32 cells, fields at base offsets
//   JK02_24S (legacy, firmware < 11): up to 24 cells, fields shifted by 32 bytes
//
// BLE service 0xFFE0, characteristic 0xFFE1 (write + notify).
//
// Reference: aiobmsble jikong_bms (Apache-2.0, Copyright (c) 2024-present
// Patrick Loschmidt), syssi/esphome-jk-bms (Apache-2.0, Copyright syssi and
// contributors). See THIRD_PARTY_NOTICES.md and licenses/.

#define JK_SERVICE_UUID   0xFFE0
#define JK_CHAR_UUID      0xFFE1
#define JK_FRAME_LEN      300
#define JK_REQUEST_LEN    20
#define JK_MAX_CELLS      32

#define JK_CMD_SETTINGS_STATUS 0x96
#define JK_CMD_DEVICE_INFO     0x97

namespace JkProto {

static const uint8_t kHeader[4] = {0x55, 0xAA, 0xEB, 0x90};

inline uint8_t checksumSum(const uint8_t* data, uint16_t len) {
    uint8_t sum = 0;
    for (uint16_t i = 0; i < len; i++) sum = (uint8_t)(sum + data[i]);
    return sum;
}

// Build a 20-byte request frame. data may be null when len == 0.
inline void buildRequest(uint8_t cmd, uint8_t* out,
                         const uint8_t* data = nullptr, uint8_t len = 0) {
    memset(out, 0, JK_REQUEST_LEN);
    out[0] = 0xAA;
    out[1] = 0x55;
    out[2] = 0x90;
    out[3] = 0xEB;
    out[4] = cmd;
    out[5] = (len <= 13) ? len : 13;
    if (data && out[5] > 0) memcpy(out + 6, data, out[5]);
    out[19] = checksumSum(out, 19);
}

inline uint16_t u16LE(const uint8_t* p, int off) {
    return (uint16_t)p[off] | ((uint16_t)p[off + 1] << 8);
}
inline int16_t s16LE(const uint8_t* p, int off) {
    return (int16_t)u16LE(p, off);
}
inline uint32_t u32LE(const uint8_t* p, int off) {
    return (uint32_t)p[off] |
           ((uint32_t)p[off + 1] << 8) |
           ((uint32_t)p[off + 2] << 16) |
           ((uint32_t)p[off + 3] << 24);
}
inline int32_t s32LE(const uint8_t* p, int off) {
    return (int32_t)u32LE(p, off);
}

inline void copyAscii(char* dst, size_t dstLen, const uint8_t* src, size_t srcLen) {
    if (!dst || dstLen == 0) return;
    size_t n = 0;
    while (n < srcLen && n < dstLen - 1 && src[n] != 0) {
        char c = (char)src[n];
        if (c < 0x20 || c >= 0x7F) break;
        dst[n++] = c;
    }
    while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '\t')) n--;
    dst[n] = '\0';
}

inline int parseMajorVersion(const char* s) {
    if (!s) return -1;
    const char* p = s;
    while (*p && (*p < '0' || *p > '9')) p++;
    if (!*p) return -1;
    int v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        p++;
    }
    return v;
}

struct DeviceInfo {
    bool valid = false;
    char model[17]{};
    char hwVersion[9]{};
    char swVersion[9]{};
    char name[17]{};
    int swMajor = -1;
    uint8_t protocolByte = 0;
};

inline bool parseDeviceInfo(const uint8_t* frame, DeviceInfo& out) {
    out = DeviceInfo{};
    if (!frame || frame[0] != kHeader[0] || frame[1] != kHeader[1] ||
        frame[2] != kHeader[2] || frame[3] != kHeader[3] || frame[4] != 0x03) {
        return false;
    }
    out.protocolByte = frame[298];
    copyAscii(out.model, sizeof(out.model), frame + 6, 16);
    copyAscii(out.hwVersion, sizeof(out.hwVersion), frame + 22, 8);
    copyAscii(out.swVersion, sizeof(out.swVersion), frame + 30, 8);
    copyAscii(out.name, sizeof(out.name), frame + 46, 16);
    out.swMajor = parseMajorVersion(out.swVersion);
    if (out.swMajor < 0) {
        // Fallback: protocol byte 2 means current JK02_32S layout,
        // 0 means legacy or a listed model.
        out.swMajor = (out.protocolByte == 2) ? 11 : 0;
    }
    out.valid = true;
    return true;
}

struct Settings {
    bool valid = false;
    int numCells = 0;
    float capacityAh = 0.0f;
    bool chargeSwitch = false;
    bool dischargeSwitch = false;
    bool balanceSwitch = false;
};

inline bool parseSettings(const uint8_t* frame, Settings& out) {
    out = Settings{};
    if (!frame || frame[4] != 0x01) return false;
    uint32_t nc32 = u32LE(frame, 114);
    int nc = (nc32 >= 1 && nc32 <= JK_MAX_CELLS) ? (int)nc32 : (int)frame[114];
    if (nc < 1 || nc > JK_MAX_CELLS) {
        // Some firmware only fills the low byte.
        nc = (int)frame[114];
    }
    if (nc < 1 || nc > JK_MAX_CELLS) return false;
    out.numCells = nc;
    out.capacityAh = (float)u32LE(frame, 130) * 0.001f;
    out.chargeSwitch = u32LE(frame, 118) != 0;
    out.dischargeSwitch = u32LE(frame, 122) != 0;
    out.balanceSwitch = u32LE(frame, 126) != 0;
    out.valid = true;
    return true;
}

struct Status {
    bool valid = false;
    bool newLayout = false;
    int numCells = 0;
    float cellVoltages[JK_MAX_CELLS]{};
    float cellResistances[JK_MAX_CELLS]{}; // mOhm (raw wire resistance value)
    float avgCellVoltage = 0.0f;
    float deltaCellVoltage = 0.0f;
    float minCellVoltage = 0.0f;
    float maxCellVoltage = 0.0f;
    int minCellIndex = -1; // 0-based
    int maxCellIndex = -1; // 0-based
    float packVoltage = 0.0f;
    float current = 0.0f;          // A, positive = charging (BMS/app convention)
    float temperature1 = 0.0f;
    float temperature2 = 0.0f;
    bool hasTemp1 = false;
    bool hasTemp2 = false;
    float mosTemperature = 0.0f;
    float balanceCurrent = 0.0f;
    uint8_t balancerAction = 0;    // 0 idle, 1 highest cell, 2 lowest cell
    int soc = 0;
    float capacityRemaining = 0.0f;
    float capacityFull = 0.0f;
    uint32_t cycleCount = 0;
    uint32_t alarms = 0;
    bool wireResistanceAlarm = false;
    bool chargeFet = false;
    bool dischargeFet = false;
};

inline bool tempPlausible(int16_t raw) {
    return raw != -2000 && raw >= -500 && raw <= 1500;
}

inline bool decodeStatus(const uint8_t* frame, bool newLayout, int numCellsHint, Status& out) {
    out = Status{};
    if (!frame || frame[0] != kHeader[0] || frame[1] != kHeader[1] ||
        frame[2] != kHeader[2] || frame[3] != kHeader[3] || frame[4] != 0x02) {
        return false;
    }
    const int slots = newLayout ? 32 : 24;
    const int fieldOffset = newLayout ? 32 : 0;
    int cells = (numCellsHint >= 1 && numCellsHint <= slots) ? numCellsHint : slots;

    int liveCount = 0;
    int maxLiveIdx = -1;
    double sum = 0.0;
    float minV = 1000.0f, maxV = 0.0f;
    int minIdx = -1, maxIdx = -1;
    for (int i = 0; i < slots; i++) {
        uint16_t mv = u16LE(frame, 6 + 2 * i);
        float v = (float)mv * 0.001f;
        if (mv != 0) {
            if (mv < 500 || mv > 5000) return false; // implausible / spliced frame
        }
        out.cellVoltages[i] = (mv != 0) ? v : 0.0f;
        if (mv != 0) {
            liveCount++;
            if (i + 1 > maxLiveIdx + 1) maxLiveIdx = i;
            sum += v;
            if (minIdx < 0 || v < minV) { minV = v; minIdx = i; }
            if (maxIdx < 0 || v > maxV) { maxV = v; maxIdx = i; }
        }
    }
    if (liveCount == 0) return false;
    if (numCellsHint >= 1 && numCellsHint <= slots) {
        cells = numCellsHint;
        if (maxLiveIdx + 1 > cells) cells = maxLiveIdx + 1;
    } else {
        cells = maxLiveIdx + 1;
    }
    if (cells > slots) cells = slots;
    out.numCells = cells;

    // Wire resistance array: 32 entries at 80 (new) or 24 entries at 64 (legacy).
    const int resStart = newLayout ? 80 : 64;
    for (int i = 0; i < cells; i++) {
        uint16_t r = u16LE(frame, resStart + 2 * i);
        out.cellResistances[i] = (r > 0 && r < 10000) ? (float)r : 0.0f; // mOhm
    }

    out.newLayout = newLayout;
    out.avgCellVoltage = (float)(sum / (double)liveCount);
    out.deltaCellVoltage = maxV - minV;
    out.minCellVoltage = minV;
    out.maxCellVoltage = maxV;
    out.minCellIndex = minIdx;
    out.maxCellIndex = maxIdx;

    float packV = (float)u32LE(frame, 118 + fieldOffset) * 0.001f;
    if (packV < 0.5f || packV > 300.0f) return false;
    float cellSum = (float)sum;
    if (cellSum > 0.0f && fabsf(packV - cellSum) > (0.15f * cellSum + 1.0f)) {
        return false;
    }
    out.packVoltage = packV;

    float current = (float)s32LE(frame, 126 + fieldOffset) * 0.001f;
    if (fabsf(current) > 3000.0f) return false;
    out.current = current;

    int16_t t1 = s16LE(frame, 130 + fieldOffset);
    int16_t t2 = s16LE(frame, 132 + fieldOffset);
    out.hasTemp1 = tempPlausible(t1);
    out.hasTemp2 = tempPlausible(t2);
    out.temperature1 = out.hasTemp1 ? ((float)t1 * 0.1f) : 0.0f;
    out.temperature2 = out.hasTemp2 ? ((float)t2 * 0.1f) : 0.0f;

    int16_t mosRaw = s16LE(frame, newLayout ? 144 : 134);
    out.mosTemperature = tempPlausible(mosRaw) ? ((float)mosRaw * 0.1f) : 0.0f;

    out.alarms = newLayout ? u32LE(frame, 166) : (uint32_t)u16LE(frame, 136);
    out.wireResistanceAlarm = u32LE(frame, 114 + fieldOffset) != 0;

    int16_t balRaw = s16LE(frame, 138 + fieldOffset);
    out.balanceCurrent = (float)balRaw * 0.001f;
    uint8_t action = frame[140 + fieldOffset];
    out.balancerAction = (action <= 2) ? action : 0;

    int soc = (int)frame[141 + fieldOffset];
    if (soc < 0 || soc > 100) return false;
    out.soc = soc;
    out.capacityRemaining = (float)u32LE(frame, 142 + fieldOffset) * 0.001f;
    out.capacityFull = (float)u32LE(frame, 146 + fieldOffset) * 0.001f;
    out.cycleCount = u32LE(frame, 150 + fieldOffset);

    // Charge/discharge MOSFET state bytes (new: 198/199, legacy: 166/167).
    out.chargeFet = frame[166 + fieldOffset] != 0;
    out.dischargeFet = frame[167 + fieldOffset] != 0;

    out.valid = true;
    return true;
}

// Streaming parser for 300-byte response frames. Handles fragmented
// notifications, multiple frames per notification, AT\\r\\n junk and write
// acknowledgements (AA 55 90 EB C8 ...).
class Parser {
public:
    void reset() { len = 0; }

    bool feed(uint8_t b, const uint8_t*& frame, uint16_t& outLen) {
        frame = nullptr;
        outLen = 0;
        if (len >= (int)sizeof(buf)) {
            // Keep a possible header tail so the stream can resync.
            int keep = 3;
            memmove(buf, buf + len - keep, keep);
            len = keep;
        }
        buf[len++] = b;

        while (len >= 4) {
            int pos = findHeader();
            if (pos < 0) {
                int keep = (len >= 3) ? 3 : len;
                memmove(buf, buf + len - keep, keep);
                len = keep;
                return false;
            }
            if (pos > 0) {
                memmove(buf, buf + pos, len - pos);
                len -= pos;
            }
            if (len < JK_FRAME_LEN) return false;

            uint8_t type = buf[4];
            bool typeOk = (type == 0x01 || type == 0x02 || type == 0x03);
            bool crcOk = (checksumSum(buf, JK_FRAME_LEN - 1) == buf[JK_FRAME_LEN - 1]);
            if (typeOk && crcOk) {
                memcpy(out, buf, JK_FRAME_LEN);
                memmove(buf, buf + JK_FRAME_LEN, len - JK_FRAME_LEN);
                len -= JK_FRAME_LEN;
                frame = out;
                outLen = JK_FRAME_LEN;
                return true;
            }
            // Bad CRC or type: drop one byte and search for the next header.
            memmove(buf, buf + 1, len - 1);
            len--;
        }
        return false;
    }

private:
    int findHeader() const {
        for (int i = 0; i + 4 <= len; i++) {
            if (buf[i] == kHeader[0] && buf[i + 1] == kHeader[1] &&
                buf[i + 2] == kHeader[2] && buf[i + 3] == kHeader[3]) {
                return i;
            }
        }
        return -1;
    }

    uint8_t buf[700]{};
    uint8_t out[JK_FRAME_LEN]{};
    int len = 0;
};

} // namespace JkProto
