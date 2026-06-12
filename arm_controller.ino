/*
 * ================================================================
 *  EOD ROBOT — ARM CONTROLLER  (FINAL)
 *  Board   : Arduino Mega 2560
 *  Upload  : LAST — after glove and ESP32 are already uploaded
 *
 *  WHAT IT DOES:
 *    • Receives 5 servo angles from Glove Nano → Serial1 (RX1)
 *    • Drives 6x MG996R via PCA9685 I2C servo board
 *    • Receives gripper toggle from ESP32 → Serial2 (RX2)
 *    • Smooth motion: steps toward target angle each 15ms cycle
 *
 * ----------------------------------------------------------------
 *  REQUIRED LIBRARY
 * ----------------------------------------------------------------
 *  Arduino IDE → Sketch → Include Library → Manage Libraries
 *  Search: "Adafruit PWM Servo Driver"  → Install
 *  (Also installs Adafruit BusIO as dependency — accept it)
 *
 * ----------------------------------------------------------------
 *  WIRING
 * ----------------------------------------------------------------
 *  GLOVE NANO → MEGA
 *    Nano TX (pin 1) ──── Mega RX1 (pin 19)
 *    Nano RX (pin 0) ──── Mega TX1 (pin 18)
 *    Nano GND        ──── Mega GND
 *
 *  ESP32 → MEGA  (VOLTAGE DIVIDER REQUIRED on Mega→ESP32 line)
 *    ESP32 GPIO17 TX2 ──────────────── Mega RX2 (pin 17)
 *    Mega  TX2 (pin16) ──[10kΩ]──┬─── ESP32 GPIO16 RX2
 *                                 └──[20kΩ]── GND
 *    ESP32 GND        ──── Mega GND
 *
 *    Why? Mega TX outputs 5V. ESP32 RX only tolerates 3.3V.
 *    The 10k+20k divider reduces 5V → 3.3V safely.
 *    ESP32 TX (3.3V) → Mega RX is fine without a divider.
 *
 *  PCA9685 → MEGA
 *    PCA9685 SDA ──── Mega pin 20 (SDA)
 *    PCA9685 SCL ──── Mega pin 21 (SCL)
 *    PCA9685 VCC ──── Mega 5V
 *    PCA9685 GND ──── Mega GND
 *    PCA9685 V+  ──── External 6V supply (+)  ← SERVO POWER
 *    External 6V GND ────────────────────────── Mega GND
 *
 *  PCA9685 SERVO CHANNEL MAP
 *    CH 0 ── Base Rotation   (MG996R)
 *    CH 1 ── Shoulder        (MG996R)
 *    CH 2 ── Elbow           (MG996R)
 *    CH 3 ── Wrist Pitch     (MG996R)
 *    CH 4 ── Wrist Roll      (MG996R)
 *    CH 5 ── Gripper         (MG996R)
 *
 * ----------------------------------------------------------------
 *  POWER WARNING
 * ----------------------------------------------------------------
 *  6x MG996R can draw up to 15A combined at stall.
 *  Use a DEDICATED 6V / 10A power supply for PCA9685 V+.
 *  NEVER power servos from the Mega 5V pin — it will brown out.
 *  Share GND between power supply, PCA9685, and Mega.
 *
 * ----------------------------------------------------------------
 *  SERIAL COMMANDS FROM ESP32
 * ----------------------------------------------------------------
 *    'G' or 'g' = toggle gripper
 *    'O' or 'o' = force open
 *    'C' or 'c' = force close
 *    any other  = toggle (matches "any key" requirement)
 * ================================================================
 */

#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// ── PCA9685 I2C address (0x40 = default, all addr pins LOW) ───
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);

// ── PWM frequency and MG996R pulse range ──────────────────────
#define PWM_FREQ_HZ      50       // 50Hz standard for servo PWM
#define MG996R_MIN_US    500      // 500µs  = 0 degrees
#define MG996R_MAX_US    2400     // 2400µs = 180 degrees

