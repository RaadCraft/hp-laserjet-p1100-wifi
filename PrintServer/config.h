#ifndef CONFIG_H
#define CONFIG_H

// ============================================================
//  Configuration
//  Board:   ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB OPI PSRAM)
//  Printer: HP LaserJet Pro P1100 series, developed on the P1102
//           (host-based; CUPS + foo2zjs renders jobs)
// ============================================================

// Passwords live in secrets.h (not committed). Copy secrets.h.example.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Create secrets.h from secrets.h.example and set AP_PASSWORD and OTA_PASSWORD"
#endif

// --- Setup access point (first boot, or saved network unreachable) ---
#define AP_SSID       "PrintServer-Setup"
// AP_PASSWORD comes from secrets.h (min. 8 characters)

// While stuck in AP mode with saved credentials (e.g. the router booted
// slower than the ESP32), retry the saved network this often.
#define STA_RETRY_INTERVAL_MS  30000
// Reconnect interval after losing an established connection.
#define STA_RECONNECT_INTERVAL_MS  10000
// After joining a network from the setup page, keep the setup AP up this
// long so the browser on it receives the result.
#define AP_CLOSE_DELAY_MS  10000

// --- Print server ---
#define RAW_SOCKET_PORT    9100      // AppSocket / JetDirect
#define WEB_SERVER_PORT    80        // status page
#define MDNS_HOSTNAME      "printserver"   // reachable as printserver.local
// Do not advertise _pdl-datastream: clients should find the CUPS queue,
// not this raw port (P1100 series printers need foo2zjs rendering).
#define ADVERTISE_RAW_SOCKET  0

// --- Print data path ---
// Stream buffer between the network task and the USB task, in PSRAM.
#define PRINT_BUFFER_SIZE         (512 * 1024)
// Close a job whose client sends nothing for this long.
#define JOB_IDLE_TIMEOUT_MS       (5UL * 60 * 1000)

// --- USB host ---
#define USB_HOST_TASK_PRIORITY      5      // usb_client task
#define USB_HOST_TASK_STACK_SIZE    4096
#define USB_DAEMON_TASK_PRIORITY    6      // usb_daemon task
#define USB_DAEMON_TASK_STACK_SIZE  3072
#define USB_BULK_CHUNK              64     // one full-speed packet per transfer
#define USB_DEVICE_ID_MAX           1024   // GET_DEVICE_ID buffer
#define USB_STALL_REPORT_MS         10000  // report "printer paused" after this

// --- Network task ---
#define NET_TASK_PRIORITY    4
#define NET_TASK_STACK_SIZE  6144
#define NET_TASK_CORE        0

// --- Status LED ---
// WS2812 RGB LED on GPIO48 (some boards need the RGB solder pad bridged).
#define STATUS_RGB_PIN        48
#define STATUS_RGB_BRIGHTNESS 12      // 0-255, kept low

// --- OTA updates ---
// Same as the mDNS name: ArduinoOTA.begin() re-registers mDNS with this name.
#define OTA_HOSTNAME      MDNS_HOSTNAME
// OTA_PASSWORD comes from secrets.h

// --- Task watchdog ---
#define WDT_TIMEOUT_SEC   30

// --- NVS keys ---
#define NVS_NAMESPACE     "printsvr"
#define NVS_KEY_SSID      "wifi_ssid"
#define NVS_KEY_PASS      "wifi_pass"

#endif // CONFIG_H
