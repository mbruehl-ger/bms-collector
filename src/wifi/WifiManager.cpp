#include "WifiManager.h"
#include <ESPmDNS.h>
#include <esp_netif.h>

WifiManager wifiMgr;

void WifiManager::startAp() {
    if (apOn) return;
    String apSsid = cfg.apSsid.length() ? cfg.apSsid : String("BLEBMS");
    String apPass = cfg.apPassword.length() >= 8 ? cfg.apPassword : String("admin123");
    WiFi.softAP(apSsid.c_str(), apPass.c_str(), 6);
    if (hostname.length()) WiFi.softAPsetHostname(hostname.c_str());
    apOn = true;
    LOGF("[WiFi] AP: %s (IP: %s)\n", WiFi.softAPSSID().c_str(),
         WiFi.softAPIP().toString().c_str());
}

void WifiManager::stopAp() {
    if (!apOn) return;
    WiFi.softAPdisconnect(true);
    apOn = false;
    LOGLN("[WiFi] AP disabled (STA connected)");
    // Switching from AP+STA to STA may restart the WiFi driver and drop the
    // STA link briefly; reconnect with the saved credentials if needed.
    if (WiFi.status() != WL_CONNECTED && cfg.wifiSsid.length() > 0) {
        LOGLN("[WiFi] >>> STA reconnect after disabling AP");
        WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
    }
}

void WifiManager::startMdns() {
    hostname = Config::sanitizeHostname(cfg.deviceName);
    if (mdnsStarted) {
        MDNS.end();
        mdnsStarted = false;
    }
    if (!MDNS.begin(hostname.c_str())) {
        LOGLN("[WiFi] mDNS start failed");
        return;
    }
    MDNS.setInstanceName(cfg.deviceName.c_str());
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
    LOGF("[WiFi] mDNS: http://%s.local/\n", hostname.c_str());
}

void WifiManager::begin() {
    WiFi.persistent(false);
    // Hostname must be set BEFORE WiFi.mode(): mode() copies default_hostname
    // into the STA netif once, so setting it afterwards leaves the ESP-xxxxxx
    // default visible to the DHCP server / router.
    hostname = Config::sanitizeHostname(cfg.deviceName);
    WiFi.setHostname(hostname.c_str());
    WiFi.mode(WIFI_AP_STA);
    WiFi.setHostname(hostname.c_str());
    esp_netif_t* staNetif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (staNetif) esp_netif_set_hostname(staNetif, hostname.c_str());
    LOGF("[WiFi] Hostname: %s\n", hostname.c_str());

    // AP first, so the Web UI is reachable immediately (even while STA connects).
    startAp();
    startMdns();

    if (cfg.wifiSsid.length() > 0) {
        LOGF("[WiFi] >>> boot STA connect to '%s' (async)\n", cfg.wifiSsid.c_str());
        startStaAttempt(cfg.wifiSsid, cfg.wifiPassword, false);
    } else {
        LOGLN("[WiFi] No STA credentials — AP only");
    }
}

void WifiManager::applyDeviceName() {
    hostname = Config::sanitizeHostname(cfg.deviceName);
    LOGF("[WiFi] Applying device name '%s' (hostname %s)\n",
         cfg.deviceName.c_str(), hostname.c_str());
    WiFi.setHostname(hostname.c_str());
    esp_netif_t* staNetif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (staNetif) esp_netif_set_hostname(staNetif, hostname.c_str());
    if (apOn) WiFi.softAPsetHostname(hostname.c_str());
    startMdns();
    // The router learns the DHCP hostname on connect; reconnect STA briefly
    // (deferred so the HTTP response is delivered first).
    if (WiFi.status() == WL_CONNECTED && cfg.wifiSsid.length() > 0) {
        nameReconnectPending = true;
        nameReconnectAtMs = millis() + 800;
    }
}

void WifiManager::startStaAttempt(const String& ssid, const String& password, bool pending) {
    staAttemptActive = true;
    staAttemptStartMs = millis();
    nextStaAttemptMs = 0;
    connectPending = pending;
    pendingSsid = pending ? ssid : "";
    pendingPassword = pending ? password : "";
    WiFi.disconnect(false, false);  // disconnect STA only, keep AP
    WiFi.begin(ssid.c_str(), password.c_str());
}

