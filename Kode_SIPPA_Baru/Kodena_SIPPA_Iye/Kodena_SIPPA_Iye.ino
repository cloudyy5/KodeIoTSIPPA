/*
 * ╔══════════════════════════════════════════════════════════════════╗
 * ║           SISTEM PAKAN AYAM OTOMATIS – ESP32                    ║
 * ║        FIREBASE + RTC NTP SYNC VERSION                          ║
 * ╚══════════════════════════════════════════════════════════════════╝
 */

#include <Arduino.h>
#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <RTClib.h>
#include <HX711.h>
#include <ESP32Servo.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <time.h>

// ======================================================
// WIFI & FIREBASE
// ======================================================

#define WIFI_SSID       "DEWI"
#define WIFI_PASSWORD   "29810428"

#define FIREBASE_API_KEY  "AIzaSyD2W705lq4shuQxre5CwNhzJScHcsp2kbQ"

#define FIREBASE_DB_URL   "https://sippa-bb964-default-rtdb.asia-southeast1.firebasedatabase.app/"

// ======================================================
// PIN
// ======================================================

#define PIN_DHT               4

#define PIN_HX_FEED_DT       19
#define PIN_HX_FEED_SCK      18

#define PIN_HX_WATER_DT      32
#define PIN_HX_WATER_SCK     33

#define PIN_SERVO            13
#define PIN_RELAY            26

// ======================================================
// KONSTANTA
// ======================================================

#define DHT_TYPE DHT22

#define FEED_THRESHOLD_G     1000.0f
#define WATER_THRESHOLD_G    1000.0f

#define SERVO_OPEN_DEG       90
#define SERVO_CLOSE_DEG      0

// WITA = GMT + 8
#define GMT_OFFSET_SEC       8 * 3600
#define DAYLIGHT_OFFSET_SEC  0

float FEED_CAL_FACTOR  = 420.0f;
float WATER_CAL_FACTOR = 420.0f;

// ======================================================
// OBJECT
// ======================================================

LiquidCrystal_I2C lcd(0x27, 16, 2);

RTC_DS3231 rtc;

HX711 scaleFeed;
HX711 scaleWater;

Servo servoKatup;

DHT dht(PIN_DHT, DHT_TYPE);

FirebaseData fbdo;
FirebaseData fbStream;

FirebaseAuth fbAuth;
FirebaseConfig fbCfg;

// ======================================================
// VARIABLE
// ======================================================

float temperature = 0;
float humidity    = 0;

float feedWeight  = 0;
float waterWeight = 0;

bool isFeeding  = false;
bool isWatering = false;

float feedTarget  = 0;
float waterTarget = 0;

unsigned long tSensorLast   = 0;
unsigned long tFirebaseLast = 0;

// ======================================================
// FUNCTION
// ======================================================

void connectWiFi();
void syncRTCFromNTP();
void initFirebase();
void readSensors();
void updateLCD();
void pushStatusToFirebase();

void startFeeding(float target);
void stopFeeding();

void startWatering(float target);
void stopWatering();

void streamCallback(FirebaseStream data);
void streamTimeoutCallback(bool timeout);

// ======================================================
// SETUP
// ======================================================

