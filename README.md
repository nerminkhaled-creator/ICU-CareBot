# ICU CareBot 🏥🤖

**Smart ICU Monitoring & Nursing Assistance System** — a graduation / engineering educational prototype.

ICU CareBot supports nursing teams by monitoring simulated vital signs for two ICU beds, raising prioritized alerts, forwarding data to a live dashboard and a Telegram bot, and pairing with a line-following delivery robot.

> ⚠️ Educational prototype with simulated inputs (potentiometers). **Not a certified medical device.**

## 🎬 Demo video

**Demo:** [Watch the demo video on Google Drive](https://drive.google.com/file/d/1_84_NhfncWu_tzr1cQVNOvJ4JNeasvFG/view)

## Screenshots

| Node-RED dashboard | Node-RED flow | Telegram bot |
|---|---|---|
| ![Dashboard](images/dashboard.png) | ![Flow](images/node-red-flow.png) | ![Telegram](images/telegram-bot.png) |

## System overview

The project has two independent paths (no wireless link between them in this prototype):

**Path A – Nursing station (ESP32)**
- 2 beds × 5 channels: Temperature, SpO₂, IV level, Heart rate, Blood pressure
- 10 potentiometers read through a **CD4067BE** 16-channel analog MUX
- 16×2 I²C LCD with rotating priority alerts, red LED + buzzer
- 4 buttons: Nurse Call / Acknowledge (ACK) per bed
- IoT version: publishes telemetry over **MQTT** → **Node-RED** dashboard + **Telegram** bot

**Path B – Delivery robot (Arduino Uno)**
- 3 IR line sensors, HC-SR04 ultrasonic sensor (stops under 20 cm)
- L298N motor driver + 2 DC motors, SG90 servo gate
- Start/Stop button

### Alert limits

| Parameter | Normal range | Alarm |
|---|---|---|
| Temperature | 36 – 38 °C | HIGH > 38 |
| SpO₂ | 93 – 100 % | LOW < 93 |
| IV level | 20 – 100 % | LOW < 20 |
| Heart rate | 60 – 100 BPM | LOW < 60 / HIGH > 100 |
| Blood pressure | 90 – 140 | LOW < 90 / HIGH > 140 |

## Repository structure

```
ICU-CareBot/
├── firmware/
│   ├── esp32_station_basic/   # ESP32 station, standalone (LCD/LED/buzzer only)
│   ├── esp32_station_iot/     # ESP32 station + Wi-Fi + MQTT
│   └── robot/                 # Arduino Uno line-following robot
├── docs/ICU_CareBot_Slides.pdf
└── images/
```

## Hardware

**Station:** ESP32 DevKit, CD4067BE, 10 potentiometers, LCD 16×2 I²C (0x27), buzzer, red LED, 4 push buttons.
**Robot:** Arduino Uno, 3-ch IR line sensor, HC-SR04, L298N, 2WD chassis, SG90 servo, 2×18650 battery holder (common ground with the Arduino is required).

### ESP32 pins

| Function | GPIO |
|---|---|
| MUX SIG | 34 |
| MUX S0–S3 | 14, 27, 26, 13 |
| Buzzer / Red LED / Blue LED | 25 / 18 / 19 |
| Bed 1 Call / ACK | 16 / 17 |
| Bed 2 Call / ACK | 5 / 23 |
| LCD SDA / SCL | 21 / 22 |

MUX channels — Bed 1: CH0 Temp, CH1 SpO₂, CH2 IV, CH3 HR, CH8 BP · Bed 2: CH4 Temp, CH5 SpO₂, CH6 IV, CH7 HR, CH9 BP.

### Robot pins

IR L/C/R: D2/D3/D4 · ENA/ENB: D5/D6 · IN1–IN4: D7/D8/D12/D13 · TRIG/ECHO: D9/D10 · Servo: D11 · Start/Stop: A0.

## Getting started

1. Install **Arduino IDE** + ESP32 board support.
2. Libraries: `LiquidCrystal_I2C`, `PubSubClient` (IoT version), `Servo` (robot).
3. **Station (basic):** open `firmware/esp32_station_basic` and upload to the ESP32.
4. **Station (IoT):**
   - In `firmware/esp32_station_iot/`, copy `secrets.example.h` to `secrets.h` and enter your Wi-Fi name/password.
   - Upload to the ESP32.
5. **Robot:** open `firmware/robot` and upload to the Arduino Uno.

### MQTT topics (broker: `broker.hivemq.com:1883`)

| Topic | Direction | Purpose |
|---|---|---|
| `icu/bed1/telemetry`, `icu/bed2/telemetry` | ESP32 → broker | Vitals per bed |
| `icu/status` | ESP32 → broker | System status |
| `icu/cmd/call1`, `icu/cmd/call2` | dashboard → ESP32 | Remote Nurse Call |
| `icu/cmd/ack1`, `icu/cmd/ack2` | dashboard → ESP32 | Remote ACK |
| `icu/power` | → Node-RED | Energy (kWh) |

> The public HiveMQ broker is open to everyone — use a unique topic prefix or a private broker for anything beyond a demo.

## Simulation (Wokwi)

- Station circuit: https://wokwi.com/projects/477226433800464385
- Robot circuit: https://wokwi.com/projects/478419547754100737

## Documentation

Full project slides: [`docs/ICU_CareBot_Slides.pdf`](docs/ICU_CareBot_Slides.pdf)

## Team

<!-- Add team member names / GitHub profiles here -->

## License

<!-- Choose one, e.g. MIT -->
