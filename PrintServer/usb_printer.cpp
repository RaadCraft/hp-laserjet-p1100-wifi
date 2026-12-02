#include "usb_printer.h"
#include "config.h"
#include <esp_task_wdt.h>

// ============================================================
//  UsbPrinter
//
//  All usb_host_client_* calls, device open/close, interface claim and
//  transfer submits happen in the usb_client task. Transfer and client-event
//  callbacks run inside usb_host_client_handle_events(), which is also only
//  called from that task, so the callbacks just set flags.
// ============================================================

// USB standard request: CLEAR_FEATURE(ENDPOINT_HALT)
#define USB_REQ_CLEAR_FEATURE   0x01
#define USB_FEATURE_EP_HALT     0x00

// The Arduino-ESP32 core builds the USB host library with
// CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK=y. With that option the library
// cancels enumeration of every device, hubs included, unless this callback
// returns true. It runs in the host library's context, so it only accepts.
static bool _enumFilter(const usb_device_desc_t* devDesc, uint8_t* bConfigurationValue) {
  (void)devDesc;
  *bConfigurationValue = 1;
  return true;
}

UsbPrinter::UsbPrinter()
  : _state(PRINTER_DISCONNECTED),
    _epoch(0), _bytesSent(0),
    _xferInFlight(false), _xferStartMs(0),
    _infoMutex(nullptr),
    _stream(nullptr), _jobActive(nullptr),
    _clientHandle(nullptr),
    _deviceHandle(nullptr),
    _bulkXfer(nullptr), _ctrlXfer(nullptr), _ctrlInFlight(false),
    _bulkSubmitted(false), _bulkXferDone(false),
    _epOut(0), _epIn(0), _epOutMPS(64),
    _ifaceNum(0), _altSetting(0), _ifaceClaimed(false),
    _pendingDevAddr(0), _devGone(false), _bulkRetries(0) {}

bool UsbPrinter::begin(StreamBufferHandle_t stream, volatile bool* jobActive) {
  _stream = stream;
  _jobActive = jobActive;
  _infoMutex = xSemaphoreCreateMutex();
  _setStatus("No printer");

  usb_host_config_t hostConfig = {};
  hostConfig.skip_phy_setup = false;
  hostConfig.intr_flags = ESP_INTR_FLAG_LEVEL1;
  hostConfig.enum_filter_cb = _enumFilter;

  esp_err_t err = usb_host_install(&hostConfig);
  if (err != ESP_OK) {
    Serial.printf("[USB] Host install failed: %s\n", esp_err_to_name(err));
    return false;
  }

  if (xTaskCreatePinnedToCore(_daemonTask, "usb_daemon", USB_DAEMON_TASK_STACK_SIZE,
                              this, USB_DAEMON_TASK_PRIORITY, nullptr, 1) != pdPASS ||
      xTaskCreatePinnedToCore(_clientTask, "usb_client", USB_HOST_TASK_STACK_SIZE,
                              this, USB_HOST_TASK_PRIORITY, nullptr, 1) != pdPASS) {
    Serial.println("[USB] Failed to create USB tasks");
    return false;
  }
  return true;
}

// ------------------------------------------------------------
//  Host library daemon. Blocks until there is library work to do.
//  Not subscribed to the task watchdog because it waits forever.
// ------------------------------------------------------------
void UsbPrinter::_daemonTask(void* arg) {
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
  }
}

