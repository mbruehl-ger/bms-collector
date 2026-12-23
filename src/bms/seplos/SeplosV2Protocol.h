#pragma once
#include <stdint.h>
#include <string.h>

/**
 * Seplos smart BMS V2 protocol helpers (BLE service 0xFF00, chars
 * 0xFF01 notify / 0xFF02 write).
 *
 * Frame:
 *   0x7E | VER(0x10 tx / 0x14 rx) | ADDR | 0x46 | CMD | LEN(2 BE) | DATA |
 *   CRC16-XMODEM(2 BE, over VER..DATA) | 0x0D
 *
 * The main data reply is command 0x61 ("single machine data").
 * Reference: aiobmsble seplos_v2_bms (Apache-2.0, Copyright (c) 2024-present
 * Patrick Loschmidt), syssi/esphome-seplos-bms (Apache-2.0, Copyright syssi and
 * contributors). See THIRD_PARTY_NOTICES.md and licenses/.
 */
namespace SeplosV2Proto {

constexpr uint8_t HEAD = 0x7E;
constexpr uint8_t TAIL = 0x0D;
constexpr uint8_t TX_VER = 0x10;
constexpr uint8_t RX_VER = 0x14;
constexpr uint8_t CID1 = 0x46;
constexpr uint8_t CMD_INFO = 0x51;
constexpr uint8_t CMD_MACHINE = 0x61;
constexpr int MAX_CELLS = 32;
constexpr int MAX_TEMPS = 8;
constexpr int MAX_FRAME = 480;

inline uint16_t u16BE(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
inline int16_t s16BE(const uint8_t* p) {
    return (int16_t)(((uint16_t)p[0] << 8) | p[1]);
}

inline uint16_t crcXmodem(const uint8_t* data, int len) {
    uint16_t crc = 0;
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000) crc = (uint16_t)((crc << 1) ^ 0x1021);
            else crc = (uint16_t)(crc << 1);
        }
    }
    return crc;
}

/** Build a V2 command frame. Returns total length (0 on error). */
inline int buildCommand(uint8_t cmd, const uint8_t* data, int dataLen,
                        uint8_t* out, int outCap, uint8_t addr = 0x00) {
    if (!out || outCap < 10 + dataLen) return 0;
    out[0] = HEAD;
    out[1] = TX_VER;
    out[2] = addr;
    out[3] = CID1;
    out[4] = cmd;
    out[5] = (uint8_t)(dataLen >> 8);
    out[6] = (uint8_t)(dataLen & 0xFF);
    if (dataLen > 0 && data) memcpy(out + 7, data, dataLen);
    uint16_t crc = crcXmodem(out + 1, 6 + dataLen);
    int pos = 7 + dataLen;
    out[pos++] = (uint8_t)(crc >> 8);
    out[pos++] = (uint8_t)(crc & 0xFF);
    out[pos++] = TAIL;
    return pos;
}

struct Info {
    char model[17]{};
    int swMajor = 0;
    int swMinor = 0;
    int packCount = 0;
};

/** Parse a 0x51 manufacturer/info reply (best effort). */
inline bool parseInfo(const uint8_t* frame, int len, Info& out) {
    if (!frame || len < 46) return false;
    if (frame[0] != HEAD || frame[1] != RX_VER || frame[3] != CMD_INFO || frame[4] != 0) return false;
    Info info;
    int n = 0;
    for (int i = 26; i < 36 && i < len && n < (int)sizeof(info.model) - 1; i++) {
        char c = (char)frame[i];
        if (c == 0) break;
        if (c >= 0x20 && c < 0x7F) info.model[n++] = c;
    }
    info.model[n] = '\0';
    if (len > 38) info.swMajor = frame[37];
    if (len > 38) info.swMinor = frame[38];
    if (len > 42) info.packCount = frame[42];
    out = info;
    return true;
}

struct MachineData {
    float voltage = 0.0f;            // V
    float current = 0.0f;            // A (+ charging)
    float soc = 0.0f;                // %
    float capacityRemaining = 0.0f;  // Ah
    float designCapacity = 0.0f;     // Ah
    float soh = 0.0f;                // %
    int cycleCount = 0;
    int numCells = 0;
    int tempCount = 0;
    float cellVoltages[MAX_CELLS]{};
    float temperatures[MAX_TEMPS]{};
    uint64_t balancingMask = 0;
    bool chargeFet = false;
    bool dischargeFet = false;
    bool heater = false;
    uint64_t problemCode = 0;
    uint8_t alarmCount = 0;
    uint8_t alarm[8]{};
};

// Internal bits of alarm events 6..8 that are not faults.
constexpr uint64_t PRB_MASK = ~0x80CFC0ULL;

