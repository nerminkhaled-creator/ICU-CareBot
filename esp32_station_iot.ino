#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "secrets.h"   // WIFI_SSID / WIFI_PASSWORD (copy secrets.example.h -> secrets.h)

// إعدادات Wi-Fi و MQTT Broker
const char* MQTT_SERVER   = "broker.hivemq.com"; // أو IP السيرفر المحلي / ThingsBoard
const int   MQTT_PORT     = 1883;
const char* MQTT_CLIENT_ID = "ESP32_ICU_Monitor_01";

// Topics
const char* TOPIC_BED1_TELEMETRY = "icu/bed1/telemetry";
const char* TOPIC_BED2_TELEMETRY = "icu/bed2/telemetry";
const char* TOPIC_SYSTEM_STATUS  = "icu/status";

const char* TOPIC_CMD_ACK1  = "icu/cmd/ack1";
const char* TOPIC_CMD_ACK2  = "icu/cmd/ack2";
const char* TOPIC_CMD_CALL1 = "icu/cmd/call1";
const char* TOPIC_CMD_CALL2 = "icu/cmd/call2";

WiFiClient espClient;
PubSubClient mqttClient(espClient);

unsigned long lastWifiCheckMs = 0;
unsigned long lastMqttRetryMs = 0;
unsigned long lastTelemetryMs = 0;

#define MUX_SIG 34
#define MUX_A 14
#define MUX_B 27
#define MUX_C 26
#define MUX_D 13

#define BUZZER_PIN 25
#define RED_PIN 18
#define BLUE_PIN 19

// Buttons
#define BTN_N1 16
#define BTN_A1 17
#define BTN_N2 5
#define BTN_A2 23

LiquidCrystal_I2C lcd(0x27, 16, 2);

bool nurseCall1 = false, ack1 = false;
bool nurseCall2 = false, ack2 = false;

bool lastReadingN1 = HIGH, stableStateN1 = HIGH;
bool lastReadingA1 = HIGH, stableStateA1 = HIGH;
bool lastReadingN2 = HIGH, stableStateN2 = HIGH;
bool lastReadingA2 = HIGH, stableStateA2 = HIGH;

unsigned long debounceMsN1 = 0;
unsigned long debounceMsA1 = 0;
unsigned long debounceMsN2 = 0;
unsigned long debounceMsA2 = 0;

unsigned long lastMuxStepMs = 0;
int currentMuxCh = 0;

int latestRaw[10] = {
  2048, 2048, 2048, 2048, 2048,
  2048, 2048, 2048, 2048, 2048
};

int prevRaw[10] = {
  -1, -1, -1, -1, -1,
  -1, -1, -1, -1, -1
};

unsigned long lastLcdMs = 0;
unsigned long lastBlinkMs = 0;
unsigned long lastRotateMs = 0;

unsigned long normalBannerStartMs = 0;
bool normalBannerActive = false;

bool blinkState = false;
uint8_t riskIndex = 0;

// Potentiometer lock
int activePot = -1;
unsigned long potLockUntil = 0;

// Bed 1 values
float temp1 = 37.0;
int spo2_1 = 98;
int ivLvl1 = 80;
int heartRate1 = 75;
int bp1 = 120;

// Bed 2 values
float temp2 = 37.0;
int spo2_2 = 98;
int ivLvl2 = 80;
int heartRate2 = 75;
int bp2 = 120;

// Status: 0 = NORMAL, 1 = LOW, 2 = HIGH
uint8_t stTemp1 = 0, stSpo2_1 = 0, stIvLvl1 = 0;
uint8_t stHeartRate1 = 0, stBp1 = 0;

uint8_t stTemp2 = 0, stSpo2_2 = 0, stIvLvl2 = 0;
uint8_t stHeartRate2 = 0, stBp2 = 0;

bool sensorAlarm1 = false;
bool sensorAlarm2 = false;

bool alarmBed1 = false;
bool alarmBed2 = false;

