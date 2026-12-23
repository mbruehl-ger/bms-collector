#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/**
 * Pure formatting/calculation helpers for the MQTT publisher.
 * Kept free of Arduino dependencies so they can be unit-tested on the host.
 *
 * Topic namespace (Victron Venus OS / dbus-flashmq):
 *   N/<portal>/<service_type>/<instance>/<D-Bus path>
 *   N/<portal>/battery/<instance>/Soc
 *   N/<portal>/battery/<instance>/Dc/0/Voltage
 *   ...
 *   N/<portal>/battery/<instance>/Voltages/Cell1..N
 */
namespace MqttFormat {

static const int kTopicCount = 13;

enum FixedTopicIndex {
    kSoc = 0,
    kDcVoltage,
    kDcCurrent,
    kDcPower,
    kDcTemperature,
    kConsumedAmphours,
    kNrOfCellsPerBattery,
    kMinCellVoltage,
    kMaxCellVoltage,
    kMinVoltageCellId,
    kMaxVoltageCellId,
    kVoltagesSum,
    kVoltagesDiff
};

static const char* const kSuffixes[kTopicCount] = {
    "Soc",
    "Dc/0/Voltage",
    "Dc/0/Current",
    "Dc/0/Power",
    "Dc/0/Temperature",
    "ConsumedAmphours",
    "System/NrOfCellsPerBattery",
    "System/MinCellVoltage",
    "System/MaxCellVoltage",
    "System/MinVoltageCellId",
    "System/MaxVoltageCellId",
    "Voltages/Sum",
    "Voltages/Diff"
};

static inline float sanitize(float v) {
    // NaN check (v != v) and clamp absurd/inf values
    if (!(v == v) || v > 1e30f || v < -1e30f) return 0.0f;
    return v;
}

// N/<portal>/battery/<instance>
static inline int baseTopic(char* out, size_t cap, const char* portal, int instance) {
    const char* p = (portal && portal[0]) ? portal : "venus";
    return snprintf(out, cap, "N/%s/battery/%d", p, instance);
}

// {"value":45.0} style payload
static inline int formatFloat(char* out, size_t cap, float value, int decimals) {
    if (decimals < 0) decimals = 0;
    if (decimals > 6) decimals = 6;
    char fmt[16];
    snprintf(fmt, sizeof(fmt), "{\"value\":%%.%df}", decimals);
    return snprintf(out, cap, fmt, (double)sanitize(value));
}

// {"value":1700000000} style integer payload
static inline int formatUnsigned(char* out, size_t cap, uint32_t value) {
    return snprintf(out, cap, "{\"value\":%lu}", (unsigned long)value);
}

// {"value":"C3"} style cell id payload (1-based cell index)
static inline int formatCellId(char* out, size_t cap, int cellIndex) {
    if (cellIndex < 1) return snprintf(out, cap, "{\"value\":\"\"}");
    return snprintf(out, cap, "{\"value\":\"C%d\"}", cellIndex);
}

// Minimum active cell voltage (> 0.1 V), 0 if no cell present.
static inline float cellMin(const float* cells, int count) {
    if (!cells || count <= 0) return 0.0f;
    if (count > 32) count = 32;
    bool found = false;
    float mn = 0.0f;
    for (int i = 0; i < count; i++) {
        float v = sanitize(cells[i]);
        if (v > 0.1f) {
            if (!found || v < mn) mn = v;
            found = true;
        }
    }
    return found ? mn : 0.0f;
}

// Maximum active cell voltage (> 0.1 V), 0 if no cell present.
static inline float cellMax(const float* cells, int count) {
    if (!cells || count <= 0) return 0.0f;
    if (count > 32) count = 32;
    bool found = false;
    float mx = 0.0f;
    for (int i = 0; i < count; i++) {
        float v = sanitize(cells[i]);
        if (v > 0.1f) {
            if (!found || v > mx) mx = v;
            found = true;
        }
    }
    return found ? mx : 0.0f;
}

// 1-based cell index of minimum active cell (0 if none).
static inline int cellMinIndex(const float* cells, int count) {
    if (!cells || count <= 0) return 0;
    if (count > 32) count = 32;
    int idx = 0;
    float mn = 0.0f;
    for (int i = 0; i < count; i++) {
        float v = sanitize(cells[i]);
        if (v > 0.1f) {
            if (idx == 0 || v < mn) {
                mn = v;
                idx = i + 1;
            }
        }
    }
    return idx;
}

// 1-based cell index of maximum active cell (0 if none).
static inline int cellMaxIndex(const float* cells, int count) {
    if (!cells || count <= 0) return 0;
    if (count > 32) count = 32;
    int idx = 0;
    float mx = 0.0f;
    for (int i = 0; i < count; i++) {
        float v = sanitize(cells[i]);
        if (v > 0.1f) {
            if (idx == 0 || v > mx) {
                mx = v;
                idx = i + 1;
            }
        }
    }
    return idx;
}

// Sum of active cell voltages (> 0.1 V).
static inline float cellSum(const float* cells, int count) {
    if (!cells || count <= 0) return 0.0f;
    if (count > 32) count = 32;
    double sum = 0.0;
    for (int i = 0; i < count; i++) {
        float v = sanitize(cells[i]);
        if (v > 0.1f) sum += v;
    }
    return (float)sum;
}

} // namespace MqttFormat
