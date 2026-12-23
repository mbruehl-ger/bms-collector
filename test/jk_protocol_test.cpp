// Host-side unit test for JkProtocol.h (compile with g++, no Arduino needed)
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include "JkProtocol.h"

using namespace JkProto;

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static void put16(uint8_t* p, int off, uint16_t v) {
    p[off] = v & 0xFF; p[off + 1] = (v >> 8) & 0xFF;
}
static void put32(uint8_t* p, int off, uint32_t v) {
    p[off] = v & 0xFF; p[off + 1] = (v >> 8) & 0xFF;
    p[off + 2] = (v >> 16) & 0xFF; p[off + 3] = (v >> 24) & 0xFF;
}
static void finishFrame(uint8_t* f, uint8_t type) {
    f[0] = 0x55; f[1] = 0xAA; f[2] = 0xEB; f[3] = 0x90; f[4] = type;
    f[299] = checksumSum(f, 299);
}

static std::vector<uint8_t> fromHex(const char* hex) {
    std::vector<uint8_t> out;
    size_t n = strlen(hex);
    for (size_t i = 0; i + 1 < n; i += 2) {
        auto nib = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return 0;
        };
        out.push_back((uint8_t)((nib(hex[i]) << 4) | nib(hex[i + 1])));
    }
    return out;
}

