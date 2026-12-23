#pragma once
#include <WiFi.h>
#include <Arduino.h>
#include "../config/Config.h"
#include "../core/Log.h"

/**
 * WiFi manager (WIFI_AP_STA):
 *  - AP (cfg.apSsid / cfg.apPassword, default BLEBMS / admin123) is active
 *    whenever STA is not connected, so the Web UI is always reachable.
 *  - If STA connects (boot credentials or credentials entered in the Web UI),
 *    the AP is switched off. Credentials entered via Web UI are persisted only
 *    after a successful connection.
 *  - If STA is lost, the AP is re-enabled immediately and STA reconnects in
 *    the background.
 *  - All operations are non-blocking: begin(), loop(), requestConnect() and
 *    async WiFi scan return immediately.
 */
class WifiManager {
public:
    struct WifiResult {
        String ssid;
        int rssi;
    };

    void begin();
    void loop();

    // Pure status queries — no side effects!
    bool isStaConnected() const { return WiFi.status() == WL_CONNECTED; }
    bool isConnectPending() const { return connectPending || connectQueued; }
    bool isStaAttemptActive() const { return staAttemptActive; }
    String getIp() const;
    String getStatus() const;
    String getLastConnectError() const { return lastConnectError; }
    String getHostname() const { return hostname; }

    // Persist a new device name and apply it to DHCP/mDNS (STA reconnects briefly).
    void applyDeviceName();

    // Start a non-blocking connection attempt with credentials entered in the UI.
    // Returns false if input is invalid. Credentials are persisted only on success.
    bool requestConnect(const String& ssid, const String& password);

    // Async WiFi scan
    bool startWifiScan();
    bool isWifiScanRunning() const { return scanActive; }
    int getScanResults(WifiResult* results, int maxResults);

    // Legacy helper (not used by the new UI)
    int scanWifi(WifiResult* results, int maxResults);

    static constexpr int kScanCacheMax = 24;

private:
    void startAp();
    void stopAp();
    void startStaAttempt(const String& ssid, const String& password, bool pending);
    void pollScan();
    void startMdns();

    bool staWasConnected = false;
    bool apOn = false;
    uint32_t staDisconnectedSinceMs = 0;
    String hostname;
    bool mdnsStarted = false;
    bool nameReconnectPending = false;
    uint32_t nameReconnectAtMs = 0;

    bool staAttemptActive = false;
    uint32_t staAttemptStartMs = 0;
    uint32_t nextStaAttemptMs = 0;

    bool connectPending = false;
    String pendingSsid;
    String pendingPassword;
    bool connectQueued = false;
    uint32_t connectQueuedAtMs = 0;
    String queuedSsid;
    String queuedPassword;
    String lastConnectError;

    bool scanActive = false;
    uint32_t scanStartMs = 0;
    WifiResult scanCache[kScanCacheMax];
    int scanCount = 0;
};

extern WifiManager wifiMgr;
