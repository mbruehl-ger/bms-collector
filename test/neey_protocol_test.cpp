#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include "NeeyProtocol.h"

static void putF32LE(uint8_t* p, int off, float f) {
    uint32_t u = 0;
    memcpy(&u, &f, 4);
    p[off] = u & 0xFF;
    p[off + 1] = (u >> 8) & 0xFF;
    p[off + 2] = (u >> 16) & 0xFF;
    p[off + 3] = (u >> 24) & 0xFF;
}

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main() {
    // 1) Read frame checksums: sum (new EK) and XOR (old GW)
    uint8_t req[20];
    NeeyProto::buildReadFrame(NEEY_CMD_CELL_INFO, req, false);
    CHECK(req[0] == 0xAA && req[1] == 0x55 && req[2] == 0x11 && req[3] == 0x01);
    CHECK(req[4] == 0x02 && req[6] == 0x14 && req[7] == 0x00);
    CHECK(req[18] == 0x27 && req[19] == 0xFF);  // sum CRC for cell info

    NeeyProto::buildReadFrame(NEEY_CMD_CELL_INFO, req, true);
    CHECK(req[18] == 0xF9 && req[19] == 0xFF);  // XOR CRC for old GW

    // 2) Parser assembly from fragments + little-endian helpers
    std::vector<uint8_t> frame(300, 0);
    frame[0] = 0x55; frame[1] = 0xAA; frame[2] = 0x11; frame[3] = 0x01;
    frame[4] = 0x02; frame[5] = 0x00; frame[6] = 0x2C; frame[7] = 0x01;
    frame[8] = 0x38;
    for (int i = 0; i < 16; i++) putF32LE(frame.data(), 9 + i * 4, 3.2f + i * 0.01f);
    for (int i = 0; i < 16; i++) putF32LE(frame.data(), 105 + i * 4, 0.16f);
    putF32LE(frame.data(), 201, 51.2f);
    putF32LE(frame.data(), 205, 3.275f);
    putF32LE(frame.data(), 209, 0.15f);
    frame[215] = 0x0F;
    frame[216] = 0x05;  // balancing
    putF32LE(frame.data(), 217, 0.5f);
    putF32LE(frame.data(), 221, 25.5f);
    putF32LE(frame.data(), 225, 26.0f);
    frame[298] = NeeyProto::checksumSum(frame.data(), 298);
    frame[299] = 0xFF;

    NeeyProto::Parser parser;
    bool got = false;
    const uint8_t* out = nullptr;
    uint16_t outLen = 0;
    size_t pos = 0;
    while (pos < frame.size()) {
        // Feed in irregular chunks, including split preamble
        size_t chunk = (pos < 10) ? 1 : 17;
        if (chunk > frame.size() - pos) chunk = frame.size() - pos;
        for (size_t i = 0; i < chunk; i++) {
            if (parser.feed(frame[pos + i], out, outLen)) got = true;
        }
        pos += chunk;
    }
    CHECK(got);
    CHECK(outLen == 300);
    CHECK(out != nullptr && out[4] == 0x02);
    CHECK(fabsf(NeeyProto::f32LE(out, 9) - 3.2f) < 0.001f);
    CHECK(fabsf(NeeyProto::f32LE(out, 221) - 25.5f) < 0.01f);
    CHECK(fabsf(NeeyProto::f32LE(out, 225) - 26.0f) < 0.01f);
    CHECK(NeeyProto::u24LE(out, 229) == 0);

    // 3) XOR-checksum response accepted (old GW)
    frame[298] = NeeyProto::checksumXor(frame.data(), 298);
    parser.reset();
    got = false;
    for (size_t i = 0; i < frame.size(); i++) {
        if (parser.feed(frame[i], out, outLen)) got = true;
    }
    CHECK(got && outLen == 300);

    // 4) Bad checksum rejected
    frame[298] ^= 0x55;
    parser.reset();
    got = false;
    for (size_t i = 0; i < frame.size(); i++) {
        if (parser.feed(frame[i], out, outLen)) got = true;
    }
    CHECK(!got);

    if (fails == 0) printf("Neey protocol tests: ALL PASS\n");
    else printf("Neey protocol tests: %d FAILED\n", fails);
    return fails ? 1 : 0;
}
