#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
#include "../src/bms/seplos/SeplosV3Protocol.h"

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

static bool near(float a, float b, float eps = 0.0001f) {
    return (a > b ? a - b : b - a) <= eps;
}

static std::vector<uint8_t> frameFromParser(const std::vector<uint8_t>& bytes) {
    SeplosV3Proto::Parser p;
    bool got = false;
    for (size_t i = 0; i < bytes.size(); i++) {
        if (p.feed(bytes[i])) {
            got = true;
            break;
        }
    }
    assert(got);
    return std::vector<uint8_t>(p.frame(), p.frame() + p.frameLen());
}

int main() {
    // Request CRC validity + exact fixture request check
    uint8_t req[8];
    assert(SeplosV3Proto::buildRead(0, SeplosV3Proto::FUNC_READ_REGS,
                                    SeplosV3Proto::REG_EIA, SeplosV3Proto::CNT_EIA,
                                    req, sizeof(req)) == 8);
    uint16_t crc = (uint16_t)(req[6] | ((uint16_t)req[7] << 8));
    assert(crc == SeplosV3Proto::crc16Modbus(req, 6));

    // EIA / EIB / EIC (real capture, aiobmsble seplos_bms test)
    auto eia = frameFromParser(fromHex(
        "00043414720000ffbdffff346400006d60000000d500006d60000000010000000000000708000007080000024001d00002000901df03e7b336"));
    auto eib = frameFromParser(fromHex(
        "00042c0cc90cc600020007147214720000000000fa00ee00f40000000101df01df000903e7010a010a010a000000005796"));
    auto eic = frameFromParser(fromHex(
        "00010a010000000000000300007e35"));
    auto pia1 = frameFromParser(fromHex(
        "0104221472fd3034646d6000d501df03e700090cc70b9f0cc80cc60ba50b99000000b400b46ff3"));
    auto pib1 = frameFromParser(fromHex(
        "0104340cc80cc80cc80cc70cc70cc70cc70cc60cc60cc70cc70cc70cc70cc80cc80cc80ba50b990b9a0ba40aab0aab0aab0aab0bc40bb5971f"));
    assert(eia.size() == 57 && eib.size() == 49 && eic.size() == 15);
    assert(pia1.size() == 39 && pib1.size() == 57);

    SeplosV3Proto::Parser p;
    SeplosV3Proto::Frame f;
    auto feedAll = [&](const std::vector<uint8_t>& b) {
        bool ok = false;
        for (uint8_t x : b) {
            if (p.feed(x)) { ok = true; break; }
        }
        assert(ok);
        SeplosV3Proto::fillFrame(p, f);
    };

    feedAll(eia);
    assert(f.device == 0 && f.payloadLen == 52);
    SeplosV3Proto::SystemData sys;
    assert(SeplosV3Proto::parseEIA(f.payload, f.payloadLen, sys));
    assert(near(sys.voltage, 52.34f));
    assert(near(sys.current, -6.7f));
    assert(near(sys.capacityRemaining, 134.12f));
    assert(near(sys.designCapacity, 280.0f));
    assert(near(sys.soc, 47.9f));
    assert(near(sys.soh, 99.9f));
    assert(sys.packCount == 2);
    assert(sys.cycleCount == 9);

    feedAll(eib);
    assert(f.device == 0 && f.payloadLen == 44);
    assert(SeplosV3Proto::parseEIB(f.payload, f.payloadLen, sys));
    assert(near(sys.maxCellVoltage, 3.273f));
    assert(near(sys.minCellVoltage, 3.270f));
    assert(sys.maxCellId == 2 && sys.minCellId == 7);

    feedAll(eic);
    assert(f.device == 0 && f.payloadLen == 10);
    assert(SeplosV3Proto::parseEIC(f.payload, f.payloadLen, sys));
    assert(!sys.hasProblem());
    assert(sys.dischargeFet);
    assert(sys.chargeFet);
    assert(!sys.heater);
    assert(!sys.balancer);

    feedAll(pia1);
    assert(f.device == 1 && f.payloadLen == 34);
    SeplosV3Proto::PackData pack;
    assert(SeplosV3Proto::parsePIA(f.payload, f.payloadLen, pack));
    assert(near(pack.voltage, 52.34f));
    assert(near(pack.current, -7.2f));
    assert(near(pack.capacityRemaining, 134.12f));
    assert(near(pack.designCapacity, 280.0f));
    assert(near(pack.soc, 47.9f));
    assert(near(pack.soh, 99.9f));
    assert(pack.cycleCount == 9);

    feedAll(pib1);
    assert(f.device == 1 && f.payloadLen == 52);
    assert(SeplosV3Proto::parsePIB(f.payload, f.payloadLen, pack));
    assert(pack.numCells == 16);
    assert(near(pack.cellVoltages[0], 3.272f));
    assert(near(pack.cellVoltages[7], 3.270f));
    assert(near(pack.cellVoltages[15], 3.272f));
    assert(pack.tempCount == 6);
    assert(near(pack.temperatures[0], 25.0f));
    assert(near(pack.temperatures[1], 23.8f));
    assert(near(pack.temperatures[2], 23.9f));
    assert(near(pack.temperatures[3], 24.9f));
    assert(near(pack.temperatures[4], 28.1f));
    assert(near(pack.temperatures[5], 26.6f));

    // EIC alarm decoding (masked problem_code) + status-only frame
    auto eicProb = frameFromParser(fromHex("00010a01ffffffffffff03ffff4a75"));
    feedAll(eicProb);
    assert(SeplosV3Proto::parseEIC(f.payload, f.payloadLen, sys));
    assert(sys.hasProblem());
    assert(sys.problem[0] != 0); // TB02 voltage event byte
    assert(sys.dischargeFet && sys.chargeFet); // states byte 0x03 at offset 7

    // EIC with only operating-status bits must not report a problem
    auto status = fromHex("00010a");
    uint8_t stPayload[10] = {0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x43,0x00,0x00};
    status.insert(status.end(), stPayload, stPayload + 10);
    uint16_t crc2 = SeplosV3Proto::crc16Modbus(status.data(), (int)status.size());
    status.push_back((uint8_t)(crc2 & 0xFF));
    status.push_back((uint8_t)(crc2 >> 8));
    feedAll(status);
    assert(SeplosV3Proto::parseEIC(f.payload, f.payloadLen, sys));
    assert(!sys.hasProblem());
    assert(sys.dischargeFet && sys.chargeFet);

    // Corrupt CRC must not emit a frame
    auto bad = eia;
    bad[bad.size() - 1] ^= 0xFF;
    SeplosV3Proto::Parser pBad;
    bool emitted = false;
    for (uint8_t b : bad) if (pBad.feed(b)) emitted = true;
    assert(!emitted);

    printf("Seplos V3 protocol tests: ALL PASS\n");
    return 0;
}
