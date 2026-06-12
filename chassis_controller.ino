/*
 * ================================================================
 *  EOD ROBOT — CHASSIS CONTROLLER  (FINAL)
 *  Board   : Arduino Uno
 *  Upload  : Independently — separate from arm/glove system
 *
 *  WHAT IT DOES:
 *    Receives Bluetooth commands from phone app →
 *    drives 4 independent DC motors via 2x L298N H-bridge boards
 *
 *  APP: "Bluetooth RC Controller" (Android — free on Play Store)
 *    Sends: F B L R I G J H (movement) + S/q (stop)
 *    Continuous: re-sends while joystick is held → motors keep running
 *    Release:    sends 'S' → motors stop
 *
 * ----------------------------------------------------------------
 *  WIRING
 * ----------------------------------------------------------------
 *  HC-05 BLUETOOTH MODULE
 *    HC-05 VCC ──── Uno 5V
 *    HC-05 GND ──── Uno GND
 *    HC-05 TXD ──── Uno pin 10  (SoftwareSerial RX)
 *    HC-05 RXD ──── [1kΩ resistor] ──── Uno pin 11 (TX)
 *      (The 1kΩ protects HC-05 RX from 5V Uno TX output)
 *
 *  L298N BOARD A — LEFT SIDE
 *    IN1 ──── Uno pin 2    (Front-Left  forward)
 *    IN2 ──── Uno pin 3    (Front-Left  backward)
 *    IN3 ──── Uno pin 4    (Rear-Left   forward)
 *    IN4 ──── Uno pin 5    (Rear-Left   backward)
 *    ENA ──── JUMPER TO 5V (keep the jumper — full speed)
 *    ENB ──── JUMPER TO 5V (keep the jumper — full speed)
 *    12V ──── Battery positive (7–12V)
 *    GND ──── Battery negative AND Uno GND   ← share GND!
 *
 *  L298N BOARD B — RIGHT SIDE
 *    IN1 ──── Uno pin 6    (Front-Right forward)
 *    IN2 ──── Uno pin 7    (Front-Right backward)
 *    IN3 ──── Uno pin 8    (Rear-Right  forward)
 *    IN4 ──── Uno pin 9    (Rear-Right  backward)
 *    ENA ──── JUMPER TO 5V
 *    ENB ──── JUMPER TO 5V
 *    12V ──── Battery positive (same as Board A)
 *    GND ──── Battery negative AND Uno GND
 *
 *  MOTOR CONNECTIONS
 *    L298N-A OUT1/OUT2 ──── Front-Left  motor
 *    L298N-A OUT3/OUT4 ──── Rear-Left   motor
 *    L298N-B OUT1/OUT2 ──── Front-Right motor
 *    L298N-B OUT3/OUT4 ──── Rear-Right  motor
 *
 *  ⚠️  If any wheel spins BACKWARDS: swap its 2 motor wires
 *      on the L298N output terminals (no code change needed)
 *
 * ----------------------------------------------------------------
 *  MOVEMENT TABLE
 * ----------------------------------------------------------------
 *    CMD  FL      RL      FR      RR      Result
 *    F    FWD     FWD     FWD     FWD     Drive forward
 *    B    BWD     BWD     BWD     BWD     Drive backward
 *    L    BWD     BWD     FWD     FWD     Pivot left on spot
 *    R    FWD     FWD     BWD     BWD     Pivot right on spot
 *    I    FWD     STOP    STOP    FWD     Diagonal fwd-right
 *    G    STOP    FWD     FWD     STOP    Diagonal fwd-left
 *    J    STOP    BWD     BWD     STOP    Diagonal bwd-right
 *    H    BWD     STOP    STOP    BWD     Diagonal bwd-left
 *    S/q  STOP    STOP    STOP    STOP    Full stop
 *
 * ----------------------------------------------------------------
 *  HC-05 PAIRING (one-time setup)
 * ----------------------------------------------------------------
 *  1. Power on Uno with HC-05 connected
 *  2. Phone → Settings → Bluetooth → scan → pair "HC-05"
 *  3. PIN: 1234 (or 0000 on some modules)
 *  4. Open "Bluetooth RC Controller" app → connect to HC-05
 *  5. Use the joystick — hold for continuous movement
 *
 * ----------------------------------------------------------------
 *  UPLOAD NOTE
 * ----------------------------------------------------------------
 *  DISCONNECT HC-05 TX and RX wires before uploading!
 *  They share pins 0/1 (hardware serial) via SoftwareSerial on
 *  pins 10/11, but the bootloader uses the USB serial — if HC-05
 *  is connected and powered, it can interfere with upload.
 *  Reconnect after "Done uploading" appears.
 * ================================================================
 */

#include <SoftwareSerial.h>

// ── HC-05 on SoftwareSerial pins 10 (RX) and 11 (TX) ─────────
SoftwareSerial btSerial(10, 11);
#define BT_BAUD  9600

// ── L298N Board A — LEFT SIDE motor pins ──────────────────────
#define FL_FWD   2    // Front-Left  forward
#define FL_BWD   3    // Front-Left  backward
#define RL_FWD   4    // Rear-Left   forward
#define RL_BWD   5    // Rear-Left   backward

// ── L298N Board B — RIGHT SIDE motor pins ─────────────────────
#define FR_FWD   6    // Front-Right forward
#define FR_BWD   7    // Front-Right backward
#define RR_FWD   8    // Rear-Right  forward
#define RR_BWD   9    // Rear-Right  backward

