#include "wifi_manager.h"

WiFiManager::WiFiManager()
  : _mode(WSTATE_NONE), _lastAttempt(0), _joinedAt(0), _apCloseDelayed(false) {}

void WiFiManager::begin() {
  if (_loadCredentials()) {
    Serial.printf("[WiFi] Connecting to '%s'...\n", _ssid.c_str());
    if (_connectStation(_ssid, _password, false)) {
      Serial.printf("[WiFi] Connected, IP %s\n", getIP().c_str());
      return;
    }
    Serial.println("[WiFi] Connection failed, starting setup AP");
  } else {
    Serial.println("[WiFi] No network configured, starting setup AP");
  }
  _startAP();
}

void WiFiManager::task() {
  unsigned long now = millis();

  if (_mode == WSTATE_STATION && !isConnected()) {
    if (now - _lastAttempt > STA_RECONNECT_INTERVAL_MS) {
      _lastAttempt = now;
      Serial.println("[WiFi] Connection lost, reconnecting...");
      WiFi.reconnect();
    }
  }

  // Fell back to AP mode with saved credentials (e.g. after a power cut the
  // router came up after us). Keep trying the saved network in the
  // background; the setup AP stays up meanwhile.
  if (_mode == WSTATE_AP_SETUP && _ssid.length() > 0) {
    if (isConnected()) {
      // Joined from the setup page: keep the AP a little longer so the
      // browser on it still gets the answer.
      if (_apCloseDelayed && now - _joinedAt < AP_CLOSE_DELAY_MS) return;
      _apCloseDelayed = false;
      Serial.printf("[WiFi] Reached '%s', IP %s. Closing setup AP.\n",
                    _ssid.c_str(), WiFi.localIP().toString().c_str());
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      WiFi.setSleep(false);
      _mode = WSTATE_STATION;
      return;
    }
    if (now - _lastAttempt > STA_RETRY_INTERVAL_MS) {
      _lastAttempt = now;
      Serial.printf("[WiFi] Retrying '%s' in the background...\n", _ssid.c_str());
      WiFi.begin(_ssid.c_str(), _password.c_str());
    }
  }
}

bool WiFiManager::setCredentials(const String& ssid, const String& password) {
  bool fromAP = (_mode == WSTATE_AP_SETUP);
  Serial.printf("[WiFi] Trying '%s'...\n", ssid.c_str());

  if (!_connectStation(ssid, password, fromAP)) {
    Serial.println("[WiFi] Connection failed, keeping the saved network");
    if (!fromAP && _ssid.length() > 0) {
      // Back to the network that worked; task() keeps retrying it.
      WiFi.begin(_ssid.c_str(), _password.c_str());
    }
    _lastAttempt = millis();
    return false;
  }

  _ssid = ssid;
  _password = password;
  _saveCredentials();
  Serial.printf("[WiFi] Connected to '%s', IP %s\n",
                _ssid.c_str(), WiFi.localIP().toString().c_str());
  if (fromAP) {
    // task() closes the setup AP once AP_CLOSE_DELAY_MS has passed.
    _joinedAt = millis();
    _apCloseDelayed = true;
  }
  return true;
}

String WiFiManager::getIP() const {
  if (isConnected()) return WiFi.localIP().toString();
  if (_mode == WSTATE_AP_SETUP) return WiFi.softAPIP().toString();
  return "0.0.0.0";
}

String WiFiManager::scanNetworks() {
  Serial.println("[WiFi] Scanning...");
  int n = WiFi.scanNetworks();

  String json = "[";
  for (int i = 0; i < n; i++) {
    if (i > 0) json += ",";
    String ssid = WiFi.SSID(i);
    ssid.replace("\\", "\\\\");
    ssid.replace("\"", "\\\"");
    json += "{\"ssid\":\"" + ssid + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    json += "\"secure\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? "true" : "false") + "}";
  }
  json += "]";

  WiFi.scanDelete();
  return json;
}

bool WiFiManager::_loadCredentials() {
  _prefs.begin(NVS_NAMESPACE, true);  // read-only
  _ssid = _prefs.getString(NVS_KEY_SSID, "");
  _password = _prefs.getString(NVS_KEY_PASS, "");
  _prefs.end();
  return _ssid.length() > 0;
}

void WiFiManager::_saveCredentials() {
  _prefs.begin(NVS_NAMESPACE, false);
  _prefs.putString(NVS_KEY_SSID, _ssid);
  _prefs.putString(NVS_KEY_PASS, _password);
  _prefs.end();
  Serial.println("[WiFi] Credentials saved to NVS");
}

// With keepAP the setup AP stays up and the mode stays WSTATE_AP_SETUP;
// task() switches to station mode later.
bool WiFiManager::_connectStation(const String& ssid, const String& password, bool keepAP) {
  WiFi.mode(keepAP ? WIFI_AP_STA : WIFI_STA);
  WiFi.setHostname(MDNS_HOSTNAME);
  WiFi.setSleep(false);  // no modem sleep: lower latency, fewer stalls
  // Stop a background attempt from task() first: the driver refuses a new
  // config while it is still connecting, and begin() only disconnects an
  // established connection.
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), password.c_str());

  // Wait up to 15 s
  int retries = 30;
  while (WiFi.status() != WL_CONNECTED && retries-- > 0) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    if (!keepAP) _mode = WSTATE_STATION;
    return true;
  }

  WiFi.disconnect();
  return false;
}

void WiFiManager::_startAP() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  _mode = WSTATE_AP_SETUP;
  _lastAttempt = millis();

  Serial.printf("[WiFi] Setup AP '%s' started (password in secrets.h)\n", AP_SSID);
  Serial.printf("[WiFi] Setup page: http://%s\n", WiFi.softAPIP().toString().c_str());
}
