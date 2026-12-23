#include <cassert>
#include <cstring>
#include <cstdio>
#include "MqttFormat.h"

int main() {
    using namespace MqttFormat;

    char base[96];
    baseTopic(base, sizeof(base), "venus", 0);
    assert(std::strcmp(base, "N/venus/battery/0") == 0);
    baseTopic(base, sizeof(base), "my.portal", 3);
    assert(std::strcmp(base, "N/my.portal/battery/3") == 0);
    baseTopic(base, sizeof(base), "", 2);
    assert(std::strcmp(base, "N/venus/battery/2") == 0);

    char buf[48];
    formatFloat(buf, sizeof(buf), 45.0f, 1);
    assert(std::strcmp(buf, "{\"value\":45.0}") == 0);
    formatFloat(buf, sizeof(buf), 24.47f, 2);
    assert(std::strcmp(buf, "{\"value\":24.47}") == 0);
    formatFloat(buf, sizeof(buf), -89.58f, 2);
    assert(std::strcmp(buf, "{\"value\":-89.58}") == 0);
    formatFloat(buf, sizeof(buf), -2190.5f, 1);
    assert(std::strcmp(buf, "{\"value\":-2190.5}") == 0);
    formatFloat(buf, sizeof(buf), 3.307f, 3);
    assert(std::strcmp(buf, "{\"value\":3.307}") == 0);
    formatFloat(buf, sizeof(buf), 0.0f / 0.0f, 2);
    assert(std::strcmp(buf, "{\"value\":0.00}") == 0);
    formatUnsigned(buf, sizeof(buf), 17UL);
    assert(std::strcmp(buf, "{\"value\":17}") == 0);
    formatCellId(buf, sizeof(buf), 3);
    assert(std::strcmp(buf, "{\"value\":\"C3\"}") == 0);
    formatCellId(buf, sizeof(buf), 0);
    assert(std::strcmp(buf, "{\"value\":\"\"}") == 0);

    assert(std::strcmp(kSuffixes[kSoc], "Soc") == 0);
    assert(std::strcmp(kSuffixes[kDcVoltage], "Dc/0/Voltage") == 0);
    assert(std::strcmp(kSuffixes[kDcCurrent], "Dc/0/Current") == 0);
    assert(std::strcmp(kSuffixes[kDcPower], "Dc/0/Power") == 0);
    assert(std::strcmp(kSuffixes[kNrOfCellsPerBattery], "System/NrOfCellsPerBattery") == 0);
    assert(std::strcmp(kSuffixes[kMinCellVoltage], "System/MinCellVoltage") == 0);
    assert(std::strcmp(kSuffixes[kMaxCellVoltage], "System/MaxCellVoltage") == 0);
    assert(std::strcmp(kSuffixes[kVoltagesSum], "Voltages/Sum") == 0);
    assert(std::strcmp(kSuffixes[kVoltagesDiff], "Voltages/Diff") == 0);
    assert(kTopicCount == 13);

    float cells[5] = {3.5f, 0.0f, 3.8f, 3.42f, 0.05f};
    assert(cellMin(cells, 5) == 3.42f);
    assert(cellMax(cells, 5) == 3.8f);
    assert(cellMinIndex(cells, 5) == 4);
    assert(cellMaxIndex(cells, 5) == 3);
    assert(cellMin(cells, 0) == 0.0f);
    assert(cellMax(nullptr, 5) == 0.0f);
    assert(cellMinIndex(cells, 0) == 0);
    assert(cellMaxIndex(cells, 0) == 0);
    float sum = cellSum(cells, 5);
    assert(sum > 10.719f && sum < 10.721f); // 3.5+3.8+3.42

    std::printf("MQTT format tests: ALL PASS\n");
    return 0;
}