// ------------------------------------------------------------
//  Client task
// ------------------------------------------------------------
void UsbPrinter::_clientTask(void* arg) {
  UsbPrinter* self = (UsbPrinter*)arg;

  usb_host_client_config_t clientConfig = {};
  clientConfig.is_synchronous = false;
  clientConfig.max_num_event_msg = 5;
  clientConfig.async.client_event_callback = _clientEventCallback;
  clientConfig.async.callback_arg = self;

  esp_err_t err = usb_host_client_register(&clientConfig, &self->_clientHandle);
  if (err == ESP_OK) err = usb_host_transfer_alloc(USB_BULK_CHUNK, 0, &self->_bulkXfer);
  if (err == ESP_OK) err = usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + USB_DEVICE_ID_MAX,
                                                   0, &self->_ctrlXfer);
  if (err != ESP_OK) {
    Serial.printf("[USB] Client setup failed: %s\n", esp_err_to_name(err));
    vTaskDelete(nullptr);
    return;
  }
  self->_bulkXfer->callback = _bulkDoneCallback;
  self->_bulkXfer->context = self;
  self->_ctrlXfer->callback = _ctrlDoneCallback;
  self->_ctrlXfer->context = self;

  // A printer that enumerated before the client registered sends no NEW_DEV
  // event, so look for it now.
  uint8_t addrs[4];
  int numDev = 0;
  if (usb_host_device_addr_list_fill(sizeof(addrs), addrs, &numDev) == ESP_OK && numDev > 0) {
    self->_pendingDevAddr = addrs[0];
  }

  esp_task_wdt_add(nullptr);
  Serial.println("[USB] Host ready, waiting for a printer");
  self->_clientLoop();
}

void UsbPrinter::_clientLoop() {
  bool needSubmit = false;    // _bulkXfer holds data that was not submitted yet
  uint32_t retryAt = 0;
  uint32_t lastStallLog = 0;
  bool stalledLogged = false;

  for (;;) {
    esp_task_wdt_reset();

    if (_devGone) {
      _devGone = false;
      Serial.println("[USB] Device gone");
      _closeDevice();
      needSubmit = false;
    }

    if (_pendingDevAddr != 0 && _deviceHandle == nullptr) {
      uint8_t addr = _pendingDevAddr;
      _pendingDevAddr = 0;
      _openDevice(addr);
    }

    if (_state != PRINTER_READY) {
      // No printer: throw away whatever an aborted job left behind.
      _discardStream();
      _pumpEvents(100);
      continue;
    }

    // Take the next piece of print data. Trigger level is one chunk, so this
    // returns a full chunk, or a short tail after the timeout.
    if (!_xferInFlight) {
      size_t n = xStreamBufferReceive(_stream, _bulkXfer->data_buffer,
                                      _epOutMPS, pdMS_TO_TICKS(20));
      if (n > 0) {
        _bulkXfer->device_handle = _deviceHandle;
        _bulkXfer->bEndpointAddress = _epOut;
        _bulkXfer->num_bytes = n;
        _xferStartMs = millis();
        _xferInFlight = true;
        needSubmit = true;
        // Due now. Not 0: once millis() passes 2^31 (about 24.9 days),
        // the signed check below would read 0 as a time in the future.
        retryAt = millis();
      }
    }

    if (needSubmit && (int32_t)(millis() - retryAt) >= 0) {
      _bulkXferDone = false;
      esp_err_t err = usb_host_transfer_submit(_bulkXfer);
      if (err == ESP_OK) {
        needSubmit = false;
        _bulkSubmitted = true;
      } else {
        Serial.printf("[USB] Submit failed: %s, retrying\n", esp_err_to_name(err));
        retryAt = millis() + 500;
      }
    }

    // While a transfer is out, block here until it completes (the stack
    // wakes this call) or 1 s passes. A printer that is out of paper NAKs
    // forever; the transfer just stays pending and the watchdog is still fed.
    _pumpEvents(_bulkSubmitted ? 1000 : (needSubmit ? 50 : 0));

    if (_bulkSubmitted && _bulkXferDone) {
      _bulkXferDone = false;
      _bulkSubmitted = false;
      usb_transfer_status_t st = _bulkXfer->status;

      if (st == USB_TRANSFER_STATUS_COMPLETED) {
        _bytesSent = _bytesSent + _bulkXfer->actual_num_bytes;
        _bulkRetries = 0;
        _xferInFlight = false;
        if (stalledLogged) {
          Serial.printf("[USB] Printer accepting data again after %lus\n",
                        (unsigned long)((millis() - _xferStartMs) / 1000));
          stalledLogged = false;
        }
        _setStatus("Ready");
        _xferStartMs = 0;
      } else if (st == USB_TRANSFER_STATUS_NO_DEVICE || st == USB_TRANSFER_STATUS_CANCELED) {
        // DEV_GONE follows; _closeDevice() cleans up.
        _xferInFlight = false;
      } else {
        // STALL or bus error. The pipe is halted; clear it and resend the
        // same bytes. Never drop them, that would corrupt the job.
        Serial.printf("[USB] Bulk OUT status %d, clearing endpoint and resending\n", (int)st);
        _clearHalt(_epOut);
        if (st == USB_TRANSFER_STATUS_STALL && !_ctrlInFlight) {
          // Also clear the halt on the printer side.
          usb_setup_packet_t* s = (usb_setup_packet_t*)_ctrlXfer->data_buffer;
          s->bmRequestType = USB_BM_REQUEST_TYPE_DIR_OUT | USB_BM_REQUEST_TYPE_TYPE_STANDARD |
                             USB_BM_REQUEST_TYPE_RECIP_ENDPOINT;
          s->bRequest = USB_REQ_CLEAR_FEATURE;
          s->wValue = USB_FEATURE_EP_HALT;
          s->wIndex = _epOut;
          s->wLength = 0;
          _ctrlXfer->num_bytes = sizeof(usb_setup_packet_t);
          _controlSync(1000);
        }
        uint8_t r = _bulkRetries < 10 ? ++_bulkRetries : _bulkRetries;
        needSubmit = true;
        retryAt = millis() + 100 * r;  // back off up to 1 s
      }
    }

    // Report a long pause (paper out, jam, door open) every 10 s.
    if (_xferInFlight && _xferStartMs != 0) {
      uint32_t waited = millis() - _xferStartMs;
      if (waited > USB_STALL_REPORT_MS && millis() - lastStallLog > 10000) {
        lastStallLog = millis();
        stalledLogged = true;
        Serial.printf("[USB] Printer not accepting data for %lus (paper out / jam / busy?)\n",
                      (unsigned long)(waited / 1000));
        _setStatus("Paused: printer not accepting data");
      }
    }
  }
}

