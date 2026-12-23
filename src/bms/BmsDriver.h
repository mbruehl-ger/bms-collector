#pragma once
#include "BmsData.h"
#include <Arduino.h>

// Forward-declare NimBLE device
class NimBLEAdvertisedDevice;

/**
 * Abstract BMS driver interface.
 * Each BMS manufacturer protocol implements this.
 * 
 * Usage pattern (non-blocking):
 *   1. connect(device)      — once, after discovery
 *   2. loop(): poll()       — call frequently (~10-50ms)
 *   3. when hasNewData():   — read getData()
 *   4. disconnect()         — when done
 */
class BmsDriver {
public:
    virtual ~BmsDriver() = default;

    // --- Connection lifecycle ---
    // Connect to the given BLE device. Returns true on success.
    // May take multiple poll() calls (async connect).
    virtual bool connect(NimBLEAdvertisedDevice* device) = 0;
    virtual void connectByMac(const String& mac) = 0;
    virtual void disconnect() = 0;
    virtual bool isConnected() = 0;
    // true while a connection is being established
    virtual bool isConnecting() = 0;

    // --- Data polling (call from loop, non-blocking) ---
    virtual void poll() = 0;
    // true if new data has arrived since last getData() call
    virtual bool hasNewData() = 0;
    // returns the latest normalized data
    virtual BmsData& getData() = 0;

    // --- Identity ---
    virtual String getName() = 0;
    virtual String getAddress() = 0;
    virtual String getProtocolId() = 0;

    // --- Health ---
    // true if no response received within expected time
    virtual bool isTimeout() = 0;
    // milliseconds since last successful data
    virtual uint32_t timeSinceLastData() = 0;

    // --- Discovery ---
    // Returns the service UUID this driver responds to (for matching)
    virtual String getServiceUUID() = 0;

    // --- Configuration ---
    virtual void setQueryInterval(uint32_t ms) = 0;
    virtual void setName(const String& n) = 0;
};
