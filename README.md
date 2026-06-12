# 💣 EOD Robot — 6-DOF Explosive Ordnance Disposal Mobile Robot

A 3D-printed remote-controlled EOD robot with:
- **6-DOF robotic arm** — controlled by a flex-sensor glove
- **Gripper** — toggled by any keyboard key via WiFi web page
- **4-wheel independent drive** — controlled via Bluetooth phone app

---

## 📁 Project Structure

```
eod-robot/
├── glove_controller/
│   └── glove_controller.ino     ← Arduino Nano  (upload 1st)
├── esp32_wifi_server/
│   └── esp32_wifi_server.ino    ← ESP32         (upload 2nd)
├── arm_controller/
│   └── arm_controller.ino       ← Arduino Mega  (upload 3rd)
├── chassis_controller/
│   └── chassis_controller.ino   ← Arduino Uno   (upload anytime)
└── README.md
```

---

## 🧠 System Overview

```
Phone (BT RC Controller app)
         │ Bluetooth
         ▼
  Arduino UNO  ──► 2× L298N ──► 4× DC motors (chassis)

Glove (Arduino Nano)
  5× flex sensors → Serial (57600) ──► Arduino MEGA
                                           │
  ESP32 (WiFi web server) ──Serial──────► │
  Browser: any key = gripper toggle        │
                                           ▼
                                     PCA9685 I2C
                                           │
                              ┌────────────┼────────────┐
                             CH0  CH1  CH2  CH3  CH4  CH5
                           Base Shldr Elbow WristP WristR Gripper
                              └──────── 6× MG996R ─────────┘
```

---

## 📦 Libraries to Install

Open Arduino IDE → **Sketch → Include Library → Manage Libraries**

| Library | Used in | Search term |
|---------|---------|-------------|
| `Adafruit PWM Servo Driver` | arm_controller | `Adafruit PWM Servo Driver` |
| `Adafruit BusIO` | arm_controller | auto-installed with above |
| `SoftwareSerial` | chassis_controller | built-in, no install needed |
| `Wire` | arm_controller | built-in, no install needed |

For **ESP32 board support** (if not already installed):
1. File → Preferences → Additional Boards Manager URLs, add:
   `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
2. Tools → Board → Boards Manager → search **esp32** → install **"esp32 by Espressif Systems"**

---

## 🔌 Full Wiring Reference

### Glove — Arduino Nano
```
Each flex sensor:
  5V ──[Flex Sensor]──┬──[10kΩ]── GND
                      └── Analog pin

  Thumb  → A0   (controls Base rotation,   CH0)
  Index  → A1   (controls Shoulder,        CH1)
  Middle → A2   (controls Elbow,           CH2)
  Ring   → A3   (controls Wrist Pitch,     CH3)
  Pinky  → A4   (controls Wrist Roll,      CH4)

  Nano TX (pin 1) ──── Mega RX1 (pin 19)
  Nano RX (pin 0) ──── Mega TX1 (pin 18)
  Nano GND        ──── Mega GND
```

### ESP32 → Arduino Mega
```
  ESP32 GPIO17 (TX2) ──────────────── Mega RX2 (pin 17)
  Mega  TX2  (pin16) ──[10kΩ]──┬──── ESP32 GPIO16 (RX2)
                                └[20kΩ]── GND
  ESP32 GND          ──── Mega GND
  (Voltage divider protects ESP32 3.3V RX from Mega 5V TX)
```

### PCA9685 → Arduino Mega
```
  PCA9685 SDA ──── Mega pin 20
  PCA9685 SCL ──── Mega pin 21
  PCA9685 VCC ──── Mega 5V
  PCA9685 GND ──── Mega GND
  PCA9685 V+  ──── 6V 10A external supply (+)
  Supply GND  ──── Mega GND   ← share GND!

  CH0 ── MG996R (Base)
  CH1 ── MG996R (Shoulder)
  CH2 ── MG996R (Elbow)
  CH3 ── MG996R (Wrist Pitch)
  CH4 ── MG996R (Wrist Roll)
  CH5 ── MG996R (Gripper)
```

### Chassis — Arduino Uno
```
  HC-05 VCC ──── 5V
  HC-05 GND ──── GND
  HC-05 TX  ──── Uno pin 10
  HC-05 RX  ──── [1kΩ] ──── Uno pin 11

  L298N-A (Left):
    IN1=pin2  IN2=pin3  IN3=pin4  IN4=pin5
    ENA=jumper to 5V   ENB=jumper to 5V
    12V=Battery+   GND=Battery- + Uno GND
    OUT1/2=Front-Left   OUT3/4=Rear-Left

  L298N-B (Right):
    IN1=pin6  IN2=pin7  IN3=pin8  IN4=pin9
    ENA=jumper to 5V   ENB=jumper to 5V
    12V=Battery+   GND=Battery- + Uno GND
    OUT1/2=Front-Right   OUT3/4=Rear-Right