void UsbPrinter::_pumpEvents(uint32_t timeoutMs) {
  usb_host_client_handle_events(_clientHandle, pdMS_TO_TICKS(timeoutMs));
}

void UsbPrinter::_discardStream() {
  uint8_t tmp[64];
  while (xStreamBufferReceive(_stream, tmp, sizeof(tmp), 0) > 0) {}
}

// ------------------------------------------------------------
//  Callbacks (run inside usb_host_client_handle_events, client task)
// ------------------------------------------------------------
void UsbPrinter::_clientEventCallback(const usb_host_client_event_msg_t* eventMsg, void* arg) {
  UsbPrinter* self = (UsbPrinter*)arg;
  switch (eventMsg->event) {
    case USB_HOST_CLIENT_EVENT_NEW_DEV:
      Serial.printf("[USB] New device detected, address %d\n", eventMsg->new_dev.address);
      if (self->_deviceHandle == nullptr) {
        self->_pendingDevAddr = eventMsg->new_dev.address;
      }
      break;
    case USB_HOST_CLIENT_EVENT_DEV_GONE:
      if (eventMsg->dev_gone.dev_hdl == self->_deviceHandle) {
        self->_devGone = true;
      }
      break;
    default:
      break;
  }
}

void UsbPrinter::_bulkDoneCallback(usb_transfer_t* t) {
  ((UsbPrinter*)t->context)->_bulkXferDone = true;
}

void UsbPrinter::_ctrlDoneCallback(usb_transfer_t* t) {
  ((UsbPrinter*)t->context)->_ctrlInFlight = false;
}

