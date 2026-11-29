#include "print_server.h"
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <errno.h>

PrintServer::PrintServer(UsbPrinter& printer)
  : _printer(printer),
    _stream(nullptr), _streamStorage(nullptr),
    _listenFd(-1), _jobActive(false),
    _jobLock(portMUX_INITIALIZER_UNLOCKED),
    _totalJobs(0), _totalBytes(0), _incompleteJobs(0) {
  memset(&_job, 0, sizeof(_job));
}

bool PrintServer::begin() {
  // FreeRTOS allocates from internal RAM, so build the stream buffer by hand:
  // control block in internal RAM (this object), storage in PSRAM. The USB
  // task copies 64-byte chunks out of it into a DMA-capable transfer buffer;
  // USB DMA never touches PSRAM.
  size_t size = PRINT_BUFFER_SIZE;
  _streamStorage = (uint8_t*)heap_caps_malloc(size + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (_streamStorage == nullptr) {
    size = 16 * 1024;
    _streamStorage = (uint8_t*)heap_caps_malloc(size + 1, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    Serial.println("[Print] PSRAM not available, using a 16 KB internal buffer");
  }
  if (_streamStorage == nullptr) {
    Serial.println("[Print] Cannot allocate print buffer");
    return false;
  }

  _stream = xStreamBufferCreateStatic(size, USB_BULK_CHUNK, _streamStorage, &_streamStruct);
  if (_stream == nullptr) {
    Serial.println("[Print] Stream buffer create failed");
    return false;
  }
  Serial.printf("[Print] %u KB stream buffer ready\n", (unsigned)(size / 1024));
  return true;
}

bool PrintServer::start() {
  if (_stream == nullptr) return false;
  if (xTaskCreatePinnedToCore(_taskEntry, "print_net", NET_TASK_STACK_SIZE, this,
                              NET_TASK_PRIORITY, nullptr, NET_TASK_CORE) != pdPASS) {
    Serial.println("[Print] Failed to create network task");
    return false;
  }
  return true;
}

PrintJob PrintServer::getCurrentJob() const {
  PrintJob copy;
  portENTER_CRITICAL(&_jobLock);
  copy = _job;
  portEXIT_CRITICAL(&_jobLock);
  return copy;
}

void PrintServer::_taskEntry(void* arg) {
  ((PrintServer*)arg)->_run();
}

bool PrintServer::_printerOk(uint32_t epoch) const {
  return _printer.isReady() && _printer.getEpoch() == epoch;
}

void PrintServer::_updateSent(uint32_t sentBase) {
  uint32_t sent = _printer.getTotalBytesSent() - sentBase;
  portENTER_CRITICAL(&_jobLock);
  _job.bytesSent = sent;
  portEXIT_CRITICAL(&_jobLock);
}

// ------------------------------------------------------------
//  Network task
// ------------------------------------------------------------
void PrintServer::_run() {
  esp_task_wdt_add(nullptr);

  for (;;) {
    esp_task_wdt_reset();

    bool ready = _printer.isReady();
    if (ready && _listenFd < 0) {
      if (!_openListener()) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        continue;
      }
    } else if (!ready && _listenFd >= 0) {
      _closeListener();
    }

    if (_listenFd < 0) {
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    fd_set rf;
    FD_ZERO(&rf);
    FD_SET(_listenFd, &rf);
    struct timeval tv = {1, 0};
    if (select(_listenFd + 1, &rf, nullptr, nullptr, &tv) <= 0) continue;

    struct sockaddr_in addr;
    socklen_t alen = sizeof(addr);
    int fd = accept(_listenFd, (struct sockaddr*)&addr, &alen);
    if (fd < 0) continue;

    char ip[16];
    inet_ntoa_r(addr.sin_addr, ip, sizeof(ip));
    _runJob(fd, ip);
    close(fd);
  }
}

bool PrintServer::_openListener() {
  int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd < 0) return false;

  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

  struct sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(RAW_SOCKET_PORT);

  if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0 || listen(fd, 2) < 0) {
    Serial.printf("[Print] Listen on %d failed: errno %d\n", RAW_SOCKET_PORT, errno);
    close(fd);
    return false;
  }
  _listenFd = fd;
  Serial.printf("[Print] Printer ready, listening on port %d\n", RAW_SOCKET_PORT);
  return true;
}

void PrintServer::_closeListener() {
  int fd = _listenFd;
  _listenFd = -1;
  if (fd >= 0) close(fd);
  Serial.println("[Print] Printer not ready, stopped listening (clients get refused)");
}

// Pushes data into the stream buffer, waiting while the printer is slow or
// paused. Returns false if the printer went away.
bool PrintServer::_push(const uint8_t* data, size_t len, uint32_t epoch, uint32_t sentBase) {
  while (len > 0) {
    esp_task_wdt_reset();
    if (!_printerOk(epoch)) return false;
    size_t n = xStreamBufferSend(_stream, data, len, pdMS_TO_TICKS(1000));
    data += n;
    len -= n;
    _updateSent(sentBase);
  }
  return true;
}