```

---

## ⚡ Power Supply

| Component | Voltage | Current | Source |
|-----------|---------|---------|--------|
| 6× MG996R servos | 6V | 10A (supply) | Dedicated buck/supply → PCA9685 V+ |
| Arduino Mega | 7–12V | ~200mA | USB or barrel jack |
| Arduino Nano | 5V | ~50mA | USB or from Mega 5V |
| ESP32 | 3.3V | ~250mA | USB |
| DC motors | 7–12V | 2–5A | Battery → L298N 12V |
| Arduino Uno | 5V | ~150mA | USB or from L298N 5V reg |

> ⚠️ **Never power MG996R servos from Arduino 5V pin.**  
> Always use a dedicated external 6V supply into PCA9685 V+.  
> All GNDs must be connected together.

---

## 🚀 Upload Instructions

### Upload 1 — Glove Controller (Arduino Nano)
1. Tools → Board → **Arduino Nano**
2. Tools → Processor → **ATmega328P (Old Bootloader)** ← use this if upload fails
3. Tools → Port → select Nano's COM port
4. Upload `glove_controller/glove_controller.ino`
5. **Calibration (important):**
   - Set `#define CALIBRATION_MODE 1` and upload
   - Open Serial Monitor at **57600 baud**
   - Hold hand **FLAT** → note the 5 values
   - Fully **curl each finger** → note bent values
   - Paste into `RAW_FLAT[]` and `RAW_BENT[]` arrays
   - Set `#define CALIBRATION_MODE 0` and upload again

### Upload 2 — ESP32 WiFi Server (ESP32)
1. Edit `esp32_wifi_server.ino`:
   - Change `WIFI_SSID` to your WiFi network name
   - Change `WIFI_PASS` to your WiFi password
2. Tools → Board → **ESP32 Dev Module**
3. Tools → Port → select ESP32's COM port
4. Upload `esp32_wifi_server/esp32_wifi_server.ino`
5. Open Serial Monitor at **115200 baud** — note the IP address

### Upload 3 — Arm Controller (Arduino Mega) — LAST
1. Tools → Board → **Arduino Mega or Mega 2560**
2. Tools → Processor → **ATmega2560**
3. Tools → Port → select Mega's COM port
4. Upload `arm_controller/arm_controller.ino`
5. Open Serial Monitor at **115200 baud**
6. You should see:
   ```
   EOD Arm Controller — moving to home position...
   Ready. Waiting for glove + gripper commands.
   ```

### Upload 4 — Chassis Controller (Arduino Uno) — Separate
1. **Disconnect HC-05 TX/RX wires before uploading**
2. Tools → Board → **Arduino Uno**
3. Tools → Port → select Uno's COM port
4. Upload `chassis_controller/chassis_controller.ino`
5. Reconnect HC-05 after upload completes
6. Pair HC-05 on phone (PIN: 1234), open **Bluetooth RC Controller** app

---

## 🎮 Controls Reference

### Arm — Flex Sensor Glove
| Finger | Controls | Direction |
|--------|---------|-----------|
| Thumb | Base rotation | Straight=0°, Bent=180° |
| Index | Shoulder | Straight=0°, Bent=160° |
| Middle | Elbow | Straight=0°, Bent=160° |
| Ring | Wrist Pitch | Straight=30°, Bent=150° |
| Pinky | Wrist Roll | Straight=0°, Bent=120° |

### Gripper — Browser (any key)
Open the ESP32's IP address in a browser → press any key → gripper toggles

### Chassis — Bluetooth RC Controller App
| Joystick | Command | Action |
|----------|---------|--------|
| Forward | F | All wheels forward |
| Backward | B | All wheels backward |
| Left | L | Pivot left on spot |
| Right | R | Pivot right on spot |
| Fwd-Right diagonal | I | FL+RR forward |
| Fwd-Left diagonal | G | FR+RL forward |
| Release | S | Stop |

---

## 📦 Push to GitHub

```bash
# Navigate to your project folder
cd Desktop/eod-robot

# Initialise and push
git init
git add .
git commit -m "feat: EOD 6-DOF robot — flex glove arm + WiFi gripper + BT chassis

- glove_controller: Arduino Nano, 5x flex sensors, EMA smoothing, framed serial packets
- arm_controller:   Arduino Mega, PCA9685 I2C, 6x MG996R, smooth motion, packet parser
- esp32_wifi_server: ESP32, WiFi web page, any-key gripper toggle, AP fallback mode
- chassis_controller: Arduino Uno, 2x L298N, 4WD independent motors, BT RC via HC-05"

git remote add origin https://github.com/haroonkhan20/eod-robot.git
git branch -M main
git push -u origin main
```

If it asks for a password, use your **GitHub Personal Access Token** (not your login password):  
GitHub → Settings → Developer settings → Personal access tokens → Generate new token → tick `repo`

### Future updates:
```bash
git add .
git commit -m "describe what you changed"
git push
```

---

## 👤 Author
**Mohammed Haroon Khan**
- GitHub: [haroonkhan20](https://github.com/haroonkhan20)
- LinkedIn: [haroon-khan-43031531a](https://www.linkedin.com/in/haroon-khan-43031531a)