/** Decode the 0x61 machine-data frame (full frame incl. header/CRC/tail). */
inline bool parseMachine(const uint8_t* frame, int len, MachineData& out) {
    if (!frame || len < 60) return false;
    if (frame[0] != HEAD || frame[1] != RX_VER || frame[3] != CMD_MACHINE || frame[4] != 0) return false;
    int cellCount = frame[9];
    if (cellCount < 1 || cellCount > MAX_CELLS) return false;
    int tempCountPos = 9 + cellCount * 2 + 1;
    if (tempCountPos >= len) return false;
    int tempCount = frame[tempCountPos];
    if (tempCount > MAX_TEMPS) return false;
    int tempStart = tempCountPos + 1;
    int ctBlkLen = (cellCount + tempCount) * 2 + 2;
    int pfStart = 9 + ctBlkLen;
    if (pfStart + 17 > len - 3) return false;

    MachineData d;
    d.numCells = cellCount;
    for (int i = 0; i < cellCount; i++) {
        int pos = 10 + i * 2;
        if (pos + 2 > len) return false;
        float v = (float)u16BE(frame + pos) / 1000.0f;
        if (v < 0.1f || v > 5.0f) return false;
        d.cellVoltages[i] = v;
    }
    for (int i = 0; i < tempCount; i++) {
        int pos = tempStart + i * 2;
        if (pos + 2 > len) return false;
        uint16_t raw = u16BE(frame + pos);
        if (raw == 0) continue;
        if (d.tempCount < MAX_TEMPS) {
            d.temperatures[d.tempCount++] = ((float)raw - 2731.0f) / 10.0f;
        }
    }

    const uint8_t* p = frame + pfStart;
    d.current = (float)s16BE(p + 0) / 100.0f;
    d.voltage = (float)u16BE(p + 2) / 100.0f;
    d.capacityRemaining = (float)u16BE(p + 4) / 100.0f;
    d.soc = (float)u16BE(p + 9) / 10.0f;
    d.designCapacity = (float)(u16BE(p + 11) / 100);
    d.cycleCount = (int)u16BE(p + 13);
    d.soh = (float)u16BE(p + 15) / 10.0f;

    int statesPos = pfStart + cellCount + tempCount + (3 + 19);
    int cstAlarmPos = statesPos + 1;
    if (cstAlarmPos >= len - 3) return false;
    uint8_t states = frame[statesPos];
    d.dischargeFet = (states & 0x01) != 0;
    d.chargeFet = (states & 0x02) != 0;
    d.heater = (states & 0x08) != 0;

    uint8_t alarmEvt = frame[cstAlarmPos];
    if (alarmEvt > 8) alarmEvt = 8;
    d.alarmCount = alarmEvt;
    uint64_t rawProblem = 0;
    for (int i = 0; i < 8; i++) {
        uint8_t b = (i < alarmEvt) ? frame[cstAlarmPos + 1 + i] : 0;
        if (i < alarmEvt) d.alarm[i] = b;
        rawProblem = (rawProblem << 8) | b;
    }
    d.problemCode = rawProblem & PRB_MASK;

    int balancePos = cstAlarmPos + 1 + alarmEvt;
    int balanceLen = (cellCount + 7) / 8;
    if (balanceLen > 8) balanceLen = 8;
    if (balancePos + balanceLen > len - 3) return false;
    uint64_t bal = 0;
    for (int i = 0; i < balanceLen; i++) bal = (bal << 8) | frame[balancePos + i];
    d.balancingMask = bal;

    out = d;
    return true;
}

/** Streaming parser for Seplos V2 frames (handles BLE fragmentation/junk). */
class Parser {
public:
    void reset() { len_ = 0; frameLen_ = 0; }

    /**
     * Feed one byte. Returns true when a complete, CRC-valid frame is ready
     * in frame()/frameLen(); the frame is consumed from the input buffer.
     */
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
            // Find frame head
            int head = 0;
            while (head < len_ && buf_[head] != HEAD) head++;
            if (head > 0) {
                memmove(buf_, buf_ + head, (size_t)(len_ - head));
                len_ -= head;
            }
            if (len_ < 7) return false;
            if (buf_[1] != RX_VER) {
                dropOne();
                continue;
            }
            int dataLen = u16BE(buf_ + 5);
            if (dataLen > MAX_FRAME) {
                dropOne();
                continue;
            }
            int total = 10 + dataLen;
            if (len_ < total) return false;
            if (buf_[total - 1] != TAIL || buf_[4] != 0) {
                dropOne();
                continue;
            }
            uint16_t got = u16BE(buf_ + total - 3);
            uint16_t calc = crcXmodem(buf_ + 1, total - 4);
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

    uint8_t buf_[MAX_FRAME + 32]{};
    uint8_t out_[MAX_FRAME + 16]{};
    int len_ = 0;
    int frameLen_ = 0;
};

} // namespace SeplosV2Proto
