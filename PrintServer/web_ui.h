#ifndef WEB_UI_H
#define WEB_UI_H

#include <Arduino.h>
#include <WebServer.h>
#include "wifi_manager.h"
#include "usb_printer.h"
#include "print_server.h"
#include "config.h"

// Status page and Wi-Fi setup on port 80.
// Status is open to the LAN. Restart and Wi-Fi changes refuse requests
// forged by other websites, and Wi-Fi changes only work from the setup AP.
class WebUI {
public:
  WebUI(WiFiManager& wifi, UsbPrinter& printer, PrintServer& printSvr);

  void begin();
  void task();  // call from loop()

private:
  WebServer _server;
  WiFiManager& _wifi;
  UsbPrinter& _printer;
  PrintServer& _printSvr;

  void _handleRoot();
  void _handleStatus();
  void _handleWifiScan();
  void _handleWifiConnect();
  void _handleRestart();
  void _handleNotFound();
  bool _checkRequest();
  bool _checkSetupAP();
};

#endif // WEB_UI_H