// ------------------------------------------------------------
//  Device setup / teardown
// ------------------------------------------------------------
bool UsbPrinter::_openDevice(uint8_t devAddr) {
  esp_err_t err = usb_host_device_open(_clientHandle, devAddr, &_deviceHandle);
  if (err != ESP_OK) {
    Serial.printf("[USB] Cannot open device: %s\n", esp_err_to_name(err));
    _deviceHandle = nullptr;
    return false;
  }

  _state = PRINTER_CONNECTED;
  _setStatus("Connecting");

  const usb_device_desc_t* devDesc = nullptr;
  uint16_t vid = 0, pid = 0;
  if (usb_host_get_device_descriptor(_deviceHandle, &devDesc) == ESP_OK && devDesc) {
    vid = devDesc->idVendor;
    pid = devDesc->idProduct;
    Serial.printf("[USB] VID 0x%04X, PID 0x%04X\n", vid, pid);
  }

  // Fallback names until the IEEE 1284 Device ID is read.
  String mfg = (vid == 0x03F0) ? String("HP") : String("VID:0x") + String(vid, HEX);
  String prod = String("PID:0x") + String(pid, HEX);
  _setInfo(mfg, prod, "");

  if (!_findPrinterInterface()) {
    // Keep the device open so DEV_GONE still reaches us.
    _state = PRINTER_ERROR;
    _setStatus("Not a printer interface (Smart Install on?)");
    return false;
  }

  err = usb_host_interface_claim(_clientHandle, _deviceHandle, _ifaceNum, _altSetting);
  if (err != ESP_OK) {
    Serial.printf("[USB] Interface claim failed: %s\n", esp_err_to_name(err));
    _state = PRINTER_ERROR;
    _setStatus("Could not claim printer interface");
    return false;
  }
  _ifaceClaimed = true;
  Serial.printf("[USB] Claimed interface %d alt %d\n", _ifaceNum, _altSetting);

  _getDeviceId();

  // Wait until the print server has dropped any job from before the
  // disconnect, then throw away its leftover bytes. The server only accepts
  // new jobs once we are READY, so nothing old can reach the printer.
  while (_jobActive && *_jobActive && !_devGone) {
    esp_task_wdt_reset();
    _pumpEvents(100);
  }
  if (_devGone) return false;
  _discardStream();

  _state = PRINTER_READY;
  _setStatus("Ready");
  Serial.println("[USB] Printer ready");
  return true;
}

bool UsbPrinter::_findPrinterInterface() {
  const usb_config_desc_t* configDesc;
  esp_err_t err = usb_host_get_active_config_descriptor(_deviceHandle, &configDesc);
  if (err != ESP_OK) {
    Serial.printf("[USB] Cannot read config descriptor: %s\n", esp_err_to_name(err));
    return false;
  }

  // Prefer a uni- or bidirectional printer interface; 1284.4 only as fallback.
  int bestScore = 0;
  bool sawMassStorage = false;
  const uint8_t* p = (const uint8_t*)configDesc;
  uint16_t totalLen = configDesc->wTotalLength;
  int offset = 0;

  while (offset + 2 <= totalLen) {
    const usb_standard_desc_t* desc = (const usb_standard_desc_t*)(p + offset);
    if (desc->bLength == 0) break;

    if (desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
      const usb_intf_desc_t* intf = (const usb_intf_desc_t*)desc;
      Serial.printf("[USB] Interface %d alt %d: class 0x%02X sub 0x%02X proto 0x%02X\n",
                    intf->bInterfaceNumber, intf->bAlternateSetting, intf->bInterfaceClass,
                    intf->bInterfaceSubClass, intf->bInterfaceProtocol);

      if (intf->bInterfaceClass == USB_CLASS_MASS_STORAGE) sawMassStorage = true;

      if (intf->bInterfaceClass == USB_CLASS_PRINTER &&
          intf->bInterfaceSubClass == USB_SUBCLASS_PRINTER) {
        int score = (intf->bInterfaceProtocol == USB_PROTOCOL_BIDIR ||
                     intf->bInterfaceProtocol == USB_PROTOCOL_UNIDIR) ? 2 : 1;
        uint8_t epOut = 0, epIn = 0;
        uint16_t mps = 64;

        int epOffset = offset + desc->bLength;
        int found = 0;
        while (found < intf->bNumEndpoints && epOffset + 2 <= totalLen) {
          const usb_standard_desc_t* d = (const usb_standard_desc_t*)(p + epOffset);
          if (d->bLength == 0 || d->bDescriptorType == USB_B_DESCRIPTOR_TYPE_INTERFACE) break;
          if (d->bDescriptorType == USB_B_DESCRIPTOR_TYPE_ENDPOINT) {
            found++;
            const usb_ep_desc_t* ep = (const usb_ep_desc_t*)d;
            if ((ep->bmAttributes & 0x03) == USB_BM_ATTRIBUTES_XFER_BULK) {
              if (ep->bEndpointAddress & 0x80) {
                epIn = ep->bEndpointAddress;
              } else {
                epOut = ep->bEndpointAddress;
                mps = ep->wMaxPacketSize & 0x7FF;
              }
            }
          }
          epOffset += d->bLength;
        }

        if (epOut != 0 && score > bestScore) {
          bestScore = score;
          _ifaceNum = intf->bInterfaceNumber;
          _altSetting = intf->bAlternateSetting;
          _epOut = epOut;
          _epIn = epIn;
          // Single 64-byte packets only (ESP32-S3 DWC2 bulk OUT erratum).
          _epOutMPS = min<uint16_t>(mps ? mps : 64, USB_BULK_CHUNK);
        }
      }
    }
    offset += desc->bLength;
  }

  if (bestScore == 0) {
    if (sawMassStorage) {
      Serial.println("[USB] Only a mass-storage interface found. This is HP Smart Install "
                     "(fake CD-ROM). Disable it with SIUtility.exe on Windows.");
    } else {
      Serial.println("[USB] No printer interface found, not a printer");
    }
    return false;
  }

  Serial.printf("[USB] Printer interface %d alt %d, bulk OUT 0x%02X (chunk %d), bulk IN 0x%02X\n",
                _ifaceNum, _altSetting, _epOut, _epOutMPS, _epIn);
  return true;
}

