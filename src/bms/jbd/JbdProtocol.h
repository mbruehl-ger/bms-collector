#pragma once
#include <stdint.h>
#include <string.h>

// JBD BMS BLE Protocol — frame-level encode/decode
//
// Frame format (TX):
//   DD | CMD | ADDR | LEN | DATA[0..LEN-1] | CRC_MSB | CRC_LSB | 77
//
// Frame format (RX response):
//   DD | ADDR(REG) | STATUS | LEN | DATA[0..LEN-1] | CRC_MSB | CRC_LSB | 77
//
// CRC: 16-bit complement sum 0x10000 - sum(bytes).
//   TX: over ADDR + LEN + DATA (the CMD byte 0xA5/0x5A is NOT included;
//       e.g. read 0x03 -> DD A5 03 00 FF FD 77, sum(03 00)=3 -> 0xFFFD)
//   RX: over STATUS + LEN + DATA
//
// Multi-byte payload fields are BIG-ENDIAN (MSB first).
//
// Protocol details cross-checked against syssi/esphome-jbd-bms (Apache-2.0,
// Copyright syssi and contributors). See THIRD_PARTY_NOTICES.md and licenses/.

#define JBD_START_BYTE  0xDD
#define JBD_STOP_BYTE   0x77
#define JBD_CMD_READ    0xA5
#define JBD_CMD_WRITE   0x5A

// Register addresses
#define JBD_REG_BASIC_INFO     0x03
#define JBD_REG_CELL_VOLTAGES  0x04
#define JBD_REG_NAME           0x05
#define JBD_REG_ERROR_COUNTS   0xAA
#define JBD_REG_MOSFET_CTL     0xE1

// BLE GATT UUIDs
#define JBD_BLE_SERVICE_UUID   "ff00"
#define JBD_BLE_NOTIFY_UUID    "ff01"  // BMS -> ESP (notify)
#define JBD_BLE_WRITE_UUID     "ff02"  // ESP -> BMS (write no response)

namespace JbdProto {

// Big-endian payload helpers
inline uint16_t u16BE(const uint8_t* p, int off) {
    return ((uint16_t)p[off] << 8) | (uint16_t)p[off + 1];
}
inline int16_t s16BE(const uint8_t* p, int off) {
    return (int16_t)u16BE(p, off);
}

// 16-bit two's complement checksum (matching T5/JBD protocol)
// checksum = 0x10000 - sum(bytes)
inline uint16_t checksum(const uint8_t* data, uint16_t len) {
    uint16_t sum = 0;
    for (uint16_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint16_t)(0x10000UL - sum);
}

// Build a READ frame: DD A5 ADDR 00 CRC_H CRC_L 77
// CRC is over: ADDR + LEN (NOT the CMD byte 0xA5)
inline void buildReadFrame(uint8_t reg, uint8_t* out) {
    out[0] = JBD_START_BYTE;
    out[1] = JBD_CMD_READ;
    out[2] = reg;
    out[3] = 0x00;  // LEN = 0
    uint16_t crc = checksum(out + 2, 2);  // CRC over ADDR + LEN only
    out[4] = (crc >> 8) & 0xFF;
    out[5] = crc & 0xFF;
    out[6] = JBD_STOP_BYTE;
}
inline uint8_t readFrameLen() { return 7; }

// Build a WRITE frame: DD 5A ADDR LEN DATA[...] CRC_H CRC_L 77
// CRC is over: ADDR + LEN + DATA (NOT the CMD byte 0x5A)
inline uint8_t buildWriteFrame(uint8_t reg, const uint8_t* data, uint8_t len, uint8_t* out) {
    out[0] = JBD_START_BYTE;
    out[1] = JBD_CMD_WRITE;
    out[2] = reg;
    out[3] = len;
    memcpy(out + 4, data, len);
    uint16_t crc = checksum(out + 2, 2 + len);  // CRC over ADDR + LEN + DATA
    out[4 + len] = (crc >> 8) & 0xFF;
    out[5 + len] = crc & 0xFF;
    out[6 + len] = JBD_STOP_BYTE;
    return 7 + len;
}

// RX state machine states
enum RxState : uint8_t {
    RX_WAIT_START = 0,
    RX_WAIT_ADDR,
    RX_WAIT_STATUS,
    RX_WAIT_LEN,
    RX_WAIT_DATA,
    RX_WAIT_CRC_H,
    RX_WAIT_CRC_L,
    RX_WAIT_STOP
};

struct RxParser {
    RxState state = RX_WAIT_START;
    uint8_t addr = 0;
    uint8_t status = 0;
    uint8_t len = 0;
    uint8_t data[64]{};
    uint8_t idx = 0;
    uint16_t crc = 0;
    bool frameComplete = false;
    bool crcOk = false;
    bool isResponse = false;   // true if this is a valid BMS response frame

    void reset() {
        state = RX_WAIT_START;
        frameComplete = false;
        crcOk = false;
        isResponse = false;
        idx = 0;
        len = 0;
    }

    // Feed one byte, returns true if a complete frame was received
    bool feed(uint8_t b) {
        switch (state) {
            case RX_WAIT_START:
                if (b == JBD_START_BYTE) state = RX_WAIT_ADDR;
                break;
            case RX_WAIT_ADDR:
                addr = b;
                state = RX_WAIT_STATUS;
                break;
            case RX_WAIT_STATUS:
                status = b;
                state = RX_WAIT_LEN;
                break;
            case RX_WAIT_LEN:
                len = b;
                if (len == 0) {
                    state = RX_WAIT_CRC_H;
                } else if (len > sizeof(data)) {
                    // Invalid length, resync
                    reset();
                } else {
                    idx = 0;
                    state = RX_WAIT_DATA;
                }
                break;
            case RX_WAIT_DATA:
                data[idx++] = b;
                if (idx >= len) state = RX_WAIT_CRC_H;
                break;
            case RX_WAIT_CRC_H:
                crc = (uint16_t)b << 8;
                state = RX_WAIT_CRC_L;
                break;
            case RX_WAIT_CRC_L:
                crc |= b;
                state = RX_WAIT_STOP;
                break;
            case RX_WAIT_STOP:
                if (b == JBD_STOP_BYTE) {
                    // Verify CRC: over STATUS + LEN + DATA
                    uint8_t checkBuf[3 + 64];
                    checkBuf[0] = status;
                    checkBuf[1] = len;
                    memcpy(checkBuf + 2, data, len);
                    uint16_t expected = checksum(checkBuf, 2 + len);
                    crcOk = (expected == crc);
                    frameComplete = true;
                    isResponse = (status == 0x00) && crcOk;
                    state = RX_WAIT_START;
                    return true;
                } else {
                    // Not a valid stop, resync (re-check this byte as START)
                    state = RX_WAIT_START;
                    if (b == JBD_START_BYTE) state = RX_WAIT_ADDR;
                }
                break;
        }
        return false;
    }
};

} // namespace JbdProto
