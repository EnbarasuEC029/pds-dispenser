#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include "HX711.h"
#include <Servo.h>
#include <SPI.h>
#include <MFRC522.h>  // RFID library

/*********** USER CONFIG ***********/
const char* WIFI_SSID = "ENB";
const char* WIFI_PASS = "111222333";

// HX711 pins (as per your last message)
const int HX711_DOUT = D2;  // GPIO4
const int HX711_SCK  = D1;  // GPIO5

// Servo - avoid D0 (GPIO16). Use D8 (GPIO15) or D5 etc.
const int SERVO_PIN = D0;        // recommended
const int SERVO_OPEN_ANGLE = 180;
const int SERVO_CLOSED_ANGLE = 0;
int currentServoAngle = -1;

// RFID pins (RC522)
#define SS_PIN D4   // SDA (chip select)
#define RST_PIN D3  // RST
MFRC522 rfid(SS_PIN, RST_PIN);

// Load cell calibration
float CALIBRATION_FACTOR = 135.0;   // adjust for your load cell
const int AVERAGE_READS = 5;
const int TOLERANCE_GRAMS = 5;
const unsigned long STABLE_TIME_MS = 1000; // 1s stable
const unsigned long MAX_DISPENSE_TIME_MS = 60000; // 60s failsafe

HX711 scale;
Servo gate;
ESP8266WebServer server(80);

// Runtime state
volatile long targetGrams = 0;
volatile bool dispensing = false;
unsigned long reachedSince = 0;
unsigned long dispenseStartTime = 0;

void setCORS() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

float readGramsSmoothed() {
  // HX711.get_units(n) already averages n reads; we still wrap it for clarity
  return scale.get_units(AVERAGE_READS);
}

void openGate() {
  if (currentServoAngle != SERVO_OPEN_ANGLE) {
    gate.write(SERVO_OPEN_ANGLE);
    currentServoAngle = SERVO_OPEN_ANGLE;
    Serial.println("Gate opened");
  }
}

void closeGate() {
  if (currentServoAngle != SERVO_CLOSED_ANGLE) {
    gate.write(SERVO_CLOSED_ANGLE);
    currentServoAngle = SERVO_CLOSED_ANGLE;
    Serial.println("Gate closed");
  }
}

void handleRoot() {
  setCORS();
  server.send(200, "text/plain", "Smart PDS Dispenser is running.");
}

void handleSetWeight() {
  setCORS();
  if (!server.hasArg("g")) {
    server.send(400, "text/plain", "Missing 'g' (grams)");
    return;
  }
  long g = server.arg("g").toInt();
  if (g <= 0) {
    server.send(400, "text/plain", "Invalid grams");
    return;
  }
  targetGrams = g;
  dispensing = true;
  reachedSince = 0;
  dispenseStartTime = millis();
  openGate();
  server.send(200, "text/plain", "Target set to " + String(targetGrams) + " g. Dispensing started.");
  Serial.println("Web: Target set to " + String(targetGrams) + " g. Dispensing started.");
}

void handleStop() {
  setCORS();
  dispensing = false;
  targetGrams = 0;
  reachedSince = 0;
  dispenseStartTime = 0;
  closeGate();
  server.send(200, "text/plain", "Stopped. Servo closed.");
  Serial.println("Web: Stopped by request.");
}

void handleStatus() {
  setCORS();
  float cur = readGramsSmoothed();
  String json = String("{\"current_grams\":") + String(cur, 1)
               + ",\"target_grams\":" + String(targetGrams)
               + ",\"dispensing\":" + (dispensing ? "true" : "false") + "}";
  server.send(200, "application/json", json);
}

void handleOptions() {
  setCORS();
  server.send(204);
}

void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println("Smart PDS Dispenser Starting...");

  // Servo init
  gate.attach(SERVO_PIN);
  closeGate();

  // Load cell init
  scale.begin(HX711_DOUT, HX711_SCK);
  delay(500);
  scale.set_scale(CALIBRATION_FACTOR); // set this to your known calibration
  scale.tare();
  Serial.println("HX711 initialized and tared.");

  // WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Connected! IP: ");
  Serial.println(WiFi.localIP());

  // RFID init (SPI)
  SPI.begin();        // Init hardware SPI
  rfid.PCD_Init();    // Init MFRC522
  Serial.println("MFRC522 initialized. Place RFID card near reader...");

  // Web server routes & OPTIONS handlers
  server.on("/", HTTP_GET, handleRoot);
  server.on("/set_weight", HTTP_GET, handleSetWeight);
  server.on("/set_weight", HTTP_OPTIONS, handleOptions);
  server.on("/stop", HTTP_GET, handleStop);
  server.on("/stop", HTTP_OPTIONS, handleOptions);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/status", HTTP_OPTIONS, handleOptions);

  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) handleOptions();
    else { setCORS(); server.send(404, "text/plain", "Not found"); }
  });

  server.begin();
  Serial.println("HTTP server started");
}

void loop() {
  server.handleClient();

  static unsigned long lastRead = 0;
  unsigned long now = millis();

  // run main loop every 300 ms so server handling still frequent
  if (now - lastRead < 300) return;
  lastRead = now;

  float cur = readGramsSmoothed();
  Serial.print("Weight: ");
  Serial.print(cur, 2);
  Serial.print(" g");
  if (dispensing) {
    Serial.print("  (Dispensing, target ");
    Serial.print(targetGrams);
    Serial.print(" g)");
  }
  Serial.println();

  // RFID check (non-blocking)
  if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) {
    // Build UID with leading zeros and uppercase
    String readUID = "";
    for (byte i = 0; i < rfid.uid.size; i++) {
      byte b = rfid.uid.uidByte[i];
      if (b < 0x10) readUID += "0";
      readUID += String(b, HEX);
    }
    readUID.toUpperCase();
    Serial.println("Card UID: " + readUID);

    // Compare authorized UID(s) - change to your tag
    if (readUID == "73AED120") {  // authorized UID (example)
      Serial.println("Access Granted ✅ Starting Dispensing...");
      targetGrams = 250;   // set desired grams on RFID tap
      dispensing = true;
      reachedSince = 0;
      dispenseStartTime = millis();
      openGate();
      delay(1000);
      closeGate();
    } else {
      Serial.println("Access Denied ❌");
    }

    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();
  }

  // Dispensing logic
  if (dispensing && targetGrams > 0) {
    // If weight >= target - tolerance -> possibly done
    if (cur >= (targetGrams - TOLERANCE_GRAMS)) {
      if (reachedSince == 0) {
        reachedSince = now; // start stable timer
        Serial.println("Reached threshold — waiting for stable time...");
      } else if (now - reachedSince >= STABLE_TIME_MS) {
        // Stable at or above target
        closeGate();
        dispensing = false;
        Serial.println("Target reached (≈" + String(targetGrams) + " g). Servo closed ✅");
        // reset
        targetGrams = 0;
        reachedSince = 0;
        dispenseStartTime = 0;
      }
    } else {
      // Still below target
      openGate();
      reachedSince = 0;
    }

    // Failsafe: if dispensing goes too long, stop
    if (dispenseStartTime != 0 && (now - dispenseStartTime) > MAX_DISPENSE_TIME_MS) {
      closeGate();
      dispensing = false;
      Serial.println("Failsafe: Max dispense time reached. Stopping.");
      targetGrams = 0;
      reachedSince = 0;
      dispenseStartTime = 0;
    }
  }
}