// تطبيق ACK للسرير 1
void triggerAck1() {
  ack1 = true;
  nurseCall1 = false;
  activePot = -1;
  Serial.println("[ACK] Bed 1 Alarm Acknowledged -> Alarm OFF");
}

// تطبيق ACK للسرير 2
void triggerAck2() {
  ack2 = true;
  nurseCall2 = false;
  activePot = -1;
  Serial.println("[ACK] Bed 2 Alarm Acknowledged -> Alarm OFF");
}

// استقبال رسائل MQTT من الـ Dashboard
void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  String msg = "";
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }
  msg.trim();

  String t = String(topic);
  Serial.print("[MQTT RX] ");
  Serial.print(t);
  Serial.print(" => ");
  Serial.println(msg);

  if (t == TOPIC_CMD_ACK1 && (msg == "1" || msg.equalsIgnoreCase("ack"))) {
    triggerAck1();
  } else if (t == TOPIC_CMD_ACK2 && (msg == "1" || msg.equalsIgnoreCase("ack"))) {
    triggerAck2();
  } else if (t == TOPIC_CMD_CALL1) {
    if (msg == "1" || msg.equalsIgnoreCase("call")) {
      nurseCall1 = true;
      ack1 = false;
      activePot = -1;
    } else if (msg == "0" || msg.equalsIgnoreCase("clear")) {
      nurseCall1 = false;
    }
  } else if (t == TOPIC_CMD_CALL2) {
    if (msg == "1" || msg.equalsIgnoreCase("call")) {
      nurseCall2 = true;
      ack2 = false;
      activePot = -1;
    } else if (msg == "0" || msg.equalsIgnoreCase("clear")) {
      nurseCall2 = false;
    }
  }
}

