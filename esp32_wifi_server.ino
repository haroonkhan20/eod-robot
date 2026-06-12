/*
 * ================================================================
 *  EOD ROBOT — ESP32 WiFi GRIPPER SERVER  (FINAL)
 *  Board   : ESP32 Dev Module
 *  Upload  : SECOND — after glove, before arm
 *
 *  WHAT IT DOES:
 *    Hosts a WiFi web page. Any key pressed on the page
 *    (or button tap on mobile) sends a gripper toggle command
 *    to Arduino Mega via hardware UART2.
 *
 * ----------------------------------------------------------------
 *  REQUIRED BOARD PACKAGE
 * ----------------------------------------------------------------
 *  File → Preferences → Additional Boards Manager URLs, add:
 *  https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
 *
 *  Tools → Board → Boards Manager → search "esp32" →
 *  install "esp32 by Espressif Systems"
 *
 *  Then: Tools → Board → ESP32 Arduino → ESP32 Dev Module
 *
 * ----------------------------------------------------------------
 *  WIRING (ESP32 → Mega)
 * ----------------------------------------------------------------
 *  ESP32 GPIO17 (TX2) ──────────────────── Mega RX2 (pin 17)
 *  Mega  TX2  (pin 16) ──[10kΩ]──┬──────── ESP32 GPIO16 (RX2)
 *                                 └[20kΩ]── GND
 *  ESP32 GND           ──── Mega GND   ← share GND always
 *
 * ----------------------------------------------------------------
 *  HOW TO USE
 * ----------------------------------------------------------------
 *  1. Change WIFI_SSID and WIFI_PASS to your network below
 *  2. Upload to ESP32
 *  3. Open Serial Monitor at 115200 baud
 *  4. Note the IP address printed (e.g. 192.168.1.105)
 *  5. Open that IP in any browser on the same WiFi
 *  6. Press ANY KEY → gripper toggles
 *     Tap TOGGLE button on mobile → gripper toggles
 *
 *  No WiFi router? Connect phone directly to ESP32 hotspot:
 *    Network: EOD_ROBOT   Password: eodrobot123
 *    Then open: http://192.168.4.1
 * ================================================================
 */

#include <WiFi.h>
#include <WebServer.h>

// ── CONFIGURATION — edit these ────────────────────────────────
const char* WIFI_SSID  = "YOUR_WIFI_NAME";      // <-- change this
const char* WIFI_PASS  = "YOUR_WIFI_PASSWORD";  // <-- change this

const char* AP_SSID    = "EOD_ROBOT";
const char* AP_PASS    = "eodrobot123";

// ── UART2 pins to Mega ────────────────────────────────────────
#define UART2_TX  17     // ESP32 TX2 → Mega RX2
#define UART2_RX  16     // ESP32 RX2 ← Mega TX2 (via voltage divider)
#define UART2_BAUD 115200

// ── Web server ────────────────────────────────────────────────
WebServer server(80);

bool gripperClosed = false;

