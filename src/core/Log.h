#pragma once
#include "BmsLog.h"

// Explicit logging macros instead of redefining Serial in every header.
#define LOGF(...) bmsLog.printf(__VA_ARGS__)
#define LOGE(...) bmsLog.printf("ERROR: " __VA_ARGS__)

inline void logLine(const char* s) { bmsLog.printf("%s\n", s); }
inline void logLine(const String& s) { bmsLog.printf("%s\n", s.c_str()); }
#define LOGLN(x) logLine(x)

// Debug switches (0 = off). Kept off in production to reduce log spam.
#ifndef BMS_DEBUG_RAW
#define BMS_DEBUG_RAW 0
#endif
#ifndef BMS_DEBUG_BLE_VERBOSE
#define BMS_DEBUG_BLE_VERBOSE 0
#endif
