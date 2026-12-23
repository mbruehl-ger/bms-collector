#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
#include "../src/bms/pace/PaceProtocol.h"

static std::vector<uint8_t> fromHex(const std::string& s) {
    std::vector<uint8_t> out;
    int hi = -1;
    for (char c : s) {
        int v = -1;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        if (v < 0) continue;
        if (hi < 0) hi = v;
        else { out.push_back((uint8_t)((hi << 4) | v)); hi = -1; }
    }
    return out;
}

static std::string toHex(const uint8_t* p, int n) {
    static const char* h = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < n; i++) { s += h[p[i] >> 4]; s += h[p[i] & 15]; }
    return s;
}

static bool near(float a, float b, float eps = 0.0001f) {
    return (a > b ? a - b : b - a) <= eps;
}

static std::vector<uint8_t> frameFromParser(const std::vector<uint8_t>& bytes) {
    PaceProto::Parser p;
    bool got = false;
    for (uint8_t b : bytes) {
        if (p.feed(b)) { got = true; break; }
    }
    assert(got);
    return std::vector<uint8_t>(p.frame(), p.frame() + p.frameLen());
}

int main() {
    // Build exact request frames captured from the official app
    uint8_t req[32];
    int n = PaceProto::buildCommand(PaceProto::CMD_SYS_INFO, nullptr, 0, req, sizeof(req));
    assert(n == 11);
    assert(toHex(req, n) == "9a00000a0000000019519d");
    uint8_t b0101[2] = {0x01, 0x01};
    n = PaceProto::buildCommand(PaceProto::CMD_PACK_INFO, b0101, 2, req, sizeof(req));
    assert(n == 13);
    assert(toHex(req, n) == "9a00000a0100000201011b9c9d");
    n = PaceProto::buildCommand(PaceProto::CMD_CELL_INFO, b0101, 2, req, sizeof(req));
    assert(toHex(req, n) == "9a00000a020000020101289c9d");

    // Real capture responses (aiobmsble pace_bms test)
    auto sysFrame = frameFromParser(fromHex(
        "9a00000a0000003301fffffe59000014b500001ce800002710000027104a64000000ef000000000000000001080cef01100cec01030b8e01010b8999169d"));
    auto packFrame = frameFromParser(fromHex(
        "9a00000a0100002b02fe8014b61cff271027104a6400ef000000000000000014d70000030b8e010b890b930b9c0a0cf0100ceca4b49d"));
    auto cellFrame = frameFromParser(fromHex(
        "9a00000a020000440214b6100cee0b890cec0b8b0cee0b8e0cef0b8b0cef00000cee00000cef00000cef00000cef00000cf000000cef00000cee00000cee00000cef00000cee00000cec000032a19d"));
    auto balFrame = frameFromParser(fromHex(
        "9a00000a0300000d020000260600b71f0000000000fceb9d"));

    PaceProto::Parser p;
    PaceProto::Frame f;
    auto feedAll = [&](const std::vector<uint8_t>& b) {
        bool ok = false;
        for (uint8_t x : b) {
            if (p.feed(x)) { ok = true; break; }
        }
        assert(ok);
        PaceProto::fillFrame(p, f);
    };

    feedAll(sysFrame);
    assert(f.payloadLen == 51);
    PaceProto::SysData sys;
    assert(PaceProto::parseSysInfo(f.payload, f.payloadLen, sys));
    assert(sys.packCount == 1);
    assert(near(sys.current, -4.23f));
    assert(near(sys.voltage, 53.01f));
    assert(near(sys.capacityRemaining, 74.0f));
    assert(near(sys.designCapacity, 100.0f));
    assert(near(sys.soc, 74.0f));
    assert(near(sys.soh, 100.0f));
    assert(sys.cycleCount == 239);
    assert(sys.hasTemps);
    assert(near(sys.maxCellTemp, 22.7f));
    assert(near(sys.minCellTemp, 22.2f));

    feedAll(packFrame);
    assert(f.payloadLen == 43);
    PaceProto::PackData pack;
    assert(PaceProto::parsePackInfo(f.payload, f.payloadLen, pack));
    assert(near(pack.current, -3.84f));
    assert(near(pack.voltage, 53.02f));
    assert(near(pack.capacityRemaining, 74.23f));
    assert(near(pack.designCapacity, 100.0f));
    assert(near(pack.soc, 74.0f));
    assert(near(pack.soh, 100.0f));
    assert(pack.cycleCount == 239);

    feedAll(cellFrame);
    assert(f.payloadLen == 68);
    PaceProto::CellData cells;
    assert(PaceProto::parseCellInfo(f.payload, f.payloadLen, cells));
    assert(cells.numCells == 16);
    assert(near(cells.cellVoltages[0], 3.310f));
    assert(near(cells.cellVoltages[1], 3.308f));
    assert(near(cells.cellVoltages[3], 3.311f));
    assert(near(cells.cellVoltages[9], 3.312f));
    assert(near(cells.cellVoltages[15], 3.308f));
    assert(cells.tempCount == 4);
    assert(near(cells.temperatures[0], 22.2f));
    assert(near(cells.temperatures[1], 22.4f));
    assert(near(cells.temperatures[2], 22.7f));
    assert(near(cells.temperatures[3], 22.4f));

    feedAll(balFrame);
    assert(f.payloadLen == 13);
    PaceProto::BalanceData bal;
    assert(PaceProto::parseBalance(f.payload, f.payloadLen, bal));
    assert(bal.mask == 0x1FB7);

    // Corrupt CRC rejected
    auto bad = sysFrame;
    bad[bad.size() - 2] ^= 0xFF;
    PaceProto::Parser pBad;
    bool emitted = false;
    for (uint8_t x : bad) if (pBad.feed(x)) emitted = true;
    assert(!emitted);

    printf("Pace protocol tests: ALL PASS\n");
    return 0;
}
