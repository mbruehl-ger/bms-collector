// Host-side unit test for JbdProtocol.h (compile with g++, no Arduino needed)
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "../src/bms/jbd/JbdProtocol.h"

static std::vector<uint8_t> makeResponse(uint8_t reg, const std::vector<uint8_t>& data, bool corruptCrc = false) {
    std::vector<uint8_t> f;
    f.push_back(JBD_START_BYTE);
    f.push_back(reg);
    f.push_back(0x00); // status OK
    f.push_back((uint8_t)data.size());
    f.insert(f.end(), data.begin(), data.end());
    uint8_t crcBuf[2 + 64];
    crcBuf[0] = 0x00;
    crcBuf[1] = (uint8_t)data.size();
    memcpy(crcBuf + 2, data.data(), data.size());
    uint16_t crc = JbdProto::checksum(crcBuf, 2 + (uint16_t)data.size());
    if (corruptCrc) crc ^= 0x0001;
    f.push_back((crc >> 8) & 0xFF);
    f.push_back(crc & 0xFF);
    f.push_back(JBD_STOP_BYTE);
    return f;
}

int main() {
    // 1) READ frame: CRC covers ADDR+LEN only (CMD 0xA5 excluded)
    uint8_t frame[16];
    JbdProto::buildReadFrame(JBD_REG_BASIC_INFO, frame);
    const uint8_t expected03[7] = {0xDD, 0xA5, 0x03, 0x00, 0xFF, 0xFD, 0x77};
    assert(memcmp(frame, expected03, 7) == 0);
    assert(JbdProto::readFrameLen() == 7);

    JbdProto::buildReadFrame(JBD_REG_CELL_VOLTAGES, frame);
    // sum(04 00) = 4 -> 0x10000 - 4 = 0xFFFC
    assert(frame[0] == 0xDD && frame[1] == 0xA5 && frame[2] == 0x04 && frame[3] == 0x00);
    assert(frame[4] == 0xFF && frame[5] == 0xFC && frame[6] == 0x77);

    // 2) WRITE frame: CRC covers ADDR+LEN+DATA, excludes CMD 0x5A
    uint8_t wdata[1] = {0x01};
    uint8_t wlen = JbdProto::buildWriteFrame(JBD_REG_MOSFET_CTL, wdata, 1, frame);
    assert(wlen == 8);
    uint8_t wcrcBuf[3] = {JBD_REG_MOSFET_CTL, 0x01, 0x01};
    uint16_t wcrc = JbdProto::checksum(wcrcBuf, 3);
    assert(frame[5] == ((wcrc >> 8) & 0xFF) && frame[6] == (wcrc & 0xFF));
    assert(frame[7] == 0x77);

    // 3) Big-endian helpers
    uint8_t be[4] = {0x12, 0x34, 0xFF, 0xFE};
    assert(JbdProto::u16BE(be, 0) == 0x1234);
    assert(JbdProto::u16BE(be, 2) == 0xFFFE);
    assert(JbdProto::s16BE(be, 2) == -2);

    // 4) Parse valid 0x03 response (23 data bytes)
    std::vector<uint8_t> d03(23, 0);
    // voltage 53.20 V = 5320 = 0x14C8
    d03[0] = 0x14; d03[1] = 0xC8;
    // current -12.34 A = -1234 = 0xFB2E
    d03[2] = 0xFB; d03[3] = 0x2E;
    // soc 85, numCells 17, nNtc 1
    d03[19] = 85; d03[20] = 0x03; d03[21] = 17; d03[22] = 1;
    auto resp = makeResponse(JBD_REG_BASIC_INFO, d03);

    JbdProto::RxParser p;
    bool done = false;
    for (uint8_t b : resp) done = p.feed(b);
    assert(done);
    assert(p.frameComplete && p.crcOk && p.isResponse);
    assert(p.addr == JBD_REG_BASIC_INFO && p.status == 0 && p.len == 23);
    assert(JbdProto::u16BE(p.data, 0) == 5320);
    assert(JbdProto::s16BE(p.data, 2) == -1234);
    assert(p.data[19] == 85 && p.data[21] == 17);

    // 5) Reject bad CRC
    auto bad = makeResponse(JBD_REG_CELL_VOLTAGES, std::vector<uint8_t>(34, 0x0D), true);
    p.reset();
    done = false;
    for (uint8_t b : bad) done = p.feed(b);
    assert(done);
    assert(!p.crcOk && !p.isResponse);

    // 6) Resync after garbage bytes
    p.reset();
    done = false;
    std::vector<uint8_t> noisy = {0x00, 0x11, 0x22, 0x33};
    noisy.insert(noisy.end(), resp.begin(), resp.end());
    for (uint8_t b : noisy) done = p.feed(b);
    assert(done && p.crcOk && p.isResponse && p.addr == JBD_REG_BASIC_INFO);

    // 7) JBD auth frames (FF AA protocol, no 0x77 terminator)
    uint8_t af[24];
    size_t an = JbdAuthProto::buildAppKeyFrame(af);
    const uint8_t expAppKey[11] = {0xFF,0xAA,0x15,0x06,0x30,0x30,0x30,0x30,0x30,0x30,0x3B};
    assert(an == 11 && memcmp(af, expAppKey, 11) == 0);

    an = JbdAuthProto::buildGetRandomFrame(af);
    const uint8_t expRandReq[5] = {0xFF,0xAA,0x17,0x00,0x17};
    assert(an == 5 && memcmp(af, expRandReq, 5) == 0);

    // MAC a4:c1:37:04:2d:be, password 123412, random 0x61
    uint8_t mac[6] = {0xA4,0xC1,0x37,0x04,0x2D,0xBE};
    an = JbdAuthProto::buildUserPasswordFrame(af, mac, "123412", 0x61);
    const uint8_t expPwd[11] = {0xFF,0xAA,0x18,0x06,0xF6,0x54,0x65,0x91,0x7D,0xED,0xC8};
    assert(an == 11 && memcmp(af, expPwd, 11) == 0);

    // Root password, random 0x37
    an = JbdAuthProto::buildRootPasswordFrame(af, mac, 0x37);
    const uint8_t expRoot[20] = {0xFF,0xAA,0x1D,0x0F,0x25,0xBA,0xAA,0x9D,0x90,0x05,
                                 0xAE,0x9B,0x58,0x77,0x5A,0x69,0x67,0x69,0x6A,0xFC};
    assert(an == 20 && memcmp(af, expRoot, 20) == 0);

    // Auth RX parser: app key accepted, password required
    JbdAuthProto::RxParser ap;
    const uint8_t authResp[6] = {0xFF,0xAA,0x15,0x01,0x00,0x16};
    bool authDone = false;
    for (int i = 0; i < 6; i++) authDone = ap.feed(authResp[i]);
    assert(authDone && ap.crcOk && ap.cmd == 0x15 && ap.len == 1 && ap.data[0] == 0x00);

    // Auth RX parser rejects bad checksum
    ap.reset();
    const uint8_t badAuth[6] = {0xFF,0xAA,0x18,0x01,0x00,0x1A};
    authDone = false;
    for (int i = 0; i < 6; i++) authDone = ap.feed(badAuth[i]);
    assert(authDone && !ap.crcOk);

    printf("jbd_protocol_test: all tests passed\n");
    return 0;
}