// ── Servo channel assignments ──────────────────────────────────
#define CH_BASE          0
#define CH_SHOULDER      1
#define CH_ELBOW         2
#define CH_WRIST_PITCH   3
#define CH_WRIST_ROLL    4
#define CH_GRIPPER       5
#define NUM_SERVOS       6

// ── Gripper angle constants ────────────────────────────────────
#define GRIPPER_OPEN_DEG    30
#define GRIPPER_CLOSED_DEG  120

// ── Per-servo safety travel limits ────────────────────────────
// Prevents mechanical damage — adjust to your arm's physical limits
// Index:          CH0  CH1  CH2  CH3  CH4  CH5(gripper)
const uint8_t LIM_MIN[NUM_SERVOS] = {  0,  20,  10,  30,   0,  GRIPPER_OPEN_DEG   };
const uint8_t LIM_MAX[NUM_SERVOS] = {180, 160, 160, 150, 120,  GRIPPER_CLOSED_DEG };

// ── Home / neutral position ────────────────────────────────────
const float HOME_ANGLE[NUM_SERVOS] = {
  90.0f, 90.0f, 90.0f, 90.0f, 90.0f, (float)GRIPPER_OPEN_DEG
};

// ── Smooth motion state ────────────────────────────────────────
float currentAngle[NUM_SERVOS];   // where servos are NOW
float targetAngle[NUM_SERVOS];    // where servos are heading

// Max degrees per update cycle — lower = smoother, higher = faster
#define SMOOTH_STEP_DEG  3.0f

// ── Gripper state ──────────────────────────────────────────────
bool gripperClosed = false;

// ── Serial baud rates ──────────────────────────────────────────
#define GLOVE_BAUD   57600    // Serial1 ← Glove Nano
#define ESP32_BAUD   115200   // Serial2 ← ESP32

// ── Packet parser ──────────────────────────────────────────────
#define PKT_START     0xFF
#define PKT_END       0xFE
#define PKT_LEN       5

typedef enum { WAIT_START, READ_DATA, WAIT_END } ParseState;
ParseState  parseState = WAIT_START;
uint8_t     pktBuf[PKT_LEN];
uint8_t     pktIdx = 0;

// ── Servo update timer ─────────────────────────────────────────
#define UPDATE_MS        15
unsigned long lastUpdate = 0;

// ==============================================================
void setup() {
  Serial.begin(115200);          // USB debug — open Serial Monitor here
  Serial1.begin(GLOVE_BAUD);    // RX1/TX1 ← Glove Nano
  Serial2.begin(ESP32_BAUD);    // RX2/TX2 ← ESP32

  Wire.begin();
  pca.begin();
  // Crystal frequency calibration — typical range 25–27 MHz
  // If servos move to wrong angles, adjust this value
  pca.setOscillatorFrequency(27000000);
  pca.setPWMFreq(PWM_FREQ_HZ);
  delay(100);

  // Initialise position arrays to home position
  for (uint8_t i = 0; i < NUM_SERVOS; i++) {
    currentAngle[i] = HOME_ANGLE[i];
    targetAngle[i]  = HOME_ANGLE[i];
  }

  // Move all servos to home
  Serial.println(F("EOD Arm Controller — moving to home position..."));
  moveAllToHome();
  Serial.println(F("Ready. Waiting for glove + gripper commands."));
  Serial.println(F("Open Serial Monitor at 115200 baud to see debug output."));
}

// ==============================================================
void loop() {
  parseGloveSerial();    // Read glove packets from Nano
  parseESP32Serial();    // Read gripper commands from ESP32

  // Smooth servo update at fixed interval
  if (millis() - lastUpdate >= UPDATE_MS) {
    lastUpdate = millis();
    updateServos();
  }
}

