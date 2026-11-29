#ifndef PRINT_SERVER_H
#define PRINT_SERVER_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>
#include "usb_printer.h"
#include "config.h"

struct PrintJob {
  bool active;
  uint32_t bytesReceived;
  uint32_t bytesSent;
  uint32_t startTime;
  char clientIP[16];
};

// Raw socket (port 9100) server running in its own task.
//
// - Listens only while the printer is ready, so CUPS gets "connection
//   refused" and retries when it is not.
// - Handles one client at a time; others wait in the listen backlog.
// - Copies received data into a PSRAM stream buffer that the USB task drains.
// - At end of input, waits until the printer has accepted every byte, then
//   closes the socket.
// - If the printer goes away mid-job, drops the buffered data and closes.
//   CUPS retries the job only if it was still sending (see _runJob()).
class PrintServer {
public:
  PrintServer(UsbPrinter& printer);

  // Allocates the stream buffer. Call before UsbPrinter::begin().
  bool begin();
  // Starts the network task. Call after WiFi is initialised.
  bool start();

  StreamBufferHandle_t stream() const { return _stream; }
  volatile bool* jobActiveFlag() { return &_jobActive; }

  PrintJob getCurrentJob() const;
  // Jobs whose input ended cleanly and reached the printer in full.
  uint32_t getTotalJobs() const { return _totalJobs; }
  uint32_t getTotalBytes() const { return _totalBytes; }
  // Jobs cut short: printer gone, connection error or idle timeout.
  uint32_t getIncompleteJobs() const { return _incompleteJobs; }
  bool isListening() const { return _listenFd >= 0; }

private:
  UsbPrinter& _printer;
  StreamBufferHandle_t _stream;
  StaticStreamBuffer_t _streamStruct;  // internal RAM; storage is in PSRAM
  uint8_t* _streamStorage;

  volatile int _listenFd;
  volatile bool _jobActive;
  PrintJob _job;
  mutable portMUX_TYPE _jobLock;

  volatile uint32_t _totalJobs;
  volatile uint32_t _totalBytes;
  volatile uint32_t _incompleteJobs;

  uint8_t _netBuf[4096];  // internal RAM

  static void _taskEntry(void* arg);
  void _run();
  bool _openListener();
  void _closeListener();
  void _runJob(int fd, const char* ip);
  bool _push(const uint8_t* data, size_t len, uint32_t epoch, uint32_t sentBase);
  bool _printerOk(uint32_t epoch) const;
  void _updateSent(uint32_t sentBase);
};

#endif // PRINT_SERVER_H
