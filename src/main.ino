/**
 * BMS Collector — ESP32 BLE BMS Data Logger
 *
 * Hardware: ESP32 Devkit (ESP-WROOM-32)
 *
 * Features:
 *   - Scans for BLE BMS devices (JBD / JK / Daly / Seplos / PACEEX + Neey balancers)
 *   - Connects sequentially to each enabled BMS, queries data
 *   - Web UI for monitoring & configuration
 *   - WiFi STA with AP fallback (AP off while STA connected)
 *   - MQTT publisher to Victron Venus OS (D-Bus/VRM topic format)
 *
 * Web UI: http://<ip>/  (AP mode: 192.168.4.1, SSID: BLEBMS, Pass: admin123)
 */

#include <Arduino.h>
#include <time.h>
#include <esp_system.h>
#include "Version.h"
#include "config/Config.h"
#include "core/Mutex.h"
#include "core/Log.h"
#include "wifi/WifiManager.h"
#include "bms/BleTransport.h"
#include "bms/BmsRegistry.h"
#include "bms/jbd/JbdDriver.h"
#include "bms/jk/JkDriver.h"
#include "core/Collector.h"
#include "core/BmsLog.h"
#include "web/WebServer.h"
#include "web/webui.h"
#include "mqtt/MqttPublisher.h"

// Globals
Collector collector;
BmsWebServer web;
MqttPublisher mqtt;

// NTP time sync state
bool timeSynced = false;
uint32_t lastNtpTryMs = 0;
uint32_t lastNtpCheckMs = 0;

static const char* kNtpTz = "CET-1CEST,M3.5.0,M10.5.0/3";

/**
 * Non-blocking NTP handling. Starts/renews SNTP when STA is connected and
 * polls for completion once per second (10ms max wait per poll).
 */
void ntpLoop() {
    if (timeSynced) return;
    if (!wifiMgr.isStaConnected()) return;

    uint32_t now = millis();
    if (lastNtpTryMs == 0 || (now - lastNtpTryMs) > 60000) {
        lastNtpTryMs = now;
        configTzTime(kNtpTz, "pool.ntp.org", "de.pool.ntp.org", "time.google.com");
        LOGLN("[Time] NTP request started");
    }
    if (now - lastNtpCheckMs >= 1000) {
        lastNtpCheckMs = now;
        struct tm t = {};
        if (getLocalTime(&t, 10)) {
            timeSynced = true;
            LOGF("[Time] NTP synced: %04d-%02d-%02d %02d:%02d:%02d\n",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                 t.tm_hour, t.tm_min, t.tm_sec);
        }
    }
}

/**
 * Convert a millis() timestamp to a human-readable local time string.
 * If NTP is synced: real clock time (HH:MM:SS).
 * If not synced: falls back to uptime (HH:MM:SS since boot).
 * Unsigned subtraction is wrap-safe.
 */
String millisToTimeStr(uint32_t ms) {
    if (ms == 0) return String("--:--:--");

    if (timeSynced) {
        uint32_t elapsedMs = millis() - ms;
        time_t t = time(NULL) - (time_t)(elapsedMs / 1000);
        struct tm lt = {};
        localtime_r(&t, &lt);
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
        return String(buf);
    }
    uint32_t sec = ms / 1000;
    char buf[16];
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u", (unsigned)(sec / 3600),
             (unsigned)((sec % 3600) / 60), (unsigned)(sec % 60));
    return String(buf);
}

void setup() {
    bmsLog.begin(115200);
    delay(300);
    LOGLN("\n=== BMS Collector v" BMS_COLLECTOR_VERSION " ===");
    esp_reset_reason_t rr = esp_reset_reason();
    const char* rrName = "unknown";
    switch (rr) {
        case ESP_RST_POWERON: rrName = "power-on"; break;
        case ESP_RST_SW: rrName = "software"; break;
        case ESP_RST_PANIC: rrName = "panic"; break;
        case ESP_RST_INT_WDT: rrName = "int-wdt"; break;
        case ESP_RST_TASK_WDT: rrName = "task-wdt"; break;
        case ESP_RST_WDT: rrName = "wdt"; break;
        case ESP_RST_DEEPSLEEP: rrName = "deepsleep"; break;
        case ESP_RST_BROWNOUT: rrName = "brownout"; break;
        case ESP_RST_SDIO: rrName = "sdio"; break;
        default: break;
    }
    LOGF("[Boot] Reset reason: %s (%d)\n", rrName, (int)rr);

    // Global mutex must exist before any task or config access
    stateLockInit();

    // Load config
    cfg.load();
    LOGF("[Cfg] Query=%us, Scan=%us, WiFi=%s\n",
         (unsigned)cfg.queryIntervalSec, (unsigned)cfg.scanIntervalSec,
         cfg.wifiSsid.c_str());

    // WiFi: AP starts immediately, STA connects non-blocking if configured
    wifiMgr.begin();

    // BLE + collector task (loads known MACs before task start)
    collector.begin();

    // MQTT (disabled by default; connects only when enabled + WiFi STA active)
    mqtt.begin(&collector, &wifiMgr);

    // Web
    web.begin(&collector, &wifiMgr, &mqtt);

    LOGLN("[Ready] Starting...");
}

void loop() {
    // Main task: WiFi state/scan, Web server, NTP poll, MQTT
    wifiMgr.loop();
    web.handleClient();
    ntpLoop();
    mqtt.loop();
    delay(10);
}
