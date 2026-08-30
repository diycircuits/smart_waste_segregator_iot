/*
 * -----------------------------------------------------------------------
 * Project Name: IoT Based Solid Waste Segregator (Phase III)
 * Author: Rahul Warade (DIY Circuits)
 * Feature Added: Manual Ultrasonic Function, Percentage Mapping, Versioning
 * -----------------------------------------------------------------------
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>

// Version Control
const String VERSION = "V3.1";

// WiFi & MQTT Config
const char* ssid = "Airtel_Zerotouch";
const char* password = "Airtel@123";
const char* mqtt_host = "dd4770b26a7d4a7291371cea6d74c060.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;
const char* mqtt_user = "admin";
const char* mqtt_pass = "Pass@123";

// Pin Definitions
const int pinGate = 13;
const int pinS1Plastic = 12, pinS2Metal = 14, pinS3Wet = 27;
const int irMainGate = 32, sensorMetal = 34, sensorRain = 35;
const int irPlastic = 33, irMetal = 25, irWet = 26;

// Ultrasonic Manual Pins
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

// Global Variables
String wasteType = "NONE";
bool metalMemory = false;
int PUSH_POS = 0, HOME_POS = 140, servoSpeed = 15;

// --- Manual Sensor Function (As requested) ---
float readSensor(int echoPin) {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(3);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long duration = pulseIn(echoPin, HIGH, 30000);
  if (duration == 0) return -1;
  return (duration * 0.034 / 2);
}

void setup() {
  Serial.begin(115200);
  Serial.println("DIY CIRCUITS SMART BIN " + VERSION);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) Serial.println("OLED Failed");

  // Boot Screen with Version
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(20, 10);
  display.println("DIY CIRCUITS");
  display.setTextSize(2);
  display.setCursor(10, 25);
  display.println("SMART BIN");
  display.setTextSize(1);
  display.setCursor(35, 50);
  display.print("Version: "); display.println(VERSION);
  display.display();
  delay(3000);

  updateDisplay("BOOTING", "CONNECTING");
  setup_wifi();
  client.setServer(mqtt_host, mqtt_port);
  espClient.setInsecure();

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_METAL, INPUT); pinMode(ECHO_WET, INPUT);
  pinMode(ECHO_PLASTIC, INPUT); pinMode(ECHO_DRY, INPUT);
  pinMode(irMainGate, INPUT); pinMode(sensorMetal, INPUT); pinMode(sensorRain, INPUT);
  pinMode(irPlastic, INPUT); pinMode(irMetal, INPUT); pinMode(irWet, INPUT);

  gateServo.attach(pinGate);
  sPlastic.attach(pinS1Plastic); sMetal.attach(pinS2Metal); sWet.attach(pinS3Wet);
  
  resetServos();
  updateDisplay("SYSTEM", "READY");
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  // Metal Detection Memory
  if (digitalRead(sensorMetal) == HIGH) {
    if (!metalMemory) {
      Serial.println("Metal Detected");
      metalMemory = true;
    }
  }

  // Object Entry Processing
  if (digitalRead(irMainGate) == LOW) {
    updateDisplay("OBJECT", "ANALYZING");
    client.publish("smartbin/action", "ANALYZING");
    delay(1500);

    int rainVal = analogRead(sensorRain);
    if (metalMemory) wasteType = "METAL";
    else if (rainVal < 2800) wasteType = "WET";
    else wasteType = "PLASTIC";

    updateDisplay("TYPE", wasteType);
    client.publish("smartbin/waste_type", wasteType.c_str());

    gateServo.write(90);
    delay(1500);
    gateServo.write(0);
    metalMemory = false;
    client.publish("smartbin/action", "ON CONVEYOR");
  }

  // Sorting Logic calls
  checkAndSort(irMetal, sMetal, "METAL");
  checkAndSort(irWet, sWet, "WET");
  checkAndSort(irPlastic, sPlastic, "PLASTIC");

  // Bin Monitoring (Every 4 seconds)
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate > 4000) {
    readBinLevels();
    lastUpdate = millis();
  }
}

void readBinLevels() {
  float metal = readSensor(ECHO_METAL); delay(100);
  float wet = readSensor(ECHO_WET); delay(100);
  float plastic = readSensor(ECHO_PLASTIC); delay(100);
  float dry = readSensor(ECHO_DRY); delay(100);

  // Percentage Mapping (Bins 1-3 = 16cm, Dry Bin = 24cm)
  int pM = (metal <= 0) ? 0 : map(constrain(metal, 2, 16), 2, 16, 100, 0);
  int pW = (wet <= 0) ? 0 : map(constrain(wet, 2, 16), 2, 16, 100, 0);
  int pP = (plastic <= 0) ? 0 : map(constrain(plastic, 2, 16), 2, 16, 100, 0);
  int pD = (dry <= 0) ? 0 : map(constrain(dry, 2, 24), 2, 24, 100, 0);

  client.publish("smartbin/bin/metal", String(pM).c_str());
  client.publish("smartbin/bin/wet", String(pW).c_str());
  client.publish("smartbin/bin/plastic", String(pP).c_str());
  client.publish("smartbin/bin/dry", String(pD).c_str());

  Serial.printf("Bins Percent -> M:%d%% W:%d%% P:%d%% D:%d%%\n", pM, pW, pP, pD);
}

void checkAndSort(int irPin, Servo &s, String type) {
  if (wasteType == type && digitalRead(irPin) == LOW) {
    delay(500);
    if (digitalRead(irPin) == LOW) {
      updateDisplay("SORTING", type);
      client.publish("smartbin/action", ("PUSHING " + type).c_str());
      for (int i = 0; i < 2; i++) {
        smoothMove(s, HOME_POS, PUSH_POS); delay(200);
        smoothMove(s, PUSH_POS, HOME_POS); delay(200);
      }
      wasteType = "NONE";
      updateDisplay("READY", "WAITING");
      client.publish("smartbin/action", "READY");
    }
  }
}

void smoothMove(Servo &s, int startPos, int endPos) {
  if (startPos < endPos) {
    for (int pos = startPos; pos <= endPos; pos++) { s.write(pos); delay(servoSpeed); }
  } else {
    for (int pos = startPos; pos >= endPos; pos--) { s.write(pos); delay(servoSpeed); }
  }
}

void resetServos() {
  gateServo.write(0);
  sPlastic.write(HOME_POS); sMetal.write(HOME_POS); sWet.write(HOME_POS);
}

void setup_wifi() {
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("Connected");
}

void reconnect() {
  while (!client.connected()) {
    if (client.connect("ESP32_Rahul_Final", mqtt_user, mqtt_pass)) {
      client.publish("smartbin/system", "ONLINE");
      client.subscribe("smartbin/#");
    } else { delay(5000); }
  }
}

void updateDisplay(String header, String message) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0); display.print("DIY CIRCUITS");
  display.setCursor(95, 0); display.print(VERSION);
  display.drawLine(0, 10, 128, 10, WHITE);
  display.setCursor(0, 18); display.println(header);
  display.setTextSize(2);
  display.setCursor(0, 38); display.println(message);
  display.display();
}