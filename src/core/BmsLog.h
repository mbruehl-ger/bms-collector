#pragma once
#include <Arduino.h>
#include <HardwareSerial.h>
#include <stdarg.h>
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

#ifndef BMS_LOG_LINES
#define BMS_LOG_LINES 300
#endif
#ifndef BMS_LOG_LINE_LEN
#define BMS_LOG_LINE_LEN 128
#endif

/**
 * Circular log buffer that captures all log output and forwards it to the
 * real UART. Thread-safe: each write()/printf() call is atomic, reads copy
 * the line under a short critical section.
 *
 * Usage: include "core/Log.h" and use LOGF()/LOGLN().
 */
class BmsLog : public Print {
public:
    void begin(unsigned long baud) {
        Serial.begin(baud);
        clear();
    }

    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t* buf, size_t size) override;
    size_t printf(const char* format, ...);

    int getCount() const;
    bool getLine(int index, String& out) const;
    String getAll() const;
    void clear();

private:
    char buffer[BMS_LOG_LINES][BMS_LOG_LINE_LEN]{};
    int writeIdx = 0;
    int count = 0;
    int curLen = 0;
    mutable portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
};

extern BmsLog bmsLog;