void WifiManager::loop() {
    uint32_t now = millis();

    // --- scan state ---
    pollScan();

    // --- deferred STA reconnect to announce a changed hostname ---
    if (nameReconnectPending && (int32_t)(now - nameReconnectAtMs) >= 0) {
        nameReconnectPending = false;
        if (WiFi.status() == WL_CONNECTED && cfg.wifiSsid.length() > 0) {
            LOGLN("[WiFi] >>> Reconnecting STA to announce new hostname");
            staWasConnected = false;
            staDisconnectedSinceMs = 0;
            startStaAttempt(cfg.wifiSsid, cfg.wifiPassword, false);
        }
    }

    // --- deferred connect request (allows the HTTP response to flush first) ---
    if (connectQueued && (int32_t)(now - connectQueuedAtMs) >= 0) {
        connectQueued = false;
        if (staWasConnected) {
            // Intentional switch to a new network: don't treat as STA loss.
            staWasConnected = false;
            staDisconnectedSinceMs = 0;
        }
        if (!apOn) startAp();
        startStaAttempt(queuedSsid, queuedPassword, true);
        queuedSsid = "";
        queuedPassword = "";
    }

    // --- STA state transitions ---
    bool connected = (WiFi.status() == WL_CONNECTED);

    if (connected) {
        staDisconnectedSinceMs = 0;
        if (!staWasConnected) {
            staWasConnected = true;
            staAttemptActive = false;
            lastConnectError = "";
            LOGF("[WiFi] STA connected: %s — IP: %s\n",
                 WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
            if (connectPending) {
                cfg.wifiSsid = pendingSsid;
                cfg.wifiPassword = pendingPassword;
                cfg.save();
                LOGF("[WiFi] Credentials persisted for SSID '%s'\n", pendingSsid.c_str());
                connectPending = false;
                pendingSsid = "";
                pendingPassword = "";
            }
            stopAp();
            startMdns();
        }
    } else if (staWasConnected) {
        // Give the STA link a short grace period (e.g. after mode switch).
        if (staDisconnectedSinceMs == 0) staDisconnectedSinceMs = now;
        if (now - staDisconnectedSinceMs > 4000) {
            staDisconnectedSinceMs = 0;
            staWasConnected = false;
            LOGLN("[WiFi] STA lost — re-enabling AP and reconnecting...");
            startAp();
            if (cfg.wifiSsid.length() > 0) {
                startStaAttempt(cfg.wifiSsid, cfg.wifiPassword, false);
            }
        }
    } else {
        staDisconnectedSinceMs = 0;
    }

    if (!connected && staAttemptActive) {
        if (now - staAttemptStartMs > 15000) {
            staAttemptActive = false;
            if (connectPending) {
                lastConnectError = "Connection failed";
                LOGF("[WiFi] STA connect FAILED for '%s' (status=%d) — AP stays active\n",
                     pendingSsid.c_str(), (int)WiFi.status());
                connectPending = false;
                pendingSsid = "";
                pendingPassword = "";
            } else {
                lastConnectError = "Auto-connect failed";
                LOGF("[WiFi] STA auto-connect failed (status=%d) — retry in 60s\n",
                     (int)WiFi.status());
            }
            nextStaAttemptMs = now + 60000;
        }
    }

    // Periodic retry of saved credentials while AP is active
    if (!connected && !staAttemptActive && cfg.wifiSsid.length() > 0 &&
        (nextStaAttemptMs == 0 || (int32_t)(now - nextStaAttemptMs) >= 0)) {
        startStaAttempt(cfg.wifiSsid, cfg.wifiPassword, false);
    }
}

bool WifiManager::requestConnect(const String& ssid, const String& password) {
    String s = ssid;
    s.trim();
    if (s.length() == 0 || s.length() > 32) return false;
    if (password.length() > 64) return false;
    // Preserve existing saved password if the user leaves the field empty
    String pw = password;
    if (pw.length() == 0 && s == cfg.wifiSsid) {
        pw = cfg.wifiPassword;
    }
    LOGF("[WiFi] >>> requestConnect: SSID='%s' passLen=%d (queued)\n", s.c_str(), (int)pw.length());
    // Defer the actual disconnect/connect by 400ms so the HTTP response can be
    // delivered before the network interface changes.
    queuedSsid = s;
    queuedPassword = pw;
    connectQueuedAtMs = millis() + 400;
    connectQueued = true;
    lastConnectError = "";
    return true;
}

String WifiManager::getIp() const {
    if (WiFi.status() == WL_CONNECTED) return WiFi.localIP().toString();
    if (apOn) return WiFi.softAPIP().toString();
    return WiFi.localIP().toString();
}

String WifiManager::getStatus() const {
    if (WiFi.status() == WL_CONNECTED) return "STA:" + WiFi.SSID();
    return "AP:" + cfg.apSsid;
}

// ---------- Async WiFi scan ----------

bool WifiManager::startWifiScan() {
    if (scanActive) return true;
    int r = WiFi.scanNetworks(true, false);  // async, no hidden networks
    if (r == WIFI_SCAN_FAILED) {
        LOGLN("[WiFi] scan start FAILED");
        return false;
    }
    scanActive = true;
    scanStartMs = millis();
    return true;
}

void WifiManager::pollScan() {
    if (!scanActive) return;
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) {
        if (millis() - scanStartMs > 15000) {
            WiFi.scanDelete();
            scanActive = false;
            LOGLN("[WiFi] scan timeout");
        }
        return;
    }
    if (n >= 0) {
        scanCount = 0;
        for (int i = 0; i < n && scanCount < kScanCacheMax; i++) {
            String ssid = WiFi.SSID(i);
            if (ssid.length() == 0) continue;
            int rssi = WiFi.RSSI(i);
            int existing = -1;
            for (int j = 0; j < scanCount; j++) {
                if (scanCache[j].ssid == ssid) { existing = j; break; }
            }
            if (existing >= 0) {
                if (rssi > scanCache[existing].rssi) scanCache[existing].rssi = rssi;
            } else {
                scanCache[scanCount].ssid = ssid;
                scanCache[scanCount].rssi = rssi;
                scanCount++;
            }
        }
        WiFi.scanDelete();
    }
    scanActive = false;
}

int WifiManager::getScanResults(WifiResult* results, int maxResults) {
    pollScan();
    int count = 0;
    for (int i = 0; i < scanCount && count < maxResults; i++) {
        results[count++] = scanCache[i];
    }
    return count;
}

int WifiManager::scanWifi(WifiResult* results, int maxResults) {
    startWifiScan();
    uint32_t start = millis();
    while (scanActive && millis() - start < 10000) {
        delay(100);
        pollScan();
    }
    return getScanResults(results, maxResults);
}