void setup() {

  Serial.begin(115200);

  delay(1000);

  Serial.println();
  Serial.println("================================");
  Serial.println("SISTEM PAKAN AYAM OTOMATIS");
  Serial.println("================================");

  // ======================================================
  // I2C
  // ======================================================

  Wire.begin(21, 22);

  // ======================================================
  // LCD
  // ======================================================

  lcd.init();
  lcd.backlight();

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Sistem Pakan");

  lcd.setCursor(0,1);
  lcd.print("Ayam Otomatis");

  delay(2000);

  // ======================================================
  // RTC
  // ======================================================

  if (!rtc.begin()) {

    Serial.println("[RTC] ERROR");

    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("RTC ERROR");

    while(true);
  }

  if (rtc.lostPower()) {

    Serial.println("[RTC] Lost power");
    Serial.println("[RTC] Will sync from NTP after WiFi connected");
  }

  Serial.println("[RTC] OK");

  // ======================================================
  // DHT
  // ======================================================

  dht.begin();

  Serial.println("[DHT] OK");

  // ======================================================
  // HX711 FEED
  // ======================================================

  scaleFeed.begin(PIN_HX_FEED_DT, PIN_HX_FEED_SCK);

  if (scaleFeed.is_ready()) {

    scaleFeed.set_scale(FEED_CAL_FACTOR);

    scaleFeed.tare();

    Serial.println("[HX711 FEED] OK");

  } else {

    Serial.println("[HX711 FEED] NOT DETECTED");
  }

  // ======================================================
  // HX711 WATER
  // ======================================================

  scaleWater.begin(PIN_HX_WATER_DT, PIN_HX_WATER_SCK);

  if (scaleWater.is_ready()) {

    scaleWater.set_scale(WATER_CAL_FACTOR);

    scaleWater.tare();

    Serial.println("[HX711 WATER] OK");

  } else {

    Serial.println("[HX711 WATER] NOT DETECTED");
  }

  // ======================================================
  // SERVO
  // ======================================================

  servoKatup.attach(PIN_SERVO);

  servoKatup.write(SERVO_CLOSE_DEG);

  Serial.println("[SERVO] READY");

  // ======================================================
  // RELAY
  // ======================================================

  pinMode(PIN_RELAY, OUTPUT);

  digitalWrite(PIN_RELAY, HIGH);

  Serial.println("[RELAY] READY");

  // ======================================================
  // WIFI
  // ======================================================

  lcd.clear();

  lcd.setCursor(0,0);
  lcd.print("Connecting WiFi");

  connectWiFi();

  // ======================================================
  // NTP SYNC TO RTC
  // ======================================================

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Sync RTC NTP");

  syncRTCFromNTP();

  delay(1000);

  // ======================================================
  // FIREBASE
  // ======================================================

  lcd.clear();

  lcd.setCursor(0,0);
  lcd.print("Connecting FB");

  initFirebase();

  delay(3000);

  if (Firebase.ready()) {

    Serial.println("[FIREBASE] CONNECTED");

    lcd.clear();

    lcd.setCursor(0,0);
    lcd.print("Firebase OK");

  } else {

    Serial.println("[FIREBASE] FAILED");

    lcd.clear();

    lcd.setCursor(0,0);
    lcd.print("Firebase Fail");
  }

  delay(2000);

  lcd.clear();

  lcd.setCursor(0,0);
  lcd.print("System Ready");

  Serial.println("[SYSTEM] READY");
}

// ======================================================
// LOOP
// ======================================================

void loop() {

  Firebase.ready();

  unsigned long now = millis();

  // ======================================================
  // SENSOR
  // ======================================================

  if (now - tSensorLast >= 3000) {

    readSensors();

    tSensorLast = now;
  }

  // ======================================================
  // FIREBASE
  // ======================================================

  if (now - tFirebaseLast >= 15000) {

    pushStatusToFirebase();

    tFirebaseLast = now;
  }

  // ======================================================
  // FEEDING CHECK
  // ======================================================

  if (isFeeding) {

    if (scaleFeed.is_ready()) {

      feedWeight = scaleFeed.get_units(5);

      if (feedWeight >= feedTarget) {

        stopFeeding();
      }
    }
  }

  // ======================================================
  // WATER CHECK
  // ======================================================

  if (isWatering) {

    if (scaleWater.is_ready()) {

      waterWeight = scaleWater.get_units(5);

      if (waterWeight >= waterTarget) {

        stopWatering();
      }
    }
  }

  updateLCD();
}

// ======================================================
// WIFI
// ======================================================

void connectWiFi() {

  WiFi.mode(WIFI_STA);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("[WiFi] Connecting");

  int timeout = 0;

  while (WiFi.status() != WL_CONNECTED) {

    Serial.print(".");

    delay(500);

    timeout++;

    if (timeout >= 40) {

      Serial.println();
      Serial.println("[WiFi] FAILED");

      return;
    }
  }

  Serial.println();

  Serial.println("[WiFi] CONNECTED");

  Serial.print("[WiFi] IP: ");

  Serial.println(WiFi.localIP());
}

// ======================================================
// NTP TO RTC
// ======================================================

