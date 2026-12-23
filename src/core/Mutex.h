#pragma once
#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

// Global recursive mutex guarding shared state (BmsRegistry, Config, ...)
// between the BLE task and the main/Web task.
// Initialized once in setup() before any task is started.

inline SemaphoreHandle_t& stateMutex() {
    static SemaphoreHandle_t m = nullptr;
    return m;
}

inline void stateLockInit() {
    if (!stateMutex()) {
        stateMutex() = xSemaphoreCreateRecursiveMutex();
    }
}

class StateLock {
public:
    StateLock() {
        if (stateMutex()) xSemaphoreTakeRecursive(stateMutex(), portMAX_DELAY);
    }
    ~StateLock() {
        if (stateMutex()) xSemaphoreGiveRecursive(stateMutex());
    }
    StateLock(const StateLock&) = delete;
    StateLock& operator=(const StateLock&) = delete;
};
