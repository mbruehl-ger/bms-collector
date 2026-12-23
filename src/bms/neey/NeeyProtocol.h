#pragma once
#include <stdint.h>
#include <string.h>

// Neey / EnerKey active balancer BLE protocol (also used by Heltec balancers).
//
// Frame layout (both directions, 20-byte requests, up to 300-byte responses):
//   0    2   SOF: request 0xAA 0x55 | response 0x55 0xAA
//   2    1   device address (0x11)
//   3    1   function (0x01 = read, 0x00 = write)
//   4    1   command (0x01 device info, 0x02 cell info, 0x04 settings, ...)
//   5    1   register address (0x00 for read)
//   6    2   length, little endian (total frame length; 0x0014 = 20 request)
//   8    ... payload
//   n-2  1   checksum: sum of bytes 0..n-3 (newer EK firmware) or
//            XOR of bytes 0..n-3 (older GW firmware)
//   n-1  1   end of frame (0xFF)
//
// Payload floats are IEEE-754 single precision, little endian.
//
// Protocol implementation written for BMS Collector from public protocol
// descriptions; see THIRD_PARTY_NOTICES.md for project references.

#define NEEY_SERVICE_UUID   0xFFE0
#define NEEY_CHAR_UUID      0xFFE1

#define NEEY_SOF_REQ_1      0xAA
#define NEEY_SOF_REQ_2      0x55
#define NEEY_SOF_RESP_1     0x55
#define NEEY_SOF_RESP_2     0xAA
#define NEEY_DEVICE_ADDR    0x11
#define NEEY_FUNC_WRITE     0x00
#define NEEY_FUNC_READ      0x01
#define NEEY_CMD_DEVICE_INFO 0x01
#define NEEY_CMD_CELL_INFO   0x02
#define NEEY_CMD_FACTORY     0x03
#define NEEY_CMD_SETTINGS    0x04
#define NEEY_CMD_WRITE_REG   0x05
#define NEEY_END_OF_FRAME   0xFF
#define NEEY_REQUEST_LEN    20
#define NEEY_MIN_FRAME      20
#define NEEY_MAX_FRAME      300

namespace NeeyProto {

inline uint8_t checksumSum(const uint8_t* data, uint16_t len) {
    uint8_t sum = 0;
    for (uint16_t i = 0; i < len; i++) sum = (uint8_t)(sum + data[i]);
    return sum;
}

inline uint8_t checksumXor(const uint8_t* data, uint16_t len) {
    uint8_t x = 0;
    for (uint16_t i = 0; i < len; i++) x ^= data[i];
    return x;
}

inline bool checksumValid(const uint8_t* frame, uint16_t len) {
    if (len < NEEY_MIN_FRAME) return false;
    uint8_t remote = frame[len - 2];
    return remote == checksumSum(frame, len - 2) ||
           remote == checksumXor(frame, len - 2);
}

// Build a 20-byte read request (sum checksum by default, XOR for old GW).
inline void buildReadFrame(uint8_t cmd, uint8_t* out, bool useXor = false) {
    memset(out, 0, NEEY_REQUEST_LEN);
    out[0] = NEEY_SOF_REQ_1;
    out[1] = NEEY_SOF_REQ_2;
    out[2] = NEEY_DEVICE_ADDR;
    out[3] = NEEY_FUNC_READ;
    out[4] = cmd;
    out[5] = 0x00;  // register address
    out[6] = NEEY_REQUEST_LEN & 0xFF;
    out[7] = (NEEY_REQUEST_LEN >> 8) & 0xFF;
    out[18] = useXor ? checksumXor(out, 18) : checksumSum(out, 18);
    out[19] = NEEY_END_OF_FRAME;
}

inline uint16_t u16LE(const uint8_t* p, int off) {
    return (uint16_t)p[off] | ((uint16_t)p[off + 1] << 8);
}

inline uint32_t u32LE(const uint8_t* p, int off) {
    return (uint32_t)p[off] |
           ((uint32_t)p[off + 1] << 8) |
           ((uint32_t)p[off + 2] << 16) |
           ((uint32_t)p[off + 3] << 24);
}

inline uint32_t u24LE(const uint8_t* p, int off) {
    return (uint32_t)p[off] |
           ((uint32_t)p[off + 1] << 8) |
           ((uint32_t)p[off + 2] << 16);
}

inline float f32LE(const uint8_t* p, int off) {
    uint32_t raw = u32LE(p, off);
    float f = 0.0f;
    memcpy(&f, &raw, sizeof(f));
    return f;
}

// Stream parser for response frames (handles fragmented notifications).
class Parser {
public:
    void reset() { len = 0; expected = 0; }

    // Feed one byte. Returns true when a complete, valid frame is available;
    // frame/outLen point to the internal buffer until the next feed/reset.
    bool feed(uint8_t b, const uint8_t*& frame, uint16_t& outLen) {
        if (len == 0) {
            if (b == NEEY_SOF_RESP_1) buf[len++] = b;
            return false;
        }
        if (len == 1) {
            if (b == NEEY_SOF_RESP_2) {
                buf[len++] = b;
            } else if (b == NEEY_SOF_RESP_1) {
                // stay in state 1 waiting for 0xAA
            } else {
                len = 0;
            }
            return false;
        }

        if (len >= NEEY_MAX_FRAME) {
            reset();
            return false;
        }
        buf[len++] = b;

        if (len == 8) {
            expected = u16LE(buf, 6);
            if (expected < NEEY_MIN_FRAME || expected > NEEY_MAX_FRAME) {
                reset();
                return false;
            }
        }
        if (expected != 0 && len >= expected) {
            if (buf[expected - 1] == NEEY_END_OF_FRAME &&
                checksumValid(buf, expected)) {
                frame = buf;
                outLen = expected;
                reset();
                return true;
            }
            reset();
        }
        return false;
    }

    uint16_t lastLen() const { return len; }

private:
    uint8_t buf[NEEY_MAX_FRAME]{};
    uint16_t len = 0;
    uint16_t expected = 0;
};

}  // namespace NeeyProto
