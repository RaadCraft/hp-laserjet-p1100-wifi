#ifndef USB_PRINTER_H
#define USB_PRINTER_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>
#include <freertos/semphr.h>
#include "usb/usb_host.h"

// USB printer class
#define USB_CLASS_PRINTER       0x07
#define USB_CLASS_MASS_STORAGE  0x08  // HP Smart Install fake CD-ROM
#define USB_SUBCLASS_PRINTER    0x01
#define USB_PROTOCOL_UNIDIR     0x01
#define USB_PROTOCOL_BIDIR      0x02
#define USB_PROTOCOL_1284_4     0x03

// USB printer class requests
#define USB_PRINTER_GET_DEVICE_ID   0x00

// Only the USB client task writes this. Other tasks only read it.
enum PrinterState {
  PRINTER_DISCONNECTED,  // nothing attached
  PRINTER_CONNECTED,     // device attached, being set up
  PRINTER_READY,         // printer interface claimed, accepts data
  PRINTER_ERROR          // attached but unusable (e.g. Smart Install CD-ROM)
};

// Owns the USB host stack.
//
// Task layout (ESP-IDF requires all client API calls for one client to come
// from one task):
//   usb_daemon : loops usb_host_lib_handle_events()
//   usb_client : registers the client, opens/closes the device, claims the
//                interface and submits every transfer. It reads print data
//                from the stream buffer in 64-byte pieces and sends each in
//                one preallocated bulk OUT transfer.
//
// Other tasks only call the const getters.
class UsbPrinter {
public:
  UsbPrinter();

  // Installs the host library and starts both USB tasks.
  // `jobActive` points to a flag owned by the print server. A newly attached
  // printer is not marked ready until that flag is false, so leftover data
  // from an aborted job can never reach it.
  bool begin(StreamBufferHandle_t stream, volatile bool* jobActive);

  PrinterState getState() const { return _state; }
  bool isConnected() const { return _state == PRINTER_CONNECTED || _state == PRINTER_READY; }
  bool isReady() const { return _state == PRINTER_READY; }

  // Increments on every disconnect. The print server aborts a job when this
  // changes, even if the printer is back before it notices.
  uint32_t getEpoch() const { return _epoch; }

  // Milliseconds the current transfer has waited for the printer (paper out,
  // jam, buffer full), once past USB_STALL_REPORT_MS. 0 otherwise.
  uint32_t getStalledMs() const;

  // Bytes the printer has accepted since boot. Counts a chunk only once its
  // transfer completes, so the print server uses it to tell when a job is done.
  uint32_t getTotalBytesSent() const { return _bytesSent; }

  // Printer info (copies, safe from any task)
  String getDeviceId() const;
  String getManufacturer() const;
  String getProduct() const;
  String getStatusText() const;

private:
  volatile PrinterState _state;
  volatile uint32_t _epoch;
  volatile uint32_t _bytesSent;
  volatile bool _xferInFlight;    // _bulkXfer holds data not yet accepted
  volatile uint32_t _xferStartMs;

  // Printer info, guarded by _infoMutex
  SemaphoreHandle_t _infoMutex;
  String _deviceId;
  String _manufacturer;
  String _product;
  String _statusText;

  StreamBufferHandle_t _stream;
  volatile bool* _jobActive;

  // Client task only
  usb_host_client_handle_t _clientHandle;
  usb_device_handle_t _deviceHandle;
  usb_transfer_t* _bulkXfer;   // one 64-byte bulk OUT transfer, never freed
  usb_transfer_t* _ctrlXfer;   // one control transfer, never freed
  volatile bool _ctrlInFlight;
  volatile bool _bulkSubmitted;  // _bulkXfer is owned by the USB stack
  volatile bool _bulkXferDone;   // set by the bulk completion callback
  uint8_t _epOut;
  uint8_t _epIn;
  uint16_t _epOutMPS;
  uint8_t _ifaceNum;
  uint8_t _altSetting;
  bool _ifaceClaimed;
  volatile uint8_t _pendingDevAddr;  // set by NEW_DEV callback, 0 = none
  volatile bool _devGone;            // set by DEV_GONE callback
  uint8_t _bulkRetries;

  static void _daemonTask(void* arg);
  static void _clientTask(void* arg);
  void _clientLoop();

  static void _clientEventCallback(const usb_host_client_event_msg_t* eventMsg, void* arg);
  static void _bulkDoneCallback(usb_transfer_t* t);
  static void _ctrlDoneCallback(usb_transfer_t* t);

  bool _openDevice(uint8_t devAddr);
  bool _findPrinterInterface();
  void _closeDevice();
  bool _getDeviceId();
  bool _clearHalt(uint8_t ep);
  bool _controlSync(uint32_t timeoutMs);
  void _pumpEvents(uint32_t timeoutMs);
  void _discardStream();
  void _setInfo(const String& mfg, const String& product, const String& id);
  void _setStatus(const char* text);
};

#endif // USB_PRINTER_H