void PrintServer::_runJob(int fd, const char* ip) {
  uint32_t epoch = _printer.getEpoch();
  uint32_t sentBase = _printer.getTotalBytesSent();
  uint32_t startMs = millis();

  portENTER_CRITICAL(&_jobLock);
  _job.active = true;
  _job.bytesReceived = 0;
  _job.bytesSent = 0;
  _job.startTime = startMs;
  strlcpy(_job.clientIP, ip, sizeof(_job.clientIP));
  portEXIT_CRITICAL(&_jobLock);
  _jobActive = true;
  Serial.printf("[Print] New job from %s\n", ip);

  // Detect a client that vanished without closing.
  int one = 1, idle = 60, intvl = 10, cnt = 6;
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));

  bool aborted = false;           // printer went away
  const char* cutShort = nullptr;  // why the input ended early, if it did
  uint32_t received = 0;
  uint32_t lastData = millis();
  uint32_t nextReport = 100 * 1024;

  // 1. Receive until the client closes its side.
  for (;;) {
    esp_task_wdt_reset();
    if (!_printerOk(epoch)) { aborted = true; break; }
    _updateSent(sentBase);

    fd_set rf;
    FD_ZERO(&rf);
    FD_SET(fd, &rf);
    struct timeval tv = {1, 0};
    int r = select(fd + 1, &rf, nullptr, nullptr, &tv);
    if (r < 0) {
      Serial.printf("[Print] select error %d, ending job\n", errno);
      cutShort = "socket error";
      break;
    }
    if (r == 0) {
      if (millis() - lastData > JOB_IDLE_TIMEOUT_MS) {
        Serial.println("[Print] Client idle too long, ending job");
        cutShort = "client idle too long";
        break;
      }
      continue;
    }

    int n = recv(fd, _netBuf, sizeof(_netBuf), 0);
    if (n > 0) {
      lastData = millis();
      received += n;
      portENTER_CRITICAL(&_jobLock);
      _job.bytesReceived = received;
      portEXIT_CRITICAL(&_jobLock);

      if (!_push(_netBuf, n, epoch, sentBase)) { aborted = true; break; }

      if (received >= nextReport) {
        nextReport += 100 * 1024;
        Serial.printf("[Print] Progress: %lu KB received / %lu KB sent\n",
                      (unsigned long)(received / 1024),
                      (unsigned long)((_printer.getTotalBytesSent() - sentBase) / 1024));
      }
    } else if (n == 0) {
      break;  // client finished sending
    } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
      continue;
    } else {
      // Reset by the client (e.g. job cancelled). Send what we have.
      Serial.printf("[Print] Connection error %d, ending job\n", errno);
      cutShort = "connection error";
      break;
    }
  }

  // 2. Let the USB task send everything before telling the client we are done.
  // Done means the printer accepted every received byte. An empty stream
  // buffer is not enough: the USB task takes a chunk out before it marks
  // the chunk in flight. Equality, not >=: both counts wrap at 4 GiB, and
  // the bytes still pending never exceed the buffer, so equal means done.
  while (!aborted) {
    esp_task_wdt_reset();
    if (!_printerOk(epoch)) { aborted = true; break; }
    _updateSent(sentBase);
    if (_printer.getTotalBytesSent() - sentBase == received) break;
    vTaskDelay(pdMS_TO_TICKS(50));
  }

  _updateSent(sentBase);
  unsigned long elapsed = millis() - startMs;

  if (aborted) {
    // Bytes still buffered here are thrown away. After close(), lwIP resets
    // the connection when more data arrives, so a CUPS backend that is still
    // sending fails and (Error Policy retry-job) prints the job again.
    // SO_LINGER cannot force an earlier reset: the Arduino core builds lwIP
    // without it. A backend that already sent the whole job waits for the
    // close, ignores errors there and reports success, so whatever the
    // printer had not taken yet is lost.
    Serial.printf("[Print] Printer gone, job aborted: %lu bytes received, %lu sent\n",
                  (unsigned long)received,
                  (unsigned long)(_printer.getTotalBytesSent() - sentBase));
    _incompleteJobs = _incompleteJobs + 1;
  } else if (cutShort) {
    // The printer got everything that arrived, but the input stopped early.
    Serial.printf("[Print] Job incomplete (%s): %lu bytes in %lu ms\n",
                  cutShort, (unsigned long)received, elapsed);
    _incompleteJobs = _incompleteJobs + 1;
  } else {
    Serial.printf("[Print] Job done: %lu bytes in %lu ms\n",
                  (unsigned long)received, elapsed);
    _totalJobs = _totalJobs + 1;
    _totalBytes = _totalBytes + received;
  }

  portENTER_CRITICAL(&_jobLock);
  _job.active = false;
  portEXIT_CRITICAL(&_jobLock);
  // Cleared last: the USB task waits for this before marking a new printer
  // ready, and our caller closes the socket right after.
  _jobActive = false;
}
