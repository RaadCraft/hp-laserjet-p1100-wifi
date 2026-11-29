// ============================================================
//  P1100 Wi-Fi Print Server
//
//  Turns a USB-only printer into a raw-socket (port 9100) network printer
//  using the ESP32-S3's USB host port. Built for the HP LaserJet Pro P1100
//  series (developed on the P1102), which is host-based: CUPS renders jobs
//  with foo2zjs and this device only forwards the bytes.
//
//  Board: ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB OPI PSRAM)
//
//  Tasks:
//    loopTask   : Wi-Fi upkeep, web UI, OTA, status LED
//    print_net  : port 9100 server -> PSRAM stream buffer
//    usb_client : stream buffer -> printer (owns all USB client calls)
//    usb_daemon : USB host library events
// ============================================================

#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <esp_task_wdt.h>

#include "config.h"
#include "usb_printer.h"
#include "wifi_manager.h"
#include "print_server.h"
#include "web_ui.h"

#define FW_VERSION "1.0.0"

UsbPrinter   usbPrinter;
WiFiManager  wifiMgr;
PrintServer  printSvr(usbPrinter);
WebUI        webUI(wifiMgr, usbPrinter, printSvr);

static bool netServicesUp = false;

void setupMDNS() {
  if (MDNS.begin(MDNS_HOSTNAME)) {
#if ADVERTISE_RAW_SOCKET
    MDNS.addService("pdl-datastream", "tcp", RAW_SOCKET_PORT);
#endif
    MDNS.addService("http", "tcp", WEB_SERVER_PORT);
    Serial.printf("[mDNS] http://%s.local, socket://%s.local:%d\n",
                  MDNS_HOSTNAME, MDNS_HOSTNAME, RAW_SOCKET_PORT);
  } else {
    Serial.println("[mDNS] Start failed");
  }
}

void setupOTA() {
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  if (strlen(OTA_PASSWORD) > 0) {
    ArduinoOTA.setPassword(OTA_PASSWORD);
  }

  ArduinoOTA.onStart([]() {
    // The update runs inside ArduinoOTA.handle() and can take longer than
    // the watchdog timeout, so stop watching the loop task meanwhile.
    esp_task_wdt_delete(NULL);
    Serial.println("[OTA] Update started");
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("\n[OTA] Update done, rebooting");
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("[OTA] %u%%\r", progress / (total / 100));
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("[OTA] Error %u\n", error);
    esp_task_wdt_add(NULL);
  });

  ArduinoOTA.begin();
  Serial.println("[OTA] Ready");
}

// The Arduino core already started the task watchdog (5 s), so
// esp_task_wdt_init() would fail. Reconfigure it instead.
void setupWatchdog() {
  esp_task_wdt_config_t wdtConfig = {
    .timeout_ms = WDT_TIMEOUT_SEC * 1000,
    .idle_core_mask = (1 << 0),  // watch the core 0 idle task
    .trigger_panic = true,
  };
  esp_err_t err = esp_task_wdt_reconfigure(&wdtConfig);
  if (err == ESP_ERR_INVALID_STATE) {
    err = esp_task_wdt_init(&wdtConfig);
  }
  Serial.printf("[WDT] %d s watchdog: %s\n", WDT_TIMEOUT_SEC, esp_err_to_name(err));
}

// Status LED
//   blue         : setup AP / no Wi-Fi
//   amber        : Wi-Fi ok, no printer
//   red          : device attached but not usable (Smart Install?)
//   green        : ready
//   cyan blink   : printing
//   purple blink : printer paused (paper out / jam)
void updateLED() {
  static uint32_t lastShown = 0xFFFFFFFF;
  static unsigned long lastToggle = 0;
  static bool blinkOn = true;
  const uint8_t level = STATUS_RGB_BRIGHTNESS;

  uint32_t color;
  bool blink = false;
  if (!wifiMgr.isConnected()) {
    color = 0x0000FF;
  } else if (usbPrinter.getState() == PRINTER_ERROR) {
    color = 0xFF0000;
  } else if (!usbPrinter.isReady()) {
    color = 0xFF6000;
  } else if (usbPrinter.getStalledMs() > 0) {
    color = 0xA000FF; blink = true;
  } else if (printSvr.getCurrentJob().active) {
    color = 0x00FFFF; blink = true;
  } else {
    color = 0x00FF00;
  }

  if (blink) {
    if (millis() - lastToggle > 250) {
      lastToggle = millis();
      blinkOn = !blinkOn;
    }
  } else {
    blinkOn = true;
  }
  uint32_t shown = blinkOn ? color : 0;
  if (shown == lastShown) return;
  lastShown = shown;

  rgbLedWrite(STATUS_RGB_PIN,
              ((shown >> 16) & 0xFF) * level / 255,
              ((shown >> 8) & 0xFF) * level / 255,
              (shown & 0xFF) * level / 255);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.printf("\n=== P1100 Wi-Fi Print Server %s ===\n", FW_VERSION);

  rgbLedWrite(STATUS_RGB_PIN, 0, 0, 0);

  Serial.printf("[SYS] Free heap %lu KB, PSRAM %lu KB, flash %lu MB\n",
                (unsigned long)(ESP.getFreeHeap() / 1024),
                (unsigned long)(ESP.getFreePsram() / 1024),
                (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)));

  // 1. Watchdog first, so every task subscribes with the long timeout.
  setupWatchdog();

  // 2. Stream buffer (PSRAM), then the USB host tasks.
  if (!printSvr.begin()) {
    Serial.println("[Print] Print buffer allocation failed");
  } else if (!usbPrinter.begin(printSvr.stream(), printSvr.jobActiveFlag())) {
    Serial.println("[USB] USB host init failed");
  }

  // 3. Wi-Fi (blocks up to 15 s)
  wifiMgr.begin();

  // 4. Port 9100 server task (listens only while the printer is ready)
  printSvr.start();

  // 5. mDNS / OTA once Wi-Fi is up (also retried from loop())
  if (wifiMgr.isConnected()) {
    setupMDNS();
    setupOTA();
    netServicesUp = true;
  }

  webUI.begin();

  // 6. Watch the loop task too
  esp_task_wdt_add(NULL);

  if (wifiMgr.isConnected()) {
    Serial.printf("[SYS] Ready. Device URI socket://%s:%d, status http://%s.local\n",
                  wifiMgr.getIP().c_str(), RAW_SOCKET_PORT, MDNS_HOSTNAME);
  } else {
    Serial.printf("[SYS] Join Wi-Fi '%s' and open http://%s\n",
                  AP_SSID, wifiMgr.getIP().c_str());
  }
}

// Print data never passes through loop().
void loop() {
  esp_task_wdt_reset();

  wifiMgr.task();

  // Start mDNS/OTA if Wi-Fi came up after boot
  if (!netServicesUp && wifiMgr.isConnected()) {
    setupMDNS();
    setupOTA();
    netServicesUp = true;
  }

  webUI.task();

  if (netServicesUp) {
    ArduinoOTA.handle();
  }

  updateLED();
  delay(2);
}
