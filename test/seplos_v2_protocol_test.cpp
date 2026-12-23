#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
#include "../src/bms/seplos/SeplosV2Protocol.h"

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
    uint8_t req[32];
    uint8_t data[1] = {0x00};
    int n = SeplosV2Proto::buildCommand(SeplosV2Proto::CMD_MACHINE, data, 1, req, sizeof(req));
    assert(n == 11);
    assert(toHex(req, n) == "7e10004661000100f7c10d");
    n = SeplosV2Proto::buildCommand(SeplosV2Proto::CMD_INFO, nullptr, 0, req, sizeof(req));
    assert(n == 10);
    assert(toHex(req, n) == "7e1000465100003a7f0d");

    // Real 0x61 machine frame (16S, aiobmsble seplos_v2 test)
    auto frame = fromHex(
        "7e14006100006a0000100d440d470d4c0d470d450d460d460d580d580d590d480d440d480d430d480d47060b930b920b900b950bd00ba0049c1543749d0676c003d676c000d603e81546000000000000000000000000000000000000000000000000020308000000000000000000020000d8c30d");
    assert(frame.size() == 116);

    // Feed in BLE-sized chunks + leading junk to exercise parser resync/fragmentation
    SeplosV2Proto::Parser parser;
    bool got = false;
    std::vector<uint8_t> stream;
    stream.push_back(0x00); stream.push_back(0xAA);
    stream.insert(stream.end(), frame.begin(), frame.end());
    for (size_t i = 0; i < stream.size(); i++) {
        if (parser.feed(stream[i])) {
            got = true;
            assert(parser.frameLen() == 116);
            break;
        }
    }
    assert(got);

    SeplosV2Proto::MachineData m;
    assert(SeplosV2Proto::parseMachine(parser.frame(), parser.frameLen(), m));
    assert(near(m.voltage, 54.43f));
    assert(near(m.current, 11.8f));
    assert(near(m.soc, 98.2f));
    assert(near(m.capacityRemaining, 298.53f));
    assert(near(m.designCapacity, 304.0f));
    assert(near(m.soh, 100.0f));
    assert(m.cycleCount == 214);
    assert(m.numCells == 16);
    assert(m.tempCount == 6);
    assert(near(m.cellVoltages[0], 3.396f));
    assert(near(m.cellVoltages[1], 3.399f));
    assert(near(m.cellVoltages[2], 3.404f));
    assert(near(m.cellVoltages[7], 3.416f));
    assert(near(m.cellVoltages[15], 3.399f));
    assert(near(m.temperatures[0], 23.2f));
    assert(near(m.temperatures[1], 23.1f));
    assert(near(m.temperatures[2], 22.9f));
    assert(near(m.temperatures[3], 23.4f));
    assert(near(m.temperatures[4], 29.3f));
    assert(near(m.temperatures[5], 24.5f));
    assert(m.chargeFet);
    assert(m.dischargeFet);
    assert(!m.heater);
    assert(m.balancingMask == 2);
    assert(m.problemCode == 0);

    // Info 0x51 frame
    auto infoFrame = fromHex(
        "7e14005100002443414e3a504e475f4459455f4c7578705f544242313130312d5350373620100601014601a26c0d");
    SeplosV2Proto::Info info;
    assert(SeplosV2Proto::parseInfo(infoFrame.data(), (int)infoFrame.size(), info));
    assert(std::string(info.model) == "B1101-SP76");
    assert(info.swMajor == 16 && info.swMinor == 6);
    assert(info.packCount == 1);

    // Corrupt CRC frame must not be emitted
    auto bad = frame;
    bad[bad.size() - 2] ^= 0xFF;
    SeplosV2Proto::Parser p2;
    bool emitted = false;
    for (uint8_t b : bad) {
        if (p2.feed(b)) emitted = true;
    }
    assert(!emitted);

    printf("Seplos V2 protocol tests: ALL PASS\n");
    return 0;
}
