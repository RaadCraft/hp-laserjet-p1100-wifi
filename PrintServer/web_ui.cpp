#include "web_ui.h"

static const char PAGE[] PROGMEM = R"html(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>HP Print Server</title>
<style>
  :root { --bg:#f6f7f9; --card:#fff; --fg:#1d2330; --muted:#667085; --line:#e4e7ec;
          --ok:#067647; --okbg:#dcfae6; --warn:#b54708; --warnbg:#fef0c7;
          --bad:#b42318; --badbg:#fee4e2; --accent:#1570ef; }
  @media (prefers-color-scheme: dark) {
    :root { --bg:#0c111d; --card:#161b26; --fg:#e4e7ec; --muted:#94969c; --line:#2a303c;
            --ok:#75e0a7; --okbg:#053321; --warn:#fdb022; --warnbg:#4e1d09;
            --bad:#fda29b; --badbg:#55160c; --accent:#53b1fd; }
  }
  * { box-sizing:border-box; margin:0; padding:0; }
  body { font:15px/1.5 system-ui,-apple-system,"Segoe UI",sans-serif; background:var(--bg); color:var(--fg); }
  main { max-width:560px; margin:0 auto; padding:20px 16px 40px; }
  h1 { font-size:1.3rem; margin-bottom:16px; }
  section { background:var(--card); border:1px solid var(--line); border-radius:10px; padding:16px; margin-bottom:14px; }
  h2 { font-size:.75rem; text-transform:uppercase; letter-spacing:.06em; color:var(--muted); margin-bottom:8px; }
  .row { display:flex; justify-content:space-between; gap:12px; padding:6px 0; border-bottom:1px solid var(--line); }
  .row:last-child { border-bottom:0; }
  .row span:first-child { color:var(--muted); }
  .row span:last-child { text-align:right; overflow-wrap:anywhere; }
  .pill { padding:1px 10px; border-radius:99px; font-size:.8rem; font-weight:600; }
  .ok { color:var(--ok); background:var(--okbg); }
  .warn { color:var(--warn); background:var(--warnbg); }
  .bad { color:var(--bad); background:var(--badbg); }
  .bar { height:6px; background:var(--line); border-radius:3px; overflow:hidden; margin-top:6px; }
  .bar div { height:100%; width:0; background:var(--accent); transition:width .3s; }
  select, input { width:100%; padding:9px 10px; margin-top:8px; border:1px solid var(--line); border-radius:8px;
                  background:var(--bg); color:var(--fg); font:inherit; }
  .btns { display:flex; gap:8px; margin-top:10px; }
  button { flex:1; padding:9px; border:0; border-radius:8px; background:var(--accent); color:#fff; font:inherit; font-weight:600; cursor:pointer; }
  button.danger { background:var(--badbg); color:var(--bad); flex:0 0 auto; padding:7px 14px; }
  p.note { color:var(--muted); font-size:.9rem; }
  code { font-size:.85rem; }
</style>
</head>
<body>
<main>
  <h1>HP Print Server</h1>

  <section>
    <h2>Printer</h2>
    <div class="row"><span>Status</span><span id="p-status" class="pill bad">No printer</span></div>
    <div class="row"><span>Model</span><span id="p-model">-</span></div>
    <div class="row"><span>Port 9100</span><span id="p-listen">-</span></div>
    <div id="job" hidden>
      <div class="row"><span>Job</span><span id="j-info">-</span></div>
      <div class="bar"><div id="j-bar"></div></div>
    </div>
  </section>

  <section>
    <h2>Wi-Fi</h2>
    <div class="row"><span>Status</span><span id="w-status" class="pill bad">-</span></div>
    <div class="row"><span>Network</span><span id="w-ssid">-</span></div>
    <div class="row"><span>IP address</span><span id="w-ip">-</span></div>
    <div class="row"><span>Signal</span><span id="w-rssi">-</span></div>
    <div id="w-setup" hidden>
      <select id="w-select"><option value="">Scan to list networks</option></select>
      <input type="password" id="w-pass" placeholder="Password">
      <div class="btns"><button onclick="scan()">Scan</button><button onclick="join()">Connect</button></div>
    </div>
    <p class="note" id="w-note" hidden>Wi-Fi settings only work from the )html" AP_SSID R"html(
    network. The board opens it at power-on when it cannot reach the saved network.</p>
  </section>

  <section>
    <h2>System</h2>
    <div class="row"><span>Uptime</span><span id="s-up">-</span></div>
    <div class="row"><span>Free RAM / PSRAM</span><span id="s-mem">-</span></div>
    <div class="row"><span>Jobs completed</span><span id="s-jobs">0</span></div>
    <div class="row"><span>Jobs incomplete</span><span id="s-incomplete">0</span></div>
    <div class="btns"><button class="danger" onclick="restart()">Restart</button></div>
  </section>

  <section>
    <h2>CUPS setup</h2>
    <p class="note">P1100 series printers are host-based, so jobs must be rendered by CUPS with foo2zjs.
    Add one CUPS queue for this device and share it; clients print to that queue.</p>
    <div class="row"><span>Device URI</span><span><code id="uri">-</code></span></div>
    <div class="row"><span>Driver (P1102)</span><span>HP LaserJet Pro P1102 Foomatic/foo2zjs-z2</span></div>
    <div class="row"><span>Error policy</span><span>retry-job</span></div>
  </section>
</main>
<script>
const $ = id => document.getElementById(id);
const kb = b => (b / 1024).toFixed(1) + ' KB';
const H = { 'X-PrintServer': '1' };  // the board refuses changes without it
function pill(el, text, cls) { el.textContent = text; el.className = 'pill ' + cls; }

function refresh() {
  fetch('/api/status').then(r => r.json()).then(d => {
    const p = d.printer;
    pill($('p-status'), p.status || 'No printer',
         p.ready && !p.stalledMs ? 'ok' : (p.connected || p.ready ? 'warn' : 'bad'));
    $('p-model').textContent = [p.manufacturer, p.product].filter(Boolean).join(' ') || '-';
    $('p-listen').textContent = d.server.listening ? 'accepting jobs' : 'closed (printer not ready)';

    $('job').hidden = !d.job.active;
    if (d.job.active) {
      $('j-info').textContent = kb(d.job.bytesReceived) + ' in, ' + kb(d.job.bytesSent) + ' to printer, from ' + d.job.client;
      $('j-bar').style.width = (d.job.bytesReceived ? 100 * d.job.bytesSent / d.job.bytesReceived : 0).toFixed(0) + '%';
    }

    const w = d.wifi;
    pill($('w-status'), w.connected ? 'Connected' : (w.mode === 'ap' ? 'Setup AP' : 'Disconnected'),
         w.connected ? 'ok' : (w.mode === 'ap' ? 'warn' : 'bad'));
    $('w-ssid').textContent = w.ssid || '-';
    $('w-ip').textContent = w.ip;
    $('w-rssi').textContent = w.connected ? w.rssi + ' dBm' : '-';
    $('w-setup').hidden = w.mode !== 'ap';
    $('w-note').hidden = w.mode === 'ap';
    $('uri').textContent = 'socket://' + w.ip + ':9100';

    const s = d.stats, up = s.uptime;
    $('s-up').textContent = Math.floor(up / 86400) + 'd ' + Math.floor(up % 86400 / 3600) + 'h ' + Math.floor(up % 3600 / 60) + 'm';
    $('s-mem').textContent = Math.round(s.freeHeap / 1024) + ' KB / ' + Math.round(s.freePsram / 1024) + ' KB';
    $('s-jobs').textContent = s.totalJobs;
    $('s-incomplete').textContent = s.incompleteJobs;
  }).catch(() => {});
}

function scan() {
  const sel = $('w-select');
  sel.innerHTML = '<option value="">Scanning...</option>';
  fetch('/api/wifi/scan', { headers: H }).then(r => r.json()).then(nets => {
    if (nets.error) { sel.innerHTML = '<option value="">Scan to list networks</option>'; alert(nets.error); return; }
    sel.innerHTML = '<option value="">Select a network</option>';
    nets.sort((a, b) => b.rssi - a.rssi).forEach(n => {
      const o = document.createElement('option');
      o.value = n.ssid;
      o.textContent = n.ssid + ' (' + n.rssi + ' dBm)' + (n.secure ? '' : ' open');
      sel.appendChild(o);
    });
  });
}

function join() {
  const ssid = $('w-select').value;
  if (!ssid) { alert('Select a network first'); return; }
  fetch('/api/wifi/connect', {
    method: 'POST',
    headers: { ...H, 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'ssid=' + encodeURIComponent(ssid) + '&password=' + encodeURIComponent($('w-pass').value)
  }).then(r => r.json()).then(d => {
    if (d.error) {
      alert(d.error);
    } else if (d.success) {
      alert('Connected. New address: http://' + d.ip);
      setTimeout(() => location.href = 'http://' + d.ip, 3000);
    } else {
      alert('Could not connect. Check the password. The saved network is unchanged.');
    }
  }).catch(() => {
    // Joining can move the setup AP to the router's channel and drop this browser.
    alert('No answer from the board. If it joined your network, find it there; otherwise rejoin the setup network and try again.');
  });
}

function restart() {
  if (!confirm('Restart the print server?')) return;
  const reload = () => setTimeout(() => location.reload(), 10000);
  fetch('/api/restart', { method: 'POST', headers: H }).then(r => r.json()).then(d => {
    if (d.error) alert(d.error); else reload();
  }).catch(reload);
}

refresh();
setInterval(refresh, 2000);
</script>
</body>
</html>
)html";

// Minimal JSON string escaping for values that come from the network or USB.
static String jsonStr(const String& s) {
  String out = "\"";
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) { out += ' '; }
    else { out += c; }
  }
  return out + "\"";
}

WebUI::WebUI(WiFiManager& wifi, UsbPrinter& printer, PrintServer& printSvr)
  : _server(WEB_SERVER_PORT), _wifi(wifi), _printer(printer), _printSvr(printSvr) {}

void WebUI::begin() {
  // Host is collected here too: the server's own hostHeader() keeps the
  // previous request's value when a request has none.
  static const char* headers[] = {"Host", "X-PrintServer"};
  _server.collectHeaders(headers, 2);

  _server.on("/", HTTP_GET, [this]() { _handleRoot(); });
  _server.on("/api/status", HTTP_GET, [this]() { _handleStatus(); });
  _server.on("/api/wifi/scan", HTTP_GET, [this]() { _handleWifiScan(); });
  _server.on("/api/wifi/connect", HTTP_POST, [this]() { _handleWifiConnect(); });
  _server.on("/api/restart", HTTP_POST, [this]() { _handleRestart(); });
  _server.onNotFound([this]() { _handleNotFound(); });

  _server.begin();
  Serial.printf("[Web] Status page on port %d\n", WEB_SERVER_PORT);
}

void WebUI::task() {
  _server.handleClient();
}

void WebUI::_handleRoot() {
  _server.send_P(200, "text/html", PAGE);
}

void WebUI::_handleStatus() {
  PrintJob job = _printSvr.getCurrentJob();
  bool b;

  String json = "{\"wifi\":{";
  b = _wifi.isConnected();
  json += "\"connected\":" + String(b ? "true" : "false");
  json += ",\"ssid\":" + jsonStr(_wifi.getSSID());
  json += ",\"ip\":" + jsonStr(_wifi.getIP());
  json += ",\"rssi\":" + String(_wifi.getRSSI());
  json += ",\"mode\":\"" + String(_wifi.getMode() == WSTATE_STATION ? "station" : "ap") + "\"";

  json += "},\"printer\":{";
  json += "\"connected\":" + String(_printer.isConnected() ? "true" : "false");
  json += ",\"ready\":" + String(_printer.isReady() ? "true" : "false");
  json += ",\"manufacturer\":" + jsonStr(_printer.getManufacturer());
  json += ",\"product\":" + jsonStr(_printer.getProduct());
  json += ",\"status\":" + jsonStr(_printer.getStatusText());
  json += ",\"stalledMs\":" + String(_printer.getStalledMs());
  json += ",\"state\":" + String((int)_printer.getState());

  json += "},\"server\":{";
  json += "\"listening\":" + String(_printSvr.isListening() ? "true" : "false");

  json += "},\"job\":{";
  json += "\"active\":" + String(job.active ? "true" : "false");
  json += ",\"bytesReceived\":" + String(job.bytesReceived);
  json += ",\"bytesSent\":" + String(job.bytesSent);
  json += ",\"client\":" + jsonStr(String(job.clientIP));

  json += "},\"stats\":{";
  json += "\"totalJobs\":" + String(_printSvr.getTotalJobs());
  json += ",\"incompleteJobs\":" + String(_printSvr.getIncompleteJobs());
  json += ",\"totalBytes\":" + String(_printSvr.getTotalBytes());
  json += ",\"uptime\":" + String(millis() / 1000);
  json += ",\"freeHeap\":" + String(ESP.getFreeHeap());
  json += ",\"freePsram\":" + String(ESP.getFreePsram());
  json += "}}";

  _server.send(200, "application/json", json);
}

// Refuses requests that a web page from another site could have sent.
// Browsers add a custom header to a cross-site request only after a CORS
// preflight, which this server never approves, and a DNS-rebinding page
// still sends its own host name. Sends the error response itself.
bool WebUI::_checkRequest() {
  if (_server.header("X-PrintServer") != "1") {
    _server.send(403, "application/json", "{\"error\":\"Request blocked: X-PrintServer header missing\"}");
    return false;
  }
  String host = _server.header("Host");
  int colon = host.indexOf(':');
  if (colon >= 0) host.remove(colon);
  if (host.endsWith(".")) host.remove(host.length() - 1);
  host.toLowerCase();
  bool known = host == MDNS_HOSTNAME || host == MDNS_HOSTNAME ".local" ||
               (_wifi.isConnected() && host == WiFi.localIP().toString()) ||
               (_wifi.getMode() == WSTATE_AP_SETUP && host == WiFi.softAPIP().toString());
  if (!known) {
    _server.send(403, "application/json",
                 "{\"error\":\"Open this page by IP address or as " MDNS_HOSTNAME ".local\"}");
    return false;
  }
  return true;
}

// Wi-Fi changes only come from the setup network, which needs AP_PASSWORD.
bool WebUI::_checkSetupAP() {
  if (_wifi.getMode() == WSTATE_AP_SETUP && _server.client().localIP() == WiFi.softAPIP()) {
    return true;
  }
  _server.send(403, "application/json",
               "{\"error\":\"Wi-Fi can only be changed from the " AP_SSID " network\"}");
  return false;
}

void WebUI::_handleWifiScan() {
  if (!_checkRequest() || !_checkSetupAP()) return;
  _server.send(200, "application/json", _wifi.scanNetworks());
}

void WebUI::_handleWifiConnect() {
  if (!_checkRequest() || !_checkSetupAP()) return;
  String ssid = _server.arg("ssid");
  String pass = _server.arg("password");

  if (ssid.length() == 0) {
    _server.send(400, "application/json", "{\"error\":\"SSID is required\"}");
    return;
  }

  bool ok = _wifi.setCredentials(ssid, pass);
  String json = "{\"success\":" + String(ok ? "true" : "false");
  json += ",\"ip\":" + jsonStr(_wifi.getIP()) + "}";
  _server.send(200, "application/json", json);
}

void WebUI::_handleRestart() {
  if (!_checkRequest()) return;
  _server.send(200, "application/json", "{\"message\":\"Restarting\"}");
  delay(500);
  ESP.restart();
}

void WebUI::_handleNotFound() {
  _server.send(404, "text/plain", "Not Found");
}
