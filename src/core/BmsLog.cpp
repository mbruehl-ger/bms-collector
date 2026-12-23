#include "BmsLog.h"
#include <string.h>

BmsLog bmsLog;

size_t BmsLog::write(const uint8_t* buf, size_t size) {
    if (!buf || size == 0) return 0;

    // Always forward to the real UART (outside the critical section).
    Serial.write(buf, size);

    portENTER_CRITICAL(&mux);
    for (size_t i = 0; i < size; i++) {
        char c = (char)buf[i];
        if (c == '\n') {
            buffer[writeIdx][curLen] = '\0';
            writeIdx = (writeIdx + 1) % BMS_LOG_LINES;
            if (count < BMS_LOG_LINES) count++;
            curLen = 0;
        } else if (c != '\r') {
            if (curLen < BMS_LOG_LINE_LEN - 1) {
                buffer[writeIdx][curLen++] = c;
            }
        }
    }
    portEXIT_CRITICAL(&mux);

    return size;
}

size_t BmsLog::printf(const char* format, ...) {
    char tmp[320];
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(tmp, sizeof(tmp), format, ap);
    va_end(ap);
    if (n <= 0) return 0;
    size_t len = (size_t)n;
    if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
    return write((const uint8_t*)tmp, len);
}

int BmsLog::getCount() const {
    portENTER_CRITICAL(&mux);
    int c = count;
    portEXIT_CRITICAL(&mux);
    return c;
}

bool BmsLog::getLine(int index, String& out) const {
    char local[BMS_LOG_LINE_LEN];
    bool ok = false;

    portENTER_CRITICAL(&mux);
    if (index >= 0 && index < count) {
        int oldest = (writeIdx - count + BMS_LOG_LINES) % BMS_LOG_LINES;
        int pos = (oldest + index) % BMS_LOG_LINES;
        memcpy(local, buffer[pos], BMS_LOG_LINE_LEN);
        local[BMS_LOG_LINE_LEN - 1] = '\0';
        ok = true;
    }
    portEXIT_CRITICAL(&mux);

    if (ok) out = local;
    return ok;
}

String BmsLog::getAll() const {
    int n = getCount();
    String result;
    result.reserve((size_t)n * (BMS_LOG_LINE_LEN / 2));
    for (int i = 0; i < n; i++) {
        String line;
        if (getLine(i, line)) {
            result += line;
            result += '\n';
        }
    }
    return result;
}

void BmsLog::clear() {
    portENTER_CRITICAL(&mux);
    for (int i = 0; i < BMS_LOG_LINES; i++) {
        buffer[i][0] = '\0';
    }
    writeIdx = 0;
    count = 0;
    curLen = 0;
    portEXIT_CRITICAL(&mux);
}
