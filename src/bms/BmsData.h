#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <string.h>

#ifndef BMS_MAX_CELLS
#define BMS_MAX_CELLS 32
#endif

// Normalized protection status (protocol-agnostic)
struct BmsProtection {
    bool cellOverVoltage = false;
    bool cellUnderVoltage = false;
    bool packOverVoltage = false;
    bool packUnderVoltage = false;
    bool chargeOverTemp = false;
    bool chargeUnderTemp = false;
    bool dischargeOverTemp = false;
    bool dischargeUnderTemp = false;
    bool chargeOverCurrent = false;
    bool dischargeOverCurrent = false;
    bool shortCircuit = false;
    bool afeError = false;
    bool softwareLock = false;

    // Additional protocol-specific faults (e.g. Neey balancer)
    bool lineResistance = false;
    bool overTemperature = false;
    bool chargingFault = false;
    bool dischargingFault = false;
    bool cellDetectionFailed = false;
    bool polarityError = false;
    bool commError = false;

    bool anyActive() const {
        return cellOverVoltage || cellUnderVoltage || packOverVoltage ||
               packUnderVoltage || chargeOverTemp || chargeUnderTemp ||
               dischargeOverTemp || dischargeUnderTemp || chargeOverCurrent ||
               dischargeOverCurrent || shortCircuit || afeError || softwareLock ||
               lineResistance || overTemperature || chargingFault ||
               dischargingFault || cellDetectionFailed || polarityError || commError;
    }
};

// Normalized BMS data (independent of protocol).
// All scalar fields have default member initializers so a plain
// `BmsData data;` is always fully initialized.
struct BmsData {
    // Identity
    String name;
    String address;       // MAC
    String protocolId = "jbd";    // "jbd", "daly", "jk", ...

    // Basic
    float voltage = 0.0f;        // V
    float current = 0.0f;        // A (positive = charging, negative = discharging)
    int   soc = 0;               // % (0-100)
    float capacityRemaining = 0.0f;  // Ah
    float designCapacity = 0.0f;     // Ah
    int   cycleCount = 0;
    float temperature = 0.0f;    // °C (0 when no NTC present)
    float temperature2 = 0.0f;   // °C (second sensor, e.g. Neey)
    float avgCellVoltage = 0.0f; // V
    float deltaCellVoltage = 0.0f; // V (max - min)
    float balancingCurrent = 0.0f; // A (Neey)
    bool  balancingActive = false;
    uint8_t operationStatus = 0; // protocol-specific status code

    // Cells
    int   numCells = 0;
    float cellVoltages[BMS_MAX_CELLS]{};
    float cellResistances[BMS_MAX_CELLS]{};
    bool  balancing[BMS_MAX_CELLS]{};

    // Protection
    BmsProtection protection{};

    // MOSFETs
    bool chargeFet = false;
    bool dischargeFet = false;

    // Metadata
    uint32_t lastUpdateMs = 0;   // millis()
    uint32_t lastUpdateEpoch = 0; // unix time (0 = not synced)
    bool     valid = false;      // true if data has been received at least once

    void reset() {
        name = "";
        address = "";
        protocolId = "jbd";
        voltage = 0.0f;
        current = 0.0f;
        soc = 0;
        capacityRemaining = 0.0f;
        designCapacity = 0.0f;
        cycleCount = 0;
        temperature = 0.0f;
        temperature2 = 0.0f;
        avgCellVoltage = 0.0f;
        deltaCellVoltage = 0.0f;
        balancingCurrent = 0.0f;
        balancingActive = false;
        operationStatus = 0;
        numCells = 0;
        memset(cellVoltages, 0, sizeof(cellVoltages));
        memset(cellResistances, 0, sizeof(cellResistances));
        memset(balancing, 0, sizeof(balancing));
        protection = BmsProtection{};
        chargeFet = false;
        dischargeFet = false;
        lastUpdateMs = 0;
        lastUpdateEpoch = 0;
        valid = false;
    }
};
