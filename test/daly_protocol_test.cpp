#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../src/bms/daly/DalyProtocol.h"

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

int main() {
    // Requests (real captures from aiobmsble tests)
    uint8_t req[8];
    assert(DalyProto::buildRead(DalyProto::ADDR_D2, 0, 0x3E, req, sizeof(req)) == 8);
    assert(toHex(req, 8) == "d2030000003ed7b9");

    assert(DalyProto::buildRead(DalyProto::ADDR_X81, 0x0000, 0x0040, req, sizeof(req)) == 8);
    assert(toHex(req, 8) == "8103000000405bfa");
    assert(DalyProto::buildRead(DalyProto::ADDR_X81, 0x0041, 0x003E, req, sizeof(req)) == 8);
    assert(toHex(req, 8) == "81030041003e8bce");

    // D2 real capture (4S, 4 temps, aiobmsble test_daly_bms)
    auto d2 = fromHex(
        "d2037c101f10291033103d0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000003c003d003e003f0000000000000000008c754e0384103d101f0000000000000d80000400040039000100000001102e0141002a0000000000000000a0df");
    assert(d2.size() == 129);
    const uint8_t* payload = nullptr;
    assert(DalyProto::parseReadResponse(d2.data(), (int)d2.size(), DalyProto::ADDR_D2, 124, &payload));
    DalyProto::Data d;
    assert(DalyProto::decodeD2(payload, 124, d));
    assert(near(d.voltage, 14.0f));
    assert(near(d.current, 3.0f));
    assert(near(d.soc, 90.0f));
    assert(near(d.capacityRemaining, 345.6f));
    assert(near(d.deltaCellVoltage, 0.321f));
    assert(d.cycleCount == 57);
    assert(d.numCells == 4);
    assert(d.tempCount == 4);
    assert(near(d.cellVoltages[0], 4.127f));
    assert(near(d.cellVoltages[1], 4.137f));
    assert(near(d.cellVoltages[2], 4.147f));
    assert(near(d.cellVoltages[3], 4.157f));
    assert(near(d.temperatures[0], 20.0f));
    assert(near(d.temperatures[1], 21.0f));
    assert(near(d.temperatures[2], 22.0f));
    assert(near(d.temperatures[3], 23.0f));
    assert(d.balancingMask == 1);
    assert(!d.chargeFet);
    assert(d.dischargeFet);
    assert(d.problemCode == 0);

    // Corrupt CRC and wrong address must be rejected
    std::vector<uint8_t> bad = d2;
    bad.back() ^= 0xFF;
    assert(!DalyProto::parseReadResponse(bad.data(), (int)bad.size(), DalyProto::ADDR_D2, 124, &payload));
    assert(!DalyProto::parseReadResponse(d2.data(), (int)d2.size(), DalyProto::RESP_X81, 124, &payload));
    assert(!DalyProto::parseReadResponse(d2.data(), (int)d2.size(), DalyProto::ADDR_D2, 120, &payload));

    // X81 real capture (4S) – two blocks
    auto x81a = fromHex(
        "5103800cd10c900ca30cd40000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000ff00ff00ff00ff00ff00ff00ff00ff0082752800700048000400020cd400047201");
    auto x81b = fromHex(
        "51037c0002004400ff000000ff0000000000000000000000c9000000007530000000000000000100010000000000000cba00090000004500ff000000000000000075301a06050922104aec00000000000000000000753000300070000000000000000200008000000075300b7dfffefffe00007ff6ffffffffffffffff0002307a");
    assert(x81a.size() == 133 && x81b.size() == 129);
    const uint8_t* pa = nullptr;
    const uint8_t* pb = nullptr;
    assert(DalyProto::parseReadResponse(x81a.data(), (int)x81a.size(), DalyProto::RESP_X81, 128, &pa));
    assert(DalyProto::parseReadResponse(x81b.data(), (int)x81b.size(), DalyProto::RESP_X81, 124, &pb));
    DalyProto::Data x;
    assert(DalyProto::decodeX81(pa, 128, pb, 124, x));
    assert(near(x.voltage, 13.0f));
    assert(near(x.current, -0.8f));
    assert(near(x.soc, 11.2f));
    assert(near(x.capacityRemaining, 20.1f));
    assert(x.cycleCount == 0);
    assert(x.numCells == 4);
    assert(near(x.cellVoltages[0], 3.281f));
    assert(near(x.cellVoltages[1], 3.216f));
    assert(near(x.cellVoltages[2], 3.235f));
    assert(near(x.cellVoltages[3], 3.284f));
    assert(near(x.deltaCellVoltage, 0.068f));
    assert(x.tempCount == 2);
    assert(near(x.temperatures[0], 215.0f)); // upstream aiobmsble decoding of raw 0x00ff
    assert(x.chargeFet);
    assert(x.dischargeFet);
    assert(!x.heater);
    assert(x.hasHeater);
    assert(x.balancingMask == 0);
    assert(x.problemCode == 0);

    printf("Daly protocol tests: ALL PASS\n");
    return 0;
}
