/*
 * -----------------------------------------------------------------------
 * Project Name: IoT Smart Waste Segregator (V3.3)
 * Author: Rahul Warade (DIY Circuits)
 * Changes: Removed Branding, Fixed Display, High-Speed Detection Latch
 * -----------------------------------------------------------------------
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>

// WiFi & MQTT
const char* ssid = "Airtel_Zerotouch";
const char* password = "Airtel@123";
const char* mqtt_host = "dd4770b26a7d4a7291371cea6d74c060.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;
const char* mqtt_user = "admin";
const char* mqtt_pass = "Pass@123";

// Pins
const int pinGate = 13, pinS1Plastic = 12, pinS2Metal = 14, pinS3Wet = 27;
const int irMainGate = 32, sensorMetal = 34, sensorRain = 35;
const int irPlastic = 33, irMetal = 25, irWet = 26;

#define TRIG_PIN 5
#define ECHO_METAL 19
#define ECHO_WET 23
#define ECHO_PLASTIC 18
#define ECHO_DRY 17

// Objects
WiFiClientSecure espClient;
PubSubClient client(espClient);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
Servo gateServo, sPlastic, sMetal, sWet;

// Variables
String wasteType = "NONE";
bool metalMemory = false;
int PUSH_POS = 0, HOME_POS = 140, servoSpeed = 10;

// High-Speed Flags
bool pTrig = false, mTrig = false, wTrig = false;

// --- Manual Sensor Function ---
float readSensor(int echoPin) {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long duration = pulseIn(echoPin, HIGH, 25000); 
  if (duration == 0) return -1;
  return (duration * 0.034 / 2);
}

void setup() {
  Serial.begin(115200);

  // OLED Reset & Init
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("Display Fail");
  }
  display.clearDisplay();
  display.display(); 

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_METAL, INPUT); pinMode(ECHO_WET, INPUT);
  pinMode(ECHO_PLASTIC, INPUT); pinMode(ECHO_DRY, INPUT);
  pinMode(irMainGate, INPUT); pinMode(sensorMetal, INPUT); pinMode(sensorRain, INPUT);
  
  // High speed detection pins
  pinMode(irPlastic, INPUT_PULLUP); 
  pinMode(irMetal, INPUT_PULLUP); 
  pinMode(irWet, INPUT_PULLUP);

  setup_wifi();
  client.setServer(mqtt_host, mqtt_port);
  espClient.setInsecure();

  gateServo.attach(pinGate);
  sPlastic.attach(pinS1Plastic); sMetal.attach(pinS2Metal); sWet.attach(pinS3Wet);
  
  resetServos();
  updateDisplay("SYSTEM", "ONLINE");
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  // 1. Instant Detection (Conveyor Tracking)
  if (wasteType == "PLASTIC" && digitalRead(irPlastic) == LOW) pTrig = true;
  if (wasteType == "METAL" && digitalRead(irMetal) == LOW) mTrig = true;
  if (wasteType == "WET" && digitalRead(irWet) == LOW) wTrig = true;

  // 2. Sorting Logic
  if (pTrig) { doPush(sPlastic, "PLASTIC"); pTrig = false; }
  if (mTrig) { doPush(sMetal, "METAL"); mTrig = false; }
  if (wTrig) { doPush(sWet, "WET"); wTrig = false; }

  // 3. Entry Sensor
  if (digitalRead(sensorMetal) == HIGH) metalMemory = true;

  if (digitalRead(irMainGate) == LOW) {
    updateDisplay("ANALYZING", "PLEASE WAIT");
    delay(1000);
    int rain = analogRead(sensorRain);
    if (metalMemory) wasteType = "METAL";
    else if (rain < 2800) wasteType = "WET";
    else wasteType = "PLASTIC";

    updateDisplay("TYPE", wasteType);
    client.publish("smartbin/waste_type", wasteType.c_str());

    gateServo.write(90); delay(1000); gateServo.write(0);
    metalMemory = false;
  }

  // 4. Bin Levels
  static unsigned long timer = 0;
  if (millis() - timer > 5000) {
    readLevels();
    timer = millis();
  }
}

void doPush(Servo &s, String t) {
  updateDisplay("SORTING", t);
  client.publish("smartbin/action", ("PUSHING " + t).c_str());
  
  // Fast Smooth Move
  if (HOME_POS > PUSH_POS) {
    for (int i = HOME_POS; i >= PUSH_POS; i -= 3) { s.write(i); delay(servoSpeed); }
    delay(100);
    for (int i = PUSH_POS; i <= HOME_POS; i += 3) { s.write(i); delay(servoSpeed); }
  }
  
  wasteType = "NONE";
  updateDisplay("STATUS", "READY");
}

void readLevels() {
  float m = readSensor(ECHO_METAL); delay(50);
  float w = readSensor(ECHO_WET); delay(50);
  float p = readSensor(ECHO_PLASTIC); delay(50);
  float d = readSensor(ECHO_DRY); delay(50);

  int pM = (m <= 0) ? 0 : map(constrain(m, 2, 16), 2, 16, 100, 0);
  int pW = (w <= 0) ? 0 : map(constrain(w, 2, 16), 2, 16, 100, 0);
  int pP = (p <= 0) ? 0 : map(constrain(p, 2, 16), 2, 16, 100, 0);
  int pD = (d <= 0) ? 0 : map(constrain(d, 2, 24), 2, 24, 100, 0);

  client.publish("smartbin/bin/metal", String(pM).c_str());
  client.publish("smartbin/bin/wet", String(pW).c_str());
  client.publish("smartbin/bin/plastic", String(pP).c_str());
  client.publish("smartbin/bin/dry", String(pD).c_str());
}

void resetServos() {
  gateServo.write(0);
  sPlastic.write(HOME_POS); sMetal.write(HOME_POS); sWet.write(HOME_POS);
}

void setup_wifi() {
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); }
}

void reconnect() {
  while (!client.connected()) {
    if (client.connect("ESP32_Bin_Rahul", mqtt_user, mqtt_pass)) {
      client.subscribe("smartbin/#");
    } else delay(5000);
  }
}

void updateDisplay(String h, String m) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  
  // Header
  display.setTextSize(1);
  display.setCursor(0, 5);
  display.print(h);
  
  display.drawLine(0, 15, 128, 15, WHITE);
  
  // Main Message
  display.setTextSize(2);
  display.setCursor(0, 30);
  display.print(m);
  
  display.display();
}