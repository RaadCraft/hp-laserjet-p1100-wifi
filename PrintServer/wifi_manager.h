#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include "config.h"

enum WifiState {
  WSTATE_NONE,
  WSTATE_AP_SETUP,   // setup access point running
  WSTATE_STATION     // connected (or reconnecting) to the home network
};

// Station mode with credentials stored in NVS. Falls back to a setup access
// point when there are no credentials or the network cannot be reached, and
// keeps retrying the saved network from there.
class WiFiManager {
public:
  WiFiManager();

  void begin();
  void task();  // call from loop()

  // Tries a new network and saves it only if the connection works, so a
  // typo never replaces a working network. In setup mode the AP stays up
  // for AP_CLOSE_DELAY_MS after success, so the browser that asked still
  // gets the answer. Blocks up to 15 s.
  bool setCredentials(const String& ssid, const String& password);

  WifiState getMode() const { return _mode; }
  bool isConnected() const { return WiFi.status() == WL_CONNECTED; }
  String getIP() const;
  String getSSID() const { return _ssid; }
  int getRSSI() const { return WiFi.RSSI(); }

  // JSON array of visible networks. Blocks for the scan.
  String scanNetworks();

private:
  WifiState _mode;
  String _ssid;
  String _password;
  Preferences _prefs;
  unsigned long _lastAttempt;
  unsigned long _joinedAt;   // when setCredentials() joined from setup mode
  bool _apCloseDelayed;      // setup AP waits AP_CLOSE_DELAY_MS before closing

  bool _loadCredentials();
  void _saveCredentials();
  bool _connectStation(const String& ssid, const String& password, bool keepAP);
  void _startAP();
};

#endif // WIFI_MANAGER_H