// بدء الاتصال بالـ Wi-Fi بدون حجب طويل
void startWifiNonBlocking() {
  if (WiFi.status() == WL_CONNECTED) return;
  unsigned long now = millis();
  if (now - lastWifiCheckMs >= 10000) {
    lastWifiCheckMs = now;
    Serial.println("[WiFi] Connecting...");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

// إعادة الاتصال بـ MQTT بدون حجب loop
void updateMqttNonBlocking(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) return;

  if (!mqttClient.connected()) {
    if (now - lastMqttRetryMs >= 3000) {
      lastMqttRetryMs = now;
      Serial.print("[MQTT] Connecting to broker... ");
      if (mqttClient.connect(
            MQTT_CLIENT_ID,
            nullptr,
            nullptr,
            TOPIC_SYSTEM_STATUS,
            1,
            true,
            "offline")) {
        Serial.println("Connected");
        mqttClient.publish(TOPIC_SYSTEM_STATUS, "online", true);
        mqttClient.subscribe(TOPIC_CMD_ACK1);
        mqttClient.subscribe(TOPIC_CMD_ACK2);
        mqttClient.subscribe(TOPIC_CMD_CALL1);
        mqttClient.subscribe(TOPIC_CMD_CALL2);
      } else {
        Serial.print("Failed, rc=");
        Serial.println(mqttClient.state());
      }
    }
  } else {
    mqttClient.loop();
  }
}

// إرسال بيانات السريرين بصيغة JSON كل ثانية
void publishTelemetryNonBlocking(unsigned long now) {
  if (!mqttClient.connected()) return;
  if (now - lastTelemetryMs < 1000) return;
  lastTelemetryMs = now;

  char payload1[256];
  snprintf(
    payload1, sizeof(payload1),
    "{\"bed\":1,\"temp\":%.1f,\"spo2\":%d,\"iv\":%d,\"hr\":%d,\"bp\":%d,"
    "\"st_temp\":%u,\"st_spo2\":%u,\"st_iv\":%u,\"st_hr\":%u,\"st_bp\":%u,"
    "\"nurse_call\":%s,\"ack\":%s,\"alarm\":%s}",
    temp1, spo2_1, ivLvl1, heartRate1, bp1,
    stTemp1, stSpo2_1, stIvLvl1, stHeartRate1, stBp1,
    nurseCall1 ? "true" : "false",
    ack1 ? "true" : "false",
    alarmBed1 ? "true" : "false"
  );
  mqttClient.publish(TOPIC_BED1_TELEMETRY, payload1);

  char payload2[256];
  snprintf(
    payload2, sizeof(payload2),
    "{\"bed\":2,\"temp\":%.1f,\"spo2\":%d,\"iv\":%d,\"hr\":%d,\"bp\":%d,"
    "\"st_temp\":%u,\"st_spo2\":%u,\"st_iv\":%u,\"st_hr\":%u,\"st_bp\":%u,"
    "\"nurse_call\":%s,\"ack\":%s,\"alarm\":%s}",
    temp2, spo2_2, ivLvl2, heartRate2, bp2,
    stTemp2, stSpo2_2, stIvLvl2, stHeartRate2, stBp2,
    nurseCall2 ? "true" : "false",
    ack2 ? "true" : "false",
    alarmBed2 ? "true" : "false"
  );
  mqttClient.publish(TOPIC_BED2_TELEMETRY, payload2);
}

// Select MUX channel
void selectMuxChannel(int ch) {
  digitalWrite(MUX_A, bitRead(ch, 0));
  digitalWrite(MUX_B, bitRead(ch, 1));
  digitalWrite(MUX_C, bitRead(ch, 2));
  digitalWrite(MUX_D, bitRead(ch, 3));

  analogRead(MUX_SIG);
}

// LCD line
void printLine(uint8_t row, String text) {
  while (text.length() < 16) {
    text += " ";
  }

  lcd.setCursor(0, row);
  lcd.print(text.substring(0, 16));
}

// Button debounce
bool checkButtonPress(
  uint8_t pin,
  bool &lastReading,
  bool &stableState,
  unsigned long &lastDebounceMs
) {
  unsigned long now = millis();

  bool reading = digitalRead(pin);
  bool pressedEvent = false;

  if (reading != lastReading) {
    lastDebounceMs = now;
  }

  if ((now - lastDebounceMs) >= 35) {
    if (reading != stableState) {
      stableState = reading;

      if (stableState == LOW) {
        pressedEvent = true;
      }
    }
  }

  lastReading = reading;

  return pressedEvent;
}

// Read buttons
void readButtons() {
  if (checkButtonPress(BTN_N1, lastReadingN1, stableStateN1, debounceMsN1)) {
    nurseCall1 = true;
    ack1 = false;
    activePot = -1;
    Serial.println("[BTN 1 - GPIO16] Bed 1 Nurse Call TRIGGERED");
  }

  if (checkButtonPress(BTN_A1, lastReadingA1, stableStateA1, debounceMsA1)) {
    triggerAck1();
    Serial.println("[BTN 2 - GPIO17] Bed 1 Nurse Arrived (ACK) -> Alarm OFF");
  }

  if (checkButtonPress(BTN_N2, lastReadingN2, stableStateN2, debounceMsN2)) {
    nurseCall2 = true;
    ack2 = false;
    activePot = -1;
    Serial.println("[BTN 3 - GPIO5] Bed 2 Nurse Call TRIGGERED");
  }

  if (checkButtonPress(BTN_A2, lastReadingA2, stableStateA2, debounceMsA2)) {
    triggerAck2();
    Serial.println("[BTN 4 - GPIO23] Bed 2 Nurse Arrived (ACK) -> Alarm OFF");
  }
}

// Check risky potentiometer
bool isPotRisky(int ch) {
  switch (ch) {
    case 0: return stTemp1 != 0;
    case 1: return stSpo2_1 != 0;
    case 2: return stIvLvl1 != 0;
    case 3: return stHeartRate1 != 0;
    case 8: return stBp1 != 0;

    case 4: return stTemp2 != 0;
    case 5: return stSpo2_2 != 0;
    case 6: return stIvLvl2 != 0;
    case 7: return stHeartRate2 != 0;
    case 9: return stBp2 != 0;

    default: return false;
  }
}

// Evaluate all channels
void evaluateAllChannels(unsigned long now) {
  // Bed 1
  temp1 = map(latestRaw[0], 0, 4095, 350, 410) / 10.0;
  spo2_1 = map(latestRaw[1], 0, 4095, 85, 100);
  ivLvl1 = map(latestRaw[2], 0, 4095, 0, 100);
  heartRate1 = map(latestRaw[3], 0, 4095, 40, 140);
  bp1 = map(latestRaw[8], 0, 4095, 70, 180);

  // Bed 2
  temp2 = map(latestRaw[4], 0, 4095, 350, 410) / 10.0;
  spo2_2 = map(latestRaw[5], 0, 4095, 85, 100);
  ivLvl2 = map(latestRaw[6], 0, 4095, 0, 100);
  heartRate2 = map(latestRaw[7], 0, 4095, 40, 140);
  bp2 = map(latestRaw[9], 0, 4095, 70, 180);

  // Bed 1 evaluation
  stTemp1 = (temp1 > 38.0) ? 2 : 0;
  stSpo2_1 = (spo2_1 < 93) ? 1 : 0;
  stIvLvl1 = (ivLvl1 < 20) ? 1 : 0;
  stHeartRate1 = (heartRate1 < 60) ? 1 : ((heartRate1 > 100) ? 2 : 0);
  stBp1 = (bp1 < 90) ? 1 : ((bp1 > 140) ? 2 : 0);

  // Bed 2 evaluation
  stTemp2 = (temp2 > 38.0) ? 2 : 0;
  stSpo2_2 = (spo2_2 < 93) ? 1 : 0;
  stIvLvl2 = (ivLvl2 < 20) ? 1 : 0;
  stHeartRate2 = (heartRate2 < 60) ? 1 : ((heartRate2 > 100) ? 2 : 0);
  stBp2 = (bp2 < 90) ? 1 : ((bp2 > 140) ? 2 : 0);

  // Detect potentiometer changes
  for (int ch = 0; ch < 10; ch++) {
    if (prevRaw[ch] == -1) {
      prevRaw[ch] = latestRaw[ch];
    } else if (abs(latestRaw[ch] - prevRaw[ch]) > 90) {
      prevRaw[ch] = latestRaw[ch];

      if (isPotRisky(ch)) {
        activePot = ch;
        potLockUntil = now + 3500;
      }
    }
  }

  // Sensor alarms
  sensorAlarm1 =
    (stTemp1 != 0) ||
    (stSpo2_1 != 0) ||
    (stIvLvl1 != 0) ||
    (stHeartRate1 != 0) ||
    (stBp1 != 0);

  sensorAlarm2 =
    (stTemp2 != 0) ||
    (stSpo2_2 != 0) ||
    (stIvLvl2 != 0) ||
    (stHeartRate2 != 0) ||
    (stBp2 != 0);

  if (!sensorAlarm1 && !nurseCall1) {
    ack1 = false;
  }

  if (!sensorAlarm2 && !nurseCall2) {
    ack2 = false;
  }

  alarmBed1 = (sensorAlarm1 || nurseCall1) && !ack1;
  alarmBed2 = (sensorAlarm2 || nurseCall2) && !ack2;
}

// Update MUX
void updateMuxNonBlocking() {
  unsigned long now = millis();

  if (now - lastMuxStepMs < 15) return;

  lastMuxStepMs = now;

  latestRaw[currentMuxCh] = analogRead(MUX_SIG);

  currentMuxCh++;

  if (currentMuxCh >= 10) {
    currentMuxCh = 0;
    evaluateAllChannels(now);
  }

  selectMuxChannel(currentMuxCh);
}

// Update outputs
void updateOutputs() {
  unsigned long now = millis();

  if (now - lastBlinkMs >= 400) {
    lastBlinkMs = now;
    blinkState = !blinkState;
  }

  bool anyAlarm = alarmBed1 || alarmBed2;

  // يمكن استخدام BLUE_PIN كمؤشر حالة اتصال Wi-Fi/MQTT إذا رغبت
  digitalWrite(BLUE_PIN, mqttClient.connected() ? HIGH : LOW);

  if (anyAlarm) {
    digitalWrite(BUZZER_PIN, blinkState ? HIGH : LOW);
    digitalWrite(RED_PIN, blinkState ? HIGH : LOW);
  } else {
    digitalWrite(BUZZER_PIN, LOW);
    digitalWrite(RED_PIN, LOW);
  }
}

// Status text
const char* statusTag(uint8_t st) {
  if (st == 2) return "HIGH";
  if (st == 1) return "LOW";
  return "OK";
}

// Build risk item
void buildRiskItem(int ch, String &l1, String &l2) {
  switch (ch) {
    case 0:
      l1 = "B1 TEMP " + String(statusTag(stTemp1));
      l2 = String(temp1, 1) + "C (N:36-38)";
      break;
    case 1:
      l1 = "B1 SPO2 " + String(statusTag(stSpo2_1));
      l2 = String(spo2_1) + "% (N:93-100)";
      break;
    case 2:
      l1 = "B1 IV LVL " + String(statusTag(stIvLvl1));
      l2 = String(ivLvl1) + "% (N:20-100)";
      break;
    case 3:
      l1 = "B1 HEART RATE " + String(statusTag(stHeartRate1));
      l2 = String(heartRate1) + " BPM (N:60-100)";
      break;
    case 8:
      l1 = "B1 PRESS " + String(statusTag(stBp1));
      l2 = String(bp1) + " (N:90-140)";
      break;
    case 4:
      l1 = "B2 TEMP " + String(statusTag(stTemp2));
      l2 = String(temp2, 1) + "C (N:36-38)";
      break;
    case 5:
      l1 = "B2 SPO2 " + String(statusTag(stSpo2_2));
      l2 = String(spo2_2) + "% (N:93-100)";
      break;
    case 6:
      l1 = "B2 IV LVL " + String(statusTag(stIvLvl2));
      l2 = String(ivLvl2) + "% (N:20-100)";
      break;
    case 7:
      l1 = "B2 HEART RATE " + String(statusTag(stHeartRate2));
      l2 = String(heartRate2) + " BPM (N:60-100)";
      break;
    case 9:
      l1 = "B2 PRESS " + String(statusTag(stBp2));
      l2 = String(bp2) + " (N:90-140)";
      break;
  }
}

// Collect risks
int collectRisks(
  int potIds[],
  String line1List[],
  String line2List[],
  int maxItems
) {
  int count = 0;

  if (stTemp1 != 0 && count < maxItems) {
    potIds[count] = 0;
    buildRiskItem(0, line1List[count], line2List[count]);
    count++;
  }
  if (stSpo2_1 != 0 && count < maxItems) {
    potIds[count] = 1;
    buildRiskItem(1, line1List[count], line2List[count]);
    count++;
  }
  if (stIvLvl1 != 0 && count < maxItems) {
    potIds[count] = 2;
    buildRiskItem(2, line1List[count], line2List[count]);
    count++;
  }
  if (stHeartRate1 != 0 && count < maxItems) {
    potIds[count] = 3;
    buildRiskItem(3, line1List[count], line2List[count]);
    count++;
  }
  if (stBp1 != 0 && count < maxItems) {
    potIds[count] = 8;
    buildRiskItem(8, line1List[count], line2List[count]);
    count++;
  }
  if (nurseCall1 && count < maxItems) {
    potIds[count] = -1;
    line1List[count] = "BED 1 ALERT";
    line2List[count] = "NURSE CALL";
    count++;
  }

  if (stTemp2 != 0 && count < maxItems) {
    potIds[count] = 4;
    buildRiskItem(4, line1List[count], line2List[count]);
    count++;
  }
  if (stSpo2_2 != 0 && count < maxItems) {
    potIds[count] = 5;
    buildRiskItem(5, line1List[count], line2List[count]);
    count++;
  }
  if (stIvLvl2 != 0 && count < maxItems) {
    potIds[count] = 6;
    buildRiskItem(6, line1List[count], line2List[count]);
    count++;
  }
  if (stHeartRate2 != 0 && count < maxItems) {
    potIds[count] = 7;
    buildRiskItem(7, line1List[count], line2List[count]);
    count++;
  }
  if (stBp2 != 0 && count < maxItems) {
    potIds[count] = 9;
    buildRiskItem(9, line1List[count], line2List[count]);
    count++;
  }
  if (nurseCall2 && count < maxItems) {
    potIds[count] = -1;
    line1List[count] = "BED 2 ALERT";
    line2List[count] = "NURSE CALL";
    count++;
  }

  return count;
}

// Update LCD
void updateLcd() {
  unsigned long now = millis();

  if (now - lastLcdMs < 300) return;

  lastLcdMs = now;

  const int MAX_RISKS = 12;

  int potIds[MAX_RISKS];
  String line1List[MAX_RISKS];
  String line2List[MAX_RISKS];

  int riskCount = collectRisks(potIds, line1List, line2List, MAX_RISKS);

  if (riskCount == 0) {
    activePot = -1;
    riskIndex = 0;

    if (!normalBannerActive) {
      normalBannerActive = true;
      normalBannerStartMs = now;
    }

    if (now - normalBannerStartMs < 2000) {
      printLine(0, "ICU CARE UNIT");
      printLine(1, "MONITORING");
    } else {
      printLine(0, "BED 1: NORMAL");
      printLine(1, "BED 2: NORMAL");
    }

    return;
  }

  normalBannerActive = false;
  int activeIdx = -1;

  if (activePot != -1 && now < potLockUntil && isPotRisky(activePot)) {
    for (int i = 0; i < riskCount; i++) {
      if (potIds[i] == activePot) {
        activeIdx = i;
        riskIndex = i;
        break;
      }
    }
  } else {
    activePot = -1;
  }

  if (activeIdx == -1) {
    if (now - lastRotateMs >= 3000) {
      lastRotateMs = now;
      riskIndex = (riskIndex + 1) % riskCount;
    }

    if (riskIndex >= riskCount) {
      riskIndex = 0;
    }

    activeIdx = riskIndex;
  }

  String header =
    line1List[activeIdx] + " " +
    String(activeIdx + 1) + "/" +
    String(riskCount);

  printLine(0, header);
  printLine(1, line2List[activeIdx]);
}

// Setup
void setup() {
  Serial.begin(115200);

  pinMode(MUX_A, OUTPUT);
  pinMode(MUX_B, OUTPUT);
  pinMode(MUX_C, OUTPUT);
  pinMode(MUX_D, OUTPUT);

  pinMode(MUX_SIG, INPUT);

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_PIN, OUTPUT);
  pinMode(BLUE_PIN, OUTPUT);

  pinMode(BTN_N1, INPUT_PULLUP);
  pinMode(BTN_A1, INPUT_PULLUP);
  pinMode(BTN_N2, INPUT_PULLUP);
  pinMode(BTN_A2, INPUT_PULLUP);

  analogReadResolution(12);
  selectMuxChannel(0);

  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();

  printLine(0, "ICU CARE UNIT");
  printLine(1, "CONNECTING WIFI");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(onMqttMessage);
  mqttClient.setBufferSize(512);
}

// Main loop
void loop() {
  unsigned long now = millis();

  startWifiNonBlocking();
  updateMqttNonBlocking(now);

  readButtons();
  updateMuxNonBlocking();
  updateOutputs();
  updateLcd();

  publishTelemetryNonBlocking(now);
}