void UsbPrinter::_closeDevice() {
  // Mark not ready first so the print server aborts the job right away.
  _state = PRINTER_DISCONNECTED;
  _epoch = _epoch + 1;

  if (_deviceHandle != nullptr) {
    if (_bulkSubmitted && _epOut) {
      // Halt and flush the pipe; the stack then returns the transfer.
      usb_host_endpoint_halt(_deviceHandle, _epOut);
      usb_host_endpoint_flush(_deviceHandle, _epOut);
    }
    // Wait for the stack to hand back any transfer before releasing.
    uint32_t start = millis();
    while ((_bulkSubmitted && !_bulkXferDone) || _ctrlInFlight) {
      if (millis() - start > 3000) {
        Serial.println("[USB] Transfer did not return after flush");
        break;
      }
      esp_task_wdt_reset();
      _pumpEvents(100);
    }
    _bulkXferDone = false;
    _bulkSubmitted = false;
    _xferInFlight = false;
    _xferStartMs = 0;

    if (_epOut) usb_host_endpoint_clear(_deviceHandle, _epOut);
    if (_ifaceClaimed) {
      usb_host_interface_release(_clientHandle, _deviceHandle, _ifaceNum);
      _ifaceClaimed = false;
    }
    usb_host_device_close(_clientHandle, _deviceHandle);
    _deviceHandle = nullptr;
  }

  _discardStream();
  _epOut = 0;
  _epIn = 0;
  _bulkRetries = 0;
  _setInfo("", "", "");
  _setStatus("No printer");
  Serial.println("[USB] Device closed");
}

// Clears a halted pipe on the host side so it accepts new transfers.
bool UsbPrinter::_clearHalt(uint8_t ep) {
  usb_host_endpoint_halt(_deviceHandle, ep);
  usb_host_endpoint_flush(_deviceHandle, ep);
  esp_err_t err = usb_host_endpoint_clear(_deviceHandle, ep);
  if (err != ESP_OK) {
    Serial.printf("[USB] endpoint_clear failed: %s\n", esp_err_to_name(err));
  }
  return err == ESP_OK;
}

// Submits _ctrlXfer and waits for it. ESP-IDF ignores transfer timeouts, so
// on timeout the transfer stays marked in flight and is not reused until
// the stack returns it.
bool UsbPrinter::_controlSync(uint32_t timeoutMs) {
  _ctrlXfer->device_handle = _deviceHandle;
  _ctrlXfer->bEndpointAddress = 0;
  _ctrlXfer->timeout_ms = timeoutMs;
  _ctrlInFlight = true;

  esp_err_t err = usb_host_transfer_submit_control(_clientHandle, _ctrlXfer);
  if (err != ESP_OK) {
    _ctrlInFlight = false;
    Serial.printf("[USB] Control submit failed: %s\n", esp_err_to_name(err));
    return false;
  }

  uint32_t start = millis();
  while (_ctrlInFlight && millis() - start < timeoutMs) {
    esp_task_wdt_reset();
    _pumpEvents(50);
  }
  if (_ctrlInFlight) {
    Serial.println("[USB] Control transfer timed out");
    return false;
  }
  return _ctrlXfer->status == USB_TRANSFER_STATUS_COMPLETED;
}