void syncRTCFromNTP() {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("[NTP] WiFi not connected");
    Serial.println("[NTP] RTC sync skipped");

    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("NTP Failed");
    lcd.setCursor(0,1);
    lcd.print("No WiFi");

    return;
  }

  Serial.println("[NTP] Syncing time...");

  configTime(
    GMT_OFFSET_SEC,
    DAYLIGHT_OFFSET_SEC,
    "pool.ntp.org",
    "time.google.com",
    "time.nist.gov"
  );

  struct tm timeinfo;

  int retry = 0;

  while (!getLocalTime(&timeinfo) && retry < 20) {

    Serial.print(".");

    delay(500);

    retry++;
  }

  Serial.println();

  if (retry >= 20) {

    Serial.println("[NTP] Failed to get time");

    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("NTP Failed");

    return;
  }

  rtc.adjust(DateTime(
    timeinfo.tm_year + 1900,
    timeinfo.tm_mon + 1,
    timeinfo.tm_mday,
    timeinfo.tm_hour,
    timeinfo.tm_min,
    timeinfo.tm_sec
  ));

  Serial.println("[NTP] RTC synchronized successfully");

  Serial.print("[RTC] Time: ");
  Serial.print(timeinfo.tm_year + 1900);
  Serial.print("-");
  Serial.print(timeinfo.tm_mon + 1);
  Serial.print("-");
  Serial.print(timeinfo.tm_mday);
  Serial.print(" ");
  Serial.print(timeinfo.tm_hour);
  Serial.print(":");
  Serial.print(timeinfo.tm_min);
  Serial.print(":");
  Serial.println(timeinfo.tm_sec);

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("RTC Synced");
  lcd.setCursor(0,1);
  lcd.print("NTP OK");
}

// ======================================================
// FIREBASE
// ======================================================

void initFirebase() {

  fbCfg.api_key = FIREBASE_API_KEY;

  fbCfg.database_url = FIREBASE_DB_URL;

  fbCfg.token_status_callback = tokenStatusCallback;

  Serial.println("[FB] Anonymous SignUp");

  if (Firebase.signUp(&fbCfg, &fbAuth, "", "")) {

    Serial.println("[FB] SignUp SUCCESS");

  } else {

    Serial.println("[FB] SignUp FAILED");

    Serial.println(
      fbCfg.signer.signupError.message.c_str()
    );
  }

  Firebase.begin(&fbCfg, &fbAuth);

  Firebase.reconnectWiFi(true);

  fbdo.setResponseSize(4096);

  fbStream.setResponseSize(2048);

  delay(3000);

  // ======================================================
  // TEST DATABASE
  // ======================================================

  if (Firebase.RTDB.setInt(&fbdo,
                           "/test_connection",
                           123)) {

    Serial.println("[FB] DATABASE CONNECTED");

  } else {

    Serial.println("[FB] DATABASE FAILED");

    Serial.println(fbdo.errorReason());
  }

  // ======================================================
  // STREAM
  // ======================================================

  if (!Firebase.RTDB.beginStream(&fbStream,
                                 "/control")) {

    Serial.println("[FB] STREAM FAILED");

    Serial.println(fbStream.errorReason());

  } else {

    Firebase.RTDB.setStreamCallback(
      &fbStream,
      streamCallback,
      streamTimeoutCallback
    );

    Serial.println("[FB] STREAM READY");
  }
}

// ======================================================
// SENSOR
// ======================================================

void readSensors() {

  // ======================================================
  // DHT
  // ======================================================

  float t = dht.readTemperature();

  float h = dht.readHumidity();

  if (!isnan(t)) {

    temperature = t;
  }

  if (!isnan(h)) {

    humidity = h;
  }

  // ======================================================
  // HX711 FEED
  // ======================================================

  if (scaleFeed.is_ready()) {

    float w = scaleFeed.get_units(5);

    if (w > 0) {

      feedWeight = w;
    }
  }

  // ======================================================
  // HX711 WATER
  // ======================================================

  if (scaleWater.is_ready()) {

    float w = scaleWater.get_units(5);

    if (w > 0) {

      waterWeight = w;
    }
  }

  // ======================================================
  // SERIAL DEBUG
  // ======================================================

  Serial.println("========== SENSOR ==========");

  Serial.print("TEMP : ");
  Serial.println(temperature);

  Serial.print("HUM  : ");
  Serial.println(humidity);

  Serial.print("FEED : ");
  Serial.println(feedWeight);

  Serial.print("WATER: ");
  Serial.println(waterWeight);
}

