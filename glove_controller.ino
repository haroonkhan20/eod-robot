/*
 * ================================================================
 *  EOD ROBOT — GLOVE CONTROLLER  (FINAL)
 *  Board   : Arduino Nano (or Uno)
 *  Upload  : FIRST — before arm_controller or esp32
 *
 *  WHAT IT DOES:
 *    Reads 5 flex sensors (one per finger) → maps to servo angles
 *    → sends a 7-byte framed packet to Arduino Mega every 20ms
 *
 * ----------------------------------------------------------------
 *  WIRING
 * ----------------------------------------------------------------
 *  Each flex sensor needs a voltage divider to convert resistance
 *  change into a voltage the ADC can read:
 *
 *    5V ──[Flex Sensor (~10kΩ–50kΩ)]──┬──[10kΩ fixed resistor]── GND
 *                                      └── Analog Pin (A0–A4)
 *
 *  Flex Sensor    Analog Pin    DOF controlled
 *  ─────────────────────────────────────────────
 *  Thumb          A0            Base rotation    (Servo CH0)
 *  Index          A1            Shoulder         (Servo CH1)
 *  Middle         A2            Elbow            (Servo CH2)
 *  Ring           A3            Wrist Pitch      (Servo CH3)
 *  Pinky          A4            Wrist Roll       (Servo CH4)
 *
 *  Nano → Mega serial link:
 *    Nano TX (pin 1) ──── Mega RX1 (pin 19)
 *    Nano RX (pin 0) ──── Mega TX1 (pin 18)
 *    Nano GND        ──── Mega GND   ← MUST share GND
 *
 * ----------------------------------------------------------------
 *  PACKET FORMAT  (7 bytes total)
 * ----------------------------------------------------------------
 *    Byte 0 : 0xFF  (start marker)
 *    Byte 1 : Servo0 angle  (0–180°, clamped to 1–253)
 *    Byte 2 : Servo1 angle
 *    Byte 3 : Servo2 angle
 *    Byte 4 : Servo3 angle
 *    Byte 5 : Servo4 angle
 *    Byte 6 : 0xFE  (end marker)
 *
 * ----------------------------------------------------------------
 *  CALIBRATION  (do this before first use)
 * ----------------------------------------------------------------
 *  Step 1: Set CALIBRATION_MODE 1 below and upload
 *  Step 2: Open Serial Monitor at 57600 baud
 *  Step 3: Hold hand FLAT — note the 5 values printed
 *          Paste into RAW_FLAT[] below
 *  Step 4: Fully CURL each finger one at a time — note bent values
 *          Paste into RAW_BENT[] below
 *  Step 5: Set CALIBRATION_MODE 0 and upload again
 * ================================================================
 */

// ── Set to 1 to print raw ADC values, 0 for normal operation ──
#define CALIBRATION_MODE  0

// ── Baud rate for serial link to Mega ─────────────────────────
#define SERIAL_BAUD       57600

// ── Packet framing constants ───────────────────────────────────
#define PKT_START         0xFF
#define PKT_END           0xFE
#define PKT_NUM_SERVOS    5

// ── Analog input pins for 5 flex sensors ──────────────────────
const uint8_t FLEX_PIN[PKT_NUM_SERVOS] = { A0, A1, A2, A3, A4 };

// ── CALIBRATION VALUES ─────────────────────────────────────────
// Replace these with YOUR sensor readings from calibration mode
// RAW_FLAT = ADC value when finger is fully straight
// RAW_BENT = ADC value when finger is fully curled (~90 deg)
const int RAW_FLAT[PKT_NUM_SERVOS] = { 750, 760, 755, 748, 758 };
const int RAW_BENT[PKT_NUM_SERVOS] = { 500, 510, 505, 498, 508 };

// ── Servo angle output range per finger ───────────────────────
// Straight finger → ANGLE_MIN, Bent finger → ANGLE_MAX
const uint8_t ANGLE_MIN[PKT_NUM_SERVOS] = {   0,   0,   0,  30,   0 };
const uint8_t ANGLE_MAX[PKT_NUM_SERVOS] = { 180, 160, 160, 150, 120 };

