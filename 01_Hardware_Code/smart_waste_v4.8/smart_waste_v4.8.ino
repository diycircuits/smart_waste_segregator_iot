/*
 * -----------------------------------------------------------------------
 * Project: IoT Smart Waste Segregator (V4.8 - Master)
 * Features: Priority Sensing, Timed Servo Push, High-Speed Interrupts
 * Author: Rahul Warade (DIY CIRCUITS, Nagpur)
 * -----------------------------------------------------------------------
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>

// --- Configuration ---
const char* ssid = "Airtel_Zerotouch";
const char* password = "Airtel@123";
const char* mqtt_host = "dd4770b26a7d4a7291371cea6d74c060.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;
const char* mqtt_user = "admin";
const char* mqtt_pass = "Pass@123";

// Pins
const int pinGate = 13, pinS1Plastic = 12, pinS2Metal = 14, pinS3Wet = 27;
const int irMainGate = 32, sensorMetal = 34, sensorRain = 35, touchPin = 4;
const int irPlastic = 33, irMetal = 25, irWet = 26;

// Timing & Servo Config
const int PUSH_DELAY = 450; // Milliseconds to wait before servo push
int HOME_POS = 140, PUSH_POS = 0, servoSpeed = 6;

WiFiClientSecure espClient;
PubSubClient client(espClient);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
Servo gateServo, sPlastic, sMetal, sWet;

String wasteType = "NONE";
volatile bool plasticTrig = false, metalTrig = false, wetTrig = false;

// --- Interrupts for Fast Sorter Tracking ---
void IRAM_ATTR isrPlastic() { if(wasteType == "PLASTIC") plasticTrig = true; }
void IRAM_ATTR isrMetal()   { if(wasteType == "METAL")   metalTrig   = true; }
void IRAM_ATTR isrWet()     { if(wasteType == "WET")     wetTrig     = true; }

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  
  if(display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    display.clearDisplay();
    display.display();
  }

  // Pin Modes
  pinMode(irMainGate, INPUT); 
  pinMode(sensorMetal, INPUT); 
  pinMode(sensorRain, INPUT);
  pinMode(irPlastic, INPUT_PULLUP); 
  pinMode(irMetal, INPUT_PULLUP); 
  pinMode(irWet, INPUT_PULLUP);

  // Attach Interrupts
  attachInterrupt(digitalPinToInterrupt(irPlastic), isrPlastic, FALLING);
  attachInterrupt(digitalPinToInterrupt(irMetal), isrMetal, FALLING);
  attachInterrupt(digitalPinToInterrupt(irWet), isrWet, FALLING);

  // WiFi & MQTT
  WiFi.begin(ssid, password);
  client.setServer(mqtt_host, mqtt_port);
  espClient.setInsecure();

  // Servos
  gateServo.attach(pinGate); 
  sPlastic.attach(pinS1Plastic); 
  sMetal.attach(pinS2Metal); 
  sWet.attach(pinS3Wet);
  
  resetServos();
  updateDisplay("SYSTEM", "READY");
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  // --- SENSOR READING ---
  int mStatus = digitalRead(sensorMetal); // HIGH if metal
  int tValue  = touchRead(touchPin);     // Lower if plastic
  int rValue  = analogRead(sensorRain);   // Lower if wet
  int gStatus = digitalRead(irMainGate);  // LOW if object present

  bool triggerDoor = false;

  // --- PRIORITY LOGIC ---
  if (mStatus == HIGH) {
    wasteType = "METAL";
    triggerDoor = true;
  }
  else if (tValue < 60) { // Sensitivity for Plastic
    wasteType = "PLASTIC";
    triggerDoor = true;
  }
  else if (rValue < 3000) { // Sensitivity for Wet
    wasteType = "WET";
    triggerDoor = true;
  }
  else if (gStatus == LOW) { // If no other sensor, but IR gate sees it
    wasteType = "DRY";
    triggerDoor = true;
  }

  // --- DOOR ACTION ---
  if (triggerDoor) {
    Serial.print(">>> ACTION: "); Serial.println(wasteType);
    updateDisplay("DETECTED", wasteType);
    client.publish("smartbin/waste_type", wasteType.c_str());

    // Reset Sorter Flags
    plasticTrig = false; metalTrig = false; wetTrig = false;

    gateServo.write(90); 
    delay(3000); // 3 Sec for dropping
    gateServo.write(0);
    
    updateDisplay("ON BELT", wasteType);
  }

  // --- CONVEYOR PUSHING (With Timing Delay) ---
  if (plasticTrig) { delay(PUSH_DELAY); doPush(sPlastic, "PLASTIC"); plasticTrig = false; }
  if (metalTrig)   { delay(PUSH_DELAY); doPush(sMetal, "METAL");   metalTrig = false; }
  if (wetTrig)     { delay(PUSH_DELAY); doPush(sWet, "WET");       wetTrig = false; }

  // --- DEBUG DASHBOARD (Every 1 second) ---
  static unsigned long lastD = 0;
  if (millis() - lastD > 1000) {
    Serial.printf("LIVE -> Metal:%d | Touch:%d | Rain:%d | Gate:%d | Type:%s\n", mStatus, tValue, rValue, gStatus, wasteType.c_str());
    lastD = millis();
  }
}

void doPush(Servo &s, String t) {
  Serial.println("Pushing object: " + t);
  updateDisplay("PUSHING", t);
  for (int i = HOME_POS; i >= PUSH_POS; i -= 8) { s.write(i); delay(servoSpeed); }
  delay(200);
  for (int i = PUSH_POS; i <= HOME_POS; i += 8) { s.write(i); delay(servoSpeed); }
  wasteType = "NONE";
  updateDisplay("STATUS", "READY");
}

void resetServos() {
  gateServo.write(0);
  sPlastic.write(HOME_POS);
  sMetal.write(HOME_POS);
  sWet.write(HOME_POS);
}

void reconnect() {
  if (WiFi.status() == WL_CONNECTED && !client.connected()) {
    client.connect("ESP32_Bin_Rahul", mqtt_user, mqtt_pass);
  }
}

void updateDisplay(String h, String m) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1); display.setCursor(0, 5); display.print(h);
  display.drawLine(0, 15, 128, 15, WHITE);
  display.setTextSize(2); display.setCursor(0, 30); display.print(m);
  display.display();
}