// ── All pins for easy loop-based initialisation ───────────────
const uint8_t ALL_PINS[] = {
  FL_FWD, FL_BWD, RL_FWD, RL_BWD,
  FR_FWD, FR_BWD, RR_FWD, RR_BWD
};
#define PIN_COUNT  8

// ── Watchdog: stop motors if no command received for this long ─
// The app resends while joystick is held. If comms drop, we stop.
#define WATCHDOG_MS  300UL

char          activeCmd     = 'S';
unsigned long lastCmdTime   = 0;
bool          motorsRunning = false;

// ==============================================================
void setup() {
  for (uint8_t i = 0; i < PIN_COUNT; i++) {
    pinMode(ALL_PINS[i], OUTPUT);
    digitalWrite(ALL_PINS[i], LOW);
  }

  Serial.begin(9600);
  btSerial.begin(BT_BAUD);

  Serial.println(F("EOD Chassis Controller ready."));
  Serial.println(F("Connect HC-05, open Bluetooth RC Controller app."));
  Serial.println(F("Commands: F=Fwd B=Bwd L=Left R=Right I/G/J/H=Diagonal S=Stop"));
}

// ==============================================================
void loop() {
  // ── Read Bluetooth command ──────────────────────────────────
  if (btSerial.available()) {
    char cmd = (char)btSerial.read();

    // Ignore speed bytes '0'–'9' that the app sends
    if (cmd >= '0' && cmd <= '9') return;

    // Normalise to uppercase for consistent switching
    if (cmd >= 'a' && cmd <= 'z') cmd = cmd - 'a' + 'A';

    // Execute the command
    executeCommand(cmd);
    lastCmdTime = millis();
  }

  // ── Watchdog: stop if no command within WATCHDOG_MS ────────
  // This handles joystick release (app sends 'S', but just in case)
  if (motorsRunning && (millis() - lastCmdTime > WATCHDOG_MS)) {
    stopAll();
    Serial.println(F("Watchdog: comms timeout — stopped"));
  }
}

// ==============================================================
//  executeCommand — dispatch to movement functions
// ==============================================================
void executeCommand(char cmd) {
  // Print only when command changes (avoids flooding Serial Monitor
  // while joystick is held, since app resends continuously)
  if (cmd != activeCmd) {
    Serial.print(F("CMD: "));
    Serial.println(cmd);
    activeCmd = cmd;
  }

  switch (cmd) {
    case 'F':  driveForward();       break;
    case 'B':  driveBackward();      break;
    case 'L':  pivotLeft();          break;
    case 'R':  pivotRight();         break;
    case 'I':  diagonalFwdRight();   break;
    case 'G':  diagonalFwdLeft();    break;
    case 'J':  diagonalBwdRight();   break;
    case 'H':  diagonalBwdLeft();    break;
    case 'S':
    case 'Q':
    default:   stopAll();            break;
  }
}

// ==============================================================
//  LOW-LEVEL MOTOR CONTROL
//  setMotor(fwd_pin, bwd_pin, direction)
//    direction:  1 = forward,  -1 = backward,  0 = stop (coast)
// ==============================================================
void setMotor(uint8_t fwdPin, uint8_t bwdPin, int8_t dir) {
  if (dir > 0) {
    digitalWrite(fwdPin, HIGH);
    digitalWrite(bwdPin, LOW);
  } else if (dir < 0) {
    digitalWrite(fwdPin, LOW);
    digitalWrite(bwdPin, HIGH);
  } else {
    digitalWrite(fwdPin, LOW);
    digitalWrite(bwdPin, LOW);
  }
}

// Shorthand helpers for each wheel
void FL(int8_t d) { setMotor(FL_FWD, FL_BWD, d); }
void RL(int8_t d) { setMotor(RL_FWD, RL_BWD, d); }
void FR(int8_t d) { setMotor(FR_FWD, FR_BWD, d); }
void RR(int8_t d) { setMotor(RR_FWD, RR_BWD, d); }

// ==============================================================
//  MOVEMENT COMMANDS
// ==============================================================

void stopAll() {
  FL(0); RL(0); FR(0); RR(0);
  motorsRunning = false;
}

void driveForward() {
  FL(1); RL(1); FR(1); RR(1);
  motorsRunning = true;
}

void driveBackward() {
  FL(-1); RL(-1); FR(-1); RR(-1);
  motorsRunning = true;
}

void pivotLeft() {
  // Left wheels backward, right wheels forward → rotates left in place
  FL(-1); RL(-1);
  FR(1);  RR(1);
  motorsRunning = true;
}

void pivotRight() {
  // Left wheels forward, right wheels backward → rotates right in place
  FL(1); RL(1);
  FR(-1); RR(-1);
  motorsRunning = true;
}

void diagonalFwdRight() {
  // Front-Left and Rear-Right forward; others stopped
  FL(1);  RR(1);
  RL(0);  FR(0);
  motorsRunning = true;
}

void diagonalFwdLeft() {
  // Front-Right and Rear-Left forward; others stopped
  FR(1);  RL(1);
  FL(0);  RR(0);
  motorsRunning = true;
}

void diagonalBwdRight() {
  // Front-Right and Rear-Left backward; others stopped
  FR(-1); RL(-1);
  FL(0);  RR(0);
  motorsRunning = true;
}

void diagonalBwdLeft() {
  // Front-Left and Rear-Right backward; others stopped
  FL(-1); RR(-1);
  FR(0);  RL(0);
  motorsRunning = true;
}