// ==============================================================
//  HTML PAGE  — stored as a regular String (no PROGMEM on ESP32)
// ==============================================================
// NOTE: On ESP32, PROGMEM is not needed. String literals go in
// flash automatically by the compiler. Using PROGMEM here would
// cause a compile error on ESP32 toolchain.
const char* HTML_PAGE = R"rawhtml(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>EOD Robot — Gripper</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: 'Segoe UI', Arial, sans-serif;
    background: #0d1117;
    color: #e6edf3;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    min-height: 100vh;
    gap: 28px;
    padding: 20px;
  }
  h1 { font-size: 22px; font-weight: 700; color: #58a6ff; letter-spacing: 1px; }
  .subtitle { font-size: 13px; color: #8b949e; text-align: center; }
  .status-box {
    background: #161b22;
    border: 1px solid #30363d;
    border-radius: 14px;
    padding: 24px 48px;
    text-align: center;
    min-width: 220px;
  }
  .status-label { font-size: 11px; color: #8b949e; letter-spacing: 2px; margin-bottom: 8px; }
  .status-value { font-size: 30px; font-weight: 800; letter-spacing: 3px; }
  .open   { color: #3fb950; }
  .closed { color: #f85149; }
  .btn {
    padding: 18px 56px;
    font-size: 17px;
    font-weight: 700;
    background: #1f6feb;
    color: white;
    border: none;
    border-radius: 10px;
    cursor: pointer;
    letter-spacing: 1px;
    transition: background 0.15s, transform 0.1s;
    -webkit-tap-highlight-color: transparent;
    user-select: none;
  }
  .btn:hover  { background: #388bfd; }
  .btn:active { background: #1158c7; transform: scale(0.97); }
  .hint { font-size: 12px; color: #6e7681; text-align: center; line-height: 1.8; }
  kbd {
    background: #21262d;
    border: 1px solid #30363d;
    border-radius: 4px;
    padding: 1px 7px;
    font-size: 12px;
  }
  .toast {
    position: fixed;
    bottom: 30px;
    left: 50%;
    transform: translateX(-50%);
    background: #238636;
    color: white;
    padding: 10px 24px;
    border-radius: 8px;
    font-size: 14px;
    font-weight: 500;
    opacity: 0;
    pointer-events: none;
    transition: opacity 0.25s;
  }
  .toast.show { opacity: 1; }
</style>
</head>
<body>
<h1>&#128163; EOD Robot</h1>
<p class="subtitle">Gripper Control Panel</p>

<div class="status-box">
  <div class="status-label">GRIPPER STATUS</div>
  <div class="status-value open" id="statusVal">OPEN</div>
</div>

<button class="btn" onclick="toggle()">TOGGLE GRIPPER</button>

<p class="hint">
  Press <kbd>any key</kbd> on keyboard<br>
  or tap the button on mobile
</p>

<div class="toast" id="toast">Command sent</div>

<script>
  var closed = false;

  function toggle() {
    fetch('/gripper', {method:'POST'})
      .then(function(r){ return r.json(); })
      .then(function(d){
        closed = d.closed;
        var el = document.getElementById('statusVal');
        el.textContent  = closed ? 'CLOSED' : 'OPEN';
        el.className    = 'status-value ' + (closed ? 'closed' : 'open');
        showToast(closed ? 'Gripper CLOSED' : 'Gripper OPEN');
      })
      .catch(function(){ showToast('Error — check connection'); });
  }

  function showToast(msg) {
    var t = document.getElementById('toast');
    t.textContent = msg;
    t.classList.add('show');
    setTimeout(function(){ t.classList.remove('show'); }, 1400);
  }

  document.addEventListener('keydown', function(e) {
    if (['Control','Alt','Shift','Meta','Tab','Escape','F1','F2','F3',
         'F4','F5','F6','F7','F8','F9','F10','F11','F12'].indexOf(e.key) !== -1) return;
    e.preventDefault();
    toggle();
  });
</script>
</body>
</html>
)rawhtml";

// ==============================================================
//  HTTP ROUTE HANDLERS
// ==============================================================

void handleRoot() {
  server.send(200, "text/html", HTML_PAGE);
}

void handleGripper() {
  gripperClosed = !gripperClosed;

  // Send single char command to Mega
  Serial2.write('G');

  // Respond with JSON so the browser can update the UI
  String json = String("{\"closed\":") + (gripperClosed ? "true" : "false") + "}";
  server.send(200, "application/json", json);

  Serial.print("Gripper → ");
  Serial.println(gripperClosed ? "CLOSED" : "OPEN");
}

void handleNotFound() {
  server.send(404, "text/plain", "404 Not found");
}

// ==============================================================
//  SETUP
// ==============================================================
void setup() {
  Serial.begin(115200);

  // Initialise UART2 to Mega
  Serial2.begin(UART2_BAUD, SERIAL_8N1, UART2_RX, UART2_TX);

  Serial.println("\n=========================================");
  Serial.println("  EOD Robot — ESP32 WiFi Gripper Server");
  Serial.println("=========================================");

  // Station mode: connect to your router
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print("Connecting to WiFi: ");
  Serial.print(WIFI_SSID);

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 20) {
    delay(500);
    Serial.print(".");
    tries++;
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Connected! Open in browser: http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi connection failed. Using AP mode only.");
  }

  // Access Point mode: always active as fallback
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("Hotspot active: connect to '");
  Serial.print(AP_SSID);
  Serial.print("' / '");
  Serial.print(AP_PASS);
  Serial.print("' then open: http://");
  Serial.println(WiFi.softAPIP());

  // Register routes
  server.on("/",        HTTP_GET,  handleRoot);
  server.on("/gripper", HTTP_POST, handleGripper);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.println("Web server running. Press any key in browser to toggle gripper.");
}

// ==============================================================
//  LOOP
// ==============================================================
void loop() {
  server.handleClient();
  // Yield prevents watchdog resets on ESP32 during handleClient
  yield();
}