// ── Dead-zone: ignore changes smaller than this many degrees ───
// Eliminates servo jitter from hand tremor
#define DEADZONE_DEG      3

// ── EMA smoothing factor (0.0–1.0) ────────────────────────────
// Lower = smoother response, higher = faster/more responsive
#define ALPHA             0.25f

// ── Packet send interval (milliseconds) ───────────────────────
#define SEND_INTERVAL_MS  20     // 50 packets per second

// ── Runtime state ─────────────────────────────────────────────
float         smoothed[PKT_NUM_SERVOS] = { 90, 90, 90, 90, 90 };
uint8_t       lastSent[PKT_NUM_SERVOS] = { 90, 90, 90, 90, 90 };
unsigned long lastSendTime             = 0;

// ==============================================================
void setup() {
  Serial.begin(SERIAL_BAUD);

#if CALIBRATION_MODE
  // In calibration mode, print a header so output is readable
  Serial.println(F("=== CALIBRATION MODE ==="));
  Serial.println(F("Hold hand FLAT, note values. Then curl each finger."));
  Serial.println(F("A0(Thumb) | A1(Index) | A2(Middle) | A3(Ring) | A4(Pinky)"));
  Serial.println(F("-----------------------------------------------------------"));
#endif
}

// ==============================================================
void loop() {

#if CALIBRATION_MODE
  // Print raw ADC readings every 200ms so you can read them
  if (millis() - lastSendTime >= 200) {
    lastSendTime = millis();
    for (uint8_t i = 0; i < PKT_NUM_SERVOS; i++) {
      Serial.print(analogRead(FLEX_PIN[i]));
      if (i < PKT_NUM_SERVOS - 1) Serial.print(F("\t|\t"));
    }
    Serial.println();
  }
  return; // Do nothing else in calibration mode
#endif

  // ── Normal operation ────────────────────────────────────────
  // Read, map, and smooth all 5 sensors
  for (uint8_t i = 0; i < PKT_NUM_SERVOS; i++) {
    int raw    = analogRead(FLEX_PIN[i]);
    int mapped = map(raw, RAW_FLAT[i], RAW_BENT[i], ANGLE_MIN[i], ANGLE_MAX[i]);
    mapped     = constrain(mapped, (int)ANGLE_MIN[i], (int)ANGLE_MAX[i]);
    smoothed[i] = ALPHA * (float)mapped + (1.0f - ALPHA) * smoothed[i];
  }

  // Send packet at fixed rate, only if values changed
  if (millis() - lastSendTime >= SEND_INTERVAL_MS) {
    lastSendTime = millis();

    uint8_t angles[PKT_NUM_SERVOS];
    bool    changed = false;

    for (uint8_t i = 0; i < PKT_NUM_SERVOS; i++) {
      // Cast smoothed float to integer angle
      angles[i] = (uint8_t)constrain((int)smoothed[i], 0, 180);

      // Check if change exceeds dead-zone threshold
      int delta = (int)angles[i] - (int)lastSent[i];
      if (delta < 0) delta = -delta;   // abs without <math.h>
      if (delta >= DEADZONE_DEG) changed = true;
    }

    if (changed) {
      sendPacket(angles);
      for (uint8_t i = 0; i < PKT_NUM_SERVOS; i++) {
        lastSent[i] = angles[i];
      }
    }
  }
}

// ==============================================================
//  sendPacket — transmits 7-byte framed packet to Mega
// ==============================================================
void sendPacket(uint8_t angles[]) {
  // Clamp all values away from 0xFF and 0xFE (framing bytes)
  // to prevent false start/end detection in the Mega parser
  Serial.write((uint8_t)PKT_START);
  for (uint8_t i = 0; i < PKT_NUM_SERVOS; i++) {
    uint8_t safe = constrain(angles[i], (uint8_t)1, (uint8_t)253);
    Serial.write(safe);
  }
  Serial.write((uint8_t)PKT_END);
}
