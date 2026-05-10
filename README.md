# esp32-smart-home-automation
ESP32-based smart home system: RFID + keypad door lock, MQ5 gas detection, fan, light, WiFi REST API &amp; Bluetooth control
# 🏠 ESP32 Smart Home Automation System

> RFID + Keypad door lock · MQ5 gas detection · Fan · Light · WiFi REST API · Bluetooth

![ESP32](https://img.shields.io/badge/ESP32-DevKit_v1-blue)
![Arduino](https://img.shields.io/badge/Framework-Arduino-teal)
![License](https://img.shields.io/badge/License-MIT-green)

---

## 📸 Demo
<!-- Add your photo/video here -->
> _Add a photo or GIF of the system running_

---

## ✨ Features

- 🔐 **Door Lock** — RFID card + keypad password + WiFi app
- 🚨 **3-strike lockout** with master card override (UID: configurable)
- 💨 **Gas Detection** — MQ5 sensor triggers fan + buzzer alarm automatically
- 💡 **Light Control** — relay switching via WiFi, Bluetooth, or keypad
- 🌀 **Variable Fan Speed** — L298N PWM control (0–255)
- 📟 **16×2 I²C LCD** — live status display
- 🌐 **WiFi REST API** — browser dashboard, no app needed
- 📱 **Bluetooth Serial** — remote commands from any phone

---

## 🔌 Pin Map

| GPIO | Component | Role |
|------|-----------|------|
| 5 | RFID RC522 SS | SPI Chip Select |
| 26 | Servo | Door Lock |
| 25 | Buzzer | Alarm (tone) |
| 32 | Relay | Room Light (active-LOW) |
| 4 | L298N ENA | Fan PWM |
| 16 | L298N IN1 | Fan Direction |
| 17 | L298N IN2 | Fan Direction |
| 34 | MQ5 AO | Gas Level (ADC) |
| 35 | MQ5 DO | Gas Alert (digital) |
| 21 | LCD SDA | I²C Data |
| 22 | LCD SCL | I²C Clock |
| 13,12,14,27 | Keypad Rows | Matrix Scan |
| 33,15,2,0 | Keypad Cols | Matrix Scan |

---

## 📡 API Endpoints

| Endpoint | Method | Body | Description |
|----------|--------|------|-------------|
| `/api/status` | GET | — | Full system state (JSON) |
| `/api/door` | POST | `{action, password}` | Open / lock door |
| `/api/light` | POST | `{state}` | Light ON/OFF |
| `/api/fan` | POST | `{state, speed}` | Fan control |
| `/api/buzzer/stop` | POST | — | Stop alarm |
| `/api/reset_lock` | POST | — | Clear lockout |

---

## 🔵 Bluetooth Commands
LIGHT ON / LIGHT OFF
FAN ON / FAN OFF
FAN:<0-255>
DOOR OPEN / DOOR LOCK
BUZZ:STOP
PWD:<password>
---

## ⚙️ Setup

### 1. Install Libraries
In Arduino IDE → Library Manager, install:
- MFRC522
- LiquidCrystal_I2C
- ESP32Servo
- Keypad
- ArduinoJson

### 2. Configure WiFi & Password
Open `firmware/home_automation.ino` and edit:
```cpp
const char* WIFI_SSID     = "YOUR_SSID";
const char* WIFI_PASSWORD = "YOUR_PASSWORD";
const char* DOOR_PASSWORD = "1234";       // change this!
const char* MASTER_UID    = "13CBA505";   // your master card UID
```

### 3. Flash to ESP32
- Board: **ESP32 Dev Module**
- Upload Speed: **115200**
- Flash the `.ino` file

### 4. Open Dashboard
- Find ESP32 IP on Serial Monitor
- Open `dashboard/home_automation.html` in any browser
- Enter the IP and click **CONNECT**

---

## 📚 Libraries Used

| Library | Purpose |
|---------|---------|
| WiFi.h | WiFi station mode |
| WebServer.h | HTTP REST server |
| BluetoothSerial.h | BT Classic SPP |
| MFRC522.h | RFID RC522 driver |
| Keypad.h | 4×4 matrix keypad |
| ESP32Servo.h | Servo PWM |
| LiquidCrystal_I2C.h | LCD over I²C |
| ArduinoJson.h | JSON parsing |

---

## 📄 License
MIT — free to use, modify, and distribute with attribution.