bool UsbPrinter::_getDeviceId() {
  if (_deviceHandle == nullptr || _ctrlInFlight) return false;

  // USB printer class GET_DEVICE_ID. wIndex = interface << 8 | alt setting.
  usb_setup_packet_t* setup = (usb_setup_packet_t*)_ctrlXfer->data_buffer;
  setup->bmRequestType = USB_BM_REQUEST_TYPE_DIR_IN |
                         USB_BM_REQUEST_TYPE_TYPE_CLASS |
                         USB_BM_REQUEST_TYPE_RECIP_INTERFACE;
  setup->bRequest = USB_PRINTER_GET_DEVICE_ID;
  setup->wValue = 0;  // config index
  setup->wIndex = (_ifaceNum << 8) | _altSetting;
  setup->wLength = USB_DEVICE_ID_MAX;
  _ctrlXfer->num_bytes = sizeof(usb_setup_packet_t) + USB_DEVICE_ID_MAX;

  if (!_controlSync(2000)) return false;

  int got = (int)_ctrlXfer->actual_num_bytes - (int)sizeof(usb_setup_packet_t);
  if (got <= 2) return false;
  const uint8_t* data = _ctrlXfer->data_buffer + sizeof(usb_setup_packet_t);

  // First two bytes are the length (including themselves), big-endian per
  // spec; some printers send little-endian.
  int len = (data[0] << 8) | data[1];
  if (len < 2 || len > got) len = (data[1] << 8) | data[0];
  if (len < 2 || len > got) len = got;
  String id((const char*)(data + 2), len - 2);
  Serial.printf("[USB] Device ID: %s\n", id.c_str());

  // Pull MFG/MDL out of "KEY:value;KEY:value;"
  auto field = [&](const char* a, const char* b) -> String {
    for (const char* key : {a, b}) {
      String k = String(key) + ":";
      int i = id.indexOf(k);
      if (i >= 0 && (i == 0 || id[i - 1] == ';')) {
        int s = i + k.length();
        int e = id.indexOf(';', s);
        String v = id.substring(s, e < 0 ? id.length() : e);
        v.trim();
        return v;
      }
    }
    return String();
  };
  String mfg = field("MFG", "MANUFACTURER");
  String mdl = field("MDL", "MODEL");
  if (mfg.length() == 0) mfg = getManufacturer();
  if (mdl.length() == 0) mdl = getProduct();
  _setInfo(mfg, mdl, id);
  Serial.printf("[USB] Manufacturer: %s, model: %s\n", mfg.c_str(), mdl.c_str());
  return true;
}

// ------------------------------------------------------------
//  Thread-safe info
// ------------------------------------------------------------
void UsbPrinter::_setInfo(const String& mfg, const String& product, const String& id) {
  xSemaphoreTake(_infoMutex, portMAX_DELAY);
  _manufacturer = mfg;
  _product = product;
  _deviceId = id;
  xSemaphoreGive(_infoMutex);
}

void UsbPrinter::_setStatus(const char* text) {
  if (_infoMutex == nullptr) return;
  xSemaphoreTake(_infoMutex, portMAX_DELAY);
  if (_statusText != text) _statusText = text;
  xSemaphoreGive(_infoMutex);
}

#define GUARDED_COPY(field)                         \
  String out;                                       \
  if (_infoMutex == nullptr) return out;            \
  xSemaphoreTake(_infoMutex, portMAX_DELAY);        \
  out = field;                                      \
  xSemaphoreGive(_infoMutex);                       \
  return out;

String UsbPrinter::getDeviceId() const { GUARDED_COPY(_deviceId) }
String UsbPrinter::getManufacturer() const { GUARDED_COPY(_manufacturer) }
String UsbPrinter::getProduct() const { GUARDED_COPY(_product) }
String UsbPrinter::getStatusText() const { GUARDED_COPY(_statusText) }

uint32_t UsbPrinter::getStalledMs() const {
  uint32_t start = _xferStartMs;
  if (!_xferInFlight || start == 0) return 0;
  uint32_t waited = millis() - start;
  return waited > USB_STALL_REPORT_MS ? waited : 0;
}