// ======================================================
// LCD
// ======================================================

void updateLCD() {

  static unsigned long lastLCD = 0;

  if (millis() - lastLCD < 500) return;

  lastLCD = millis();

  DateTime now = rtc.now();

  char row0[17];
  char row1[17];

  snprintf(row0,
           sizeof(row0),
           "T:%2.1fC H:%2.0f",
           temperature,
           humidity);

  snprintf(row1,
           sizeof(row1),
           "%02d:%02d:%02d %4.0fg",
           now.hour(),
           now.minute(),
           now.second(),
           feedWeight);

  lcd.setCursor(0,0);
  lcd.print("                ");

  lcd.setCursor(0,1);
  lcd.print("                ");

  lcd.setCursor(0,0);
  lcd.print(row0);

  lcd.setCursor(0,1);
  lcd.print(row1);
}

// ======================================================
// FIREBASE STATUS
// ======================================================

void pushStatusToFirebase() {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("[FB] WIFI LOST");

    return;
  }

  if (!Firebase.ready()) {

    Serial.println("[FB] NOT READY");

    return;
  }

  FirebaseJson json;

  json.set("temperature", temperature);
  json.set("humidity", humidity);

  json.set("feed_weight", feedWeight);
  json.set("water_weight", waterWeight);

  json.set("feeding", isFeeding);
  json.set("watering", isWatering);

  DateTime now = rtc.now();

  char timestamp[25];

  sprintf(timestamp,
          "%04d-%02d-%02d %02d:%02d:%02d",
          now.year(),
          now.month(),
          now.day(),
          now.hour(),
          now.minute(),
          now.second());

  json.set("last_updated", timestamp);

  if (Firebase.RTDB.setJSON(&fbdo,
                            "/status",
                            &json)) {

    Serial.println("[FB] STATUS SENT");

  } else {

    Serial.println("[FB] SEND FAILED");

    Serial.println(fbdo.errorReason());
  }
}

// ======================================================
// FEEDING
// ======================================================

void startFeeding(float target) {

  isFeeding = true;

  feedTarget = target;

  servoKatup.write(SERVO_OPEN_DEG);

  Firebase.RTDB.setBool(&fbdo,
                         "/status/feeding",
                         true);

  Serial.println("[FEED] START");
}

void stopFeeding() {

  isFeeding = false;

  servoKatup.write(SERVO_CLOSE_DEG);

  Firebase.RTDB.setBool(&fbdo,
                         "/status/feeding",
                         false);

  Serial.println("[FEED] STOP");
}

// ======================================================
// WATERING
// ======================================================

void startWatering(float target) {

  isWatering = true;

  waterTarget = target;

  digitalWrite(PIN_RELAY, LOW);

  Firebase.RTDB.setBool(&fbdo,
                         "/status/watering",
                         true);

  Serial.println("[WATER] START");
}

void stopWatering() {

  isWatering = false;

  digitalWrite(PIN_RELAY, HIGH);

  Firebase.RTDB.setBool(&fbdo,
                         "/status/watering",
                         false);

  Serial.println("[WATER] STOP");
}

// ======================================================
// STREAM CALLBACK
// ======================================================

void streamCallback(FirebaseStream data) {

  String path = data.dataPath();

  Serial.print("[STREAM] ");

  Serial.println(path);

  if (path == "/manual_feed") {

    if (data.boolData()) {

      startFeeding(feedWeight + 200);

      Firebase.RTDB.setBool(
        &fbdo,
        "/control/manual_feed",
        false
      );
    }
  }

  if (path == "/manual_water") {

    if (data.boolData()) {

      startWatering(waterWeight + 500);

      Firebase.RTDB.setBool(
        &fbdo,
        "/control/manual_water",
        false
      );
    }
  }
}

// ======================================================
// STREAM TIMEOUT
// ======================================================

void streamTimeoutCallback(bool timeout) {

  if (timeout) {

    Serial.println("[STREAM] TIMEOUT");
  }
}