// ==============================================================
//  GLOVE SERIAL PARSER
//  State machine reads: [0xFF][S0][S1][S2][S3][S4][0xFE]
// ==============================================================
void parseGloveSerial() {
  while (Serial1.available() > 0) {
    uint8_t b = (uint8_t)Serial1.read();

    switch (parseState) {

      case WAIT_START:
        if (b == PKT_START) {
          pktIdx     = 0;
          parseState = READ_DATA;
        }
        break;

      case READ_DATA:
        pktBuf[pktIdx] = b;
        pktIdx++;
        if (pktIdx >= PKT_LEN) {
          parseState = WAIT_END;
        }
        break;

      case WAIT_END:
        if (b == PKT_END) {
          applyGloveAngles(pktBuf);    // Valid packet
        }
        // Reset regardless — discard corrupted packets silently
        parseState = WAIT_START;
        pktIdx     = 0;
        break;
    }
  }
}

// ==============================================================
//  Apply received glove angles to servo targets (CH0–CH4)
// ==============================================================
void applyGloveAngles(uint8_t data[]) {
  for (uint8_t i = 0; i < PKT_LEN; i++) {
    // Clamp to per-servo safety limits before applying
    uint8_t clamped = constrain(data[i], LIM_MIN[i], LIM_MAX[i]);
    targetAngle[i]  = (float)clamped;
  }
}

// ==============================================================
//  ESP32 SERIAL PARSER
//  Receives single ASCII chars: G/g = toggle, O/o = open, C/c = close
// ==============================================================
void parseESP32Serial() {
  while (Serial2.available() > 0) {
    char cmd = (char)Serial2.read();

    switch (cmd) {
      case 'O': case 'o':
        setGripper(false);
        break;
      case 'C': case 'c':
        setGripper(true);
        break;
      case 'G': case 'g':
      default:
        setGripper(!gripperClosed);   // toggle on any other key
        break;
    }

    Serial.print(F("Gripper → "));
    Serial.println(gripperClosed ? F("CLOSED") : F("OPEN"));
  }
}

// ==============================================================
//  Set gripper target
// ==============================================================
void setGripper(bool close) {
  gripperClosed            = close;
  targetAngle[CH_GRIPPER]  = close
                             ? (float)GRIPPER_CLOSED_DEG
                             : (float)GRIPPER_OPEN_DEG;
}

// ==============================================================
//  SMOOTH SERVO UPDATE — called every UPDATE_MS
//  Steps each servo toward its target by SMOOTH_STEP_DEG
// ==============================================================
void updateServos() {
  for (uint8_t ch = 0; ch < NUM_SERVOS; ch++) {
    float diff = targetAngle[ch] - currentAngle[ch];

    if (diff > -0.5f && diff < 0.5f) {
      currentAngle[ch] = targetAngle[ch];   // close enough — snap
    } else {
      // Step toward target, clamped to max step size
      float step = diff;
      if (step >  SMOOTH_STEP_DEG) step =  SMOOTH_STEP_DEG;
      if (step < -SMOOTH_STEP_DEG) step = -SMOOTH_STEP_DEG;
      currentAngle[ch] += step;
    }

    // Write final angle to PCA9685
    uint8_t  angle = (uint8_t)constrain((int)currentAngle[ch], 0, 180);
    uint16_t ticks = angleToPWMTicks(angle);
    pca.setPWM(ch, 0, ticks);
  }
}

// ==============================================================
//  Convert 0–180° to PCA9685 12-bit tick count
//  At 50Hz: period = 20000µs, 4096 ticks → 1 tick ≈ 4.88µs
// ==============================================================
uint16_t angleToPWMTicks(uint8_t angle) {
  long us    = map((long)angle, 0L, 180L,
                   (long)MG996R_MIN_US, (long)MG996R_MAX_US);
  uint16_t t = (uint16_t)((us * 4096UL) / 20000UL);
  return t;
}

// ==============================================================
//  Move all servos to home position at startup
// ==============================================================
void moveAllToHome() {
  for (uint8_t i = 0; i < NUM_SERVOS; i++) {
    uint8_t  angle = (uint8_t)constrain((int)HOME_ANGLE[i], 0, 180);
    uint16_t ticks = angleToPWMTicks(angle);
    pca.setPWM(i, 0, ticks);
    currentAngle[i] = HOME_ANGLE[i];
    targetAngle[i]  = HOME_ANGLE[i];
  }
  delay(800);   // Give servos time to reach home before taking commands
}