int main() {
    // 1) Request frames: header, cmd, zero padding, 8-bit sum
    uint8_t req[JK_REQUEST_LEN];
    buildRequest(0x97, req);
    CHECK(req[0] == 0xAA && req[1] == 0x55 && req[2] == 0x90 && req[3] == 0xEB);
    CHECK(req[4] == 0x97 && req[5] == 0x00);
    CHECK(req[19] == 0x11);
    buildRequest(0x96, req);
    CHECK(req[4] == 0x96 && req[19] == 0x10);

    // 2) Device info parsing (new + legacy firmware strings)
    uint8_t info[JK_FRAME_LEN]{};
    memcpy(info + 6, "JK_B2A8S20P", 11);
    memcpy(info + 22, "11.0", 4);
    memcpy(info + 30, "11.50", 5);
    memcpy(info + 46, "JK-Test", 7);
    info[298] = 2;
    finishFrame(info, 0x03);
    DeviceInfo di;
    CHECK(parseDeviceInfo(info, di));
    CHECK(di.swMajor == 11);
    CHECK(strcmp(di.model, "JK_B2A8S20P") == 0);
    CHECK(strcmp(di.swVersion, "11.50") == 0);
    CHECK(strcmp(di.name, "JK-Test") == 0);
    CHECK(di.protocolByte == 2);

    memset(info + 30, 0, 8);
    memcpy(info + 30, "10.07", 5);
    finishFrame(info, 0x03);
    CHECK(parseDeviceInfo(info, di) && di.swMajor == 10);

    // 3) Settings parsing (cell count + capacity + switches)
    uint8_t settings[JK_FRAME_LEN]{};
    settings[114] = 16;
    put32(settings, 130, 81000);
    put32(settings, 118, 1);
    put32(settings, 122, 1);
    put32(settings, 126, 1);
    finishFrame(settings, 0x01);
    Settings st;
    CHECK(parseSettings(settings, st));
    CHECK(st.numCells == 16);
    CHECK(fabsf(st.capacityAh - 81.0f) < 0.01f);
    CHECK(st.chargeSwitch && st.dischargeSwitch && st.balanceSwitch);

    // 4) Legacy JK02_24S real capture (syssi 16S frame, firmware < 11 layout)
    const char* legacyHex =
"55AAEB90028CFF0C010D010DFF0C010D010DFF0C010D010D010D010DFF0C010D010D010D010D00000000000000000000000000000000FFFF0000000D000000009D0196018C0187018401840183018401850181018301860182018201830185010000000000000000000000000000000000000000000003D000000000000000000000BE00BF00D2000000000000548E0B0100683C0100000000003D04000064007904CA0310000101AA06000000000000000000000000070001000000D50200000000AED63B400000000058AAFDFF0000000100020000ECE64F00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000CD";
    auto legacy = fromHex(legacyHex);
    CHECK(legacy.size() == 300);
    Status ls;
    CHECK(decodeStatus(legacy.data(), false, 16, ls));
    CHECK(ls.numCells == 16);
    CHECK(fabsf(ls.packVoltage - 53.251f) < 0.002f);
    CHECK(fabsf(ls.current - 0.0f) < 0.001f);
    CHECK(ls.soc == 84);
    CHECK(fabsf(ls.capacityRemaining - 68.494f) < 0.002f);
    CHECK(fabsf(ls.capacityFull - 81.0f) < 0.002f);
    CHECK(ls.cycleCount == 0);
    CHECK(ls.hasTemp1 && fabsf(ls.temperature1 - 19.0f) < 0.01f);
    CHECK(ls.hasTemp2 && fabsf(ls.temperature2 - 19.1f) < 0.01f);
    CHECK(fabsf(ls.mosTemperature - 21.0f) < 0.01f);
    CHECK(ls.chargeFet && ls.dischargeFet);
    CHECK(ls.alarms == 0 && !ls.wireResistanceAlarm);
    CHECK(fabsf(ls.cellVoltages[0] - 3.327f) < 0.001f);
    CHECK(fabsf(ls.cellVoltages[15] - 3.329f) < 0.001f);
    CHECK(fabsf(ls.cellResistances[0] - 413.0f) < 0.1f);
    CHECK(fabsf(ls.avgCellVoltage - 3.3284f) < 0.001f);
    CHECK(fabsf(ls.deltaCellVoltage - 0.002f) < 0.001f);

    // 5) Current JK02_32S layout (synthetic frame)
    uint8_t status[JK_FRAME_LEN]{};
    for (int i = 0; i < 16; i++) put16(status, 6 + 2 * i, (uint16_t)(3300 + i * 5));
    for (int i = 0; i < 16; i++) put16(status, 80 + 2 * i, (uint16_t)(10 + i));
    put32(status, 150, 53400);          // pack mV = cell sum (16*3.3 + 600mV)
    put32(status, 158, (uint32_t)12345);// +12.345 A (positive = charging)
    put16(status, 162, 255);            // T1 = 25.5 C
    put16(status, 164, 260);            // T2 = 26.0 C
    put16(status, 144, 300);            // MOS = 30.0 C
    put32(status, 166, (1u << 4) | (1u << 11) | (1u << 16));
    put16(status, 170, 500);            // bal current 0.5 A
    status[172] = 1;                    // balancing highest cell
    status[173] = 85;
    put32(status, 174, 70500);          // 70.5 Ah
    put32(status, 178, 80000);          // 80 Ah
    put32(status, 182, 5);
    put32(status, 146, 1u << 3);        // wire warning cell 4
    status[198] = 1; status[199] = 0;
    finishFrame(status, 0x02);
    Status ns;
    CHECK(decodeStatus(status, true, 16, ns));
    CHECK(ns.numCells == 16);
    CHECK(fabsf(ns.packVoltage - 53.400f) < 0.002f);
    CHECK(fabsf(ns.current - 12.345f) < 0.002f);
    CHECK(ns.soc == 85);
    CHECK(fabsf(ns.capacityRemaining - 70.5f) < 0.002f);
    CHECK(fabsf(ns.capacityFull - 80.0f) < 0.002f);
    CHECK(ns.cycleCount == 5);
    CHECK(ns.hasTemp1 && fabsf(ns.temperature1 - 25.5f) < 0.01f);
    CHECK(ns.hasTemp2 && fabsf(ns.temperature2 - 26.0f) < 0.01f);
    CHECK(fabsf(ns.mosTemperature - 30.0f) < 0.01f);
    CHECK(ns.alarms == ((1u << 4) | (1u << 11) | (1u << 16)));
    CHECK(ns.wireResistanceAlarm);
    CHECK(fabsf(ns.balanceCurrent - 0.5f) < 0.001f);
    CHECK(ns.balancerAction == 1);
    CHECK(ns.chargeFet && !ns.dischargeFet);
    CHECK(fabsf(ns.cellVoltages[15] - 3.375f) < 0.001f);
    CHECK(fabsf(ns.cellResistances[15] - 25.0f) < 0.1f);
    CHECK(ns.minCellIndex == 0 && ns.maxCellIndex == 15);
    CHECK(fabsf(ns.minCellVoltage - 3.300f) < 0.001f);
    CHECK(fabsf(ns.maxCellVoltage - 3.375f) < 0.001f);
    CHECK(fabsf(ns.deltaCellVoltage - 0.075f) < 0.001f);
    // Hint lower than actual live cells must still keep all cell voltages.
    CHECK(decodeStatus(status, true, 8, ns));
    CHECK(ns.numCells == 16);
    CHECK(fabsf(ns.cellVoltages[15] - 3.375f) < 0.001f);

    // 6) Implausible / corrupted frames rejected
    Status bad;
    status[173] = 150; finishFrame(status, 0x02);
    CHECK(!decodeStatus(status, true, 16, bad));
    status[173] = 85;
    status[158] = 0; status[159] = 0; status[160] = 0; status[161] = 0;
    status[150] = 0; status[151] = 0; status[152] = 0; status[153] = 0;
    put32(status, 150, 12000); // pack 12 V far from cell sum 53.4 V
    finishFrame(status, 0x02);
    CHECK(!decodeStatus(status, true, 16, bad));

    // 7) Parser: fragmentation, AT junk, bad CRC, resync, multiple frames
    Parser parser;
    const uint8_t* out = nullptr;
    uint16_t outLen = 0;
    bool got = false;
    std::vector<uint8_t> stream = {'A', 'T', '\r', '\n', 0x55, 0xAA, 0xEB, 0x99};
    stream.insert(stream.end(), legacy.begin(), legacy.end());
    stream.push_back(0x55); stream.push_back(0xAA); // partial header after frame
    size_t pos = 0;
    while (pos < stream.size()) {
        size_t chunk = (pos < 12) ? 1 : 23;
        if (chunk > stream.size() - pos) chunk = stream.size() - pos;
        for (size_t i = 0; i < chunk; i++) {
            if (parser.feed(stream[pos + i], out, outLen)) {
                got = true;
                CHECK(outLen == 300 && out[4] == 0x02);
            }
        }
        pos += chunk;
    }
    CHECK(got);

    // Bad CRC must not be emitted
    parser.reset();
    legacy[299] ^= 0x55;
    got = false;
    for (uint8_t b : legacy) {
        if (parser.feed(b, out, outLen)) got = true;
    }
    CHECK(!got);

    // Two valid frames back to back
    parser.reset();
    legacy[299] = checksumSum(legacy.data(), 299);
    int count = 0;
    for (int rep = 0; rep < 2; rep++) {
        for (uint8_t b : legacy) {
            if (parser.feed(b, out, outLen)) count++;
        }
    }
    CHECK(count == 2);

    if (fails == 0) printf("JK protocol tests: ALL PASS\n");
    else printf("JK protocol tests: %d FAILED\n", fails);
    return fails ? 1 : 0;
}
