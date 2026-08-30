/*
 * -----------------------------------------------------------------------
 * Project Name: IoT Based Solid Waste Segregator
 * Author: Rahul Warade (DIY Circuits)
 * Feature Added: Smooth Servo Motion (Slow Push)
 * -----------------------------------------------------------------------
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#include <NewPing.h>

// WIFI
const char* ssid = "Airtel_Zerotouch";
const char* password = "Airtel@123";

// MQTT
const char* mqtt_host = "dd4770b26a7d4a7291371cea6d74c060.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;
const char* mqtt_user = "admin";
const char* mqtt_pass = "Pass@123";

// Servo Pins
const int pinGate = 13;
const int pinS1Plastic = 12;
const int pinS2Metal = 14;
const int pinS3Wet = 27;

// Sensors
const int irMainGate = 32;
const int sensorMetal = 34;
const int sensorRain = 35;

const int irPlastic = 33;
const int irMetal = 25;
const int irWet = 26;

// Ultrasonic
#define TRIG_PIN 5

NewPing sonarM(TRIG_PIN, 18, 20);
NewPing sonarW(TRIG_PIN, 19, 20);
NewPing sonarP(TRIG_PIN, 23, 20);
NewPing sonarG(TRIG_PIN, 17, 20);

// Objects
WiFiClientSecure espClient;
PubSubClient client(espClient);

Adafruit_SSD1306 display(128, 64, &Wire, -1);

Servo gateServo;
Servo sPlastic;
Servo sMetal;
Servo sWet;

// Variables
String wasteType = "NONE";
bool metalMemory = false;

int mLevel, wLevel, pLevel, gLevel;

// Servo Positions
int PUSH_POS = 0;
int HOME_POS = 140;

// Speed Control
int servoSpeed = 15;   // Increase = slower movement

void setup() {

  Serial.begin(115200);
  Serial.println("DIY CIRCUITS SMART BIN");

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED Failed");
  }

  display.clearDisplay();
  display.setTextColor(WHITE);

  updateDisplay("BOOTING", "CONNECTING");

  setup_wifi();

  client.setServer(mqtt_host, mqtt_port);
  espClient.setInsecure();

  pinMode(irMainGate, INPUT);
  pinMode(sensorMetal, INPUT);
  pinMode(sensorRain, INPUT);

  pinMode(irPlastic, INPUT);
  pinMode(irMetal, INPUT);
  pinMode(irWet, INPUT);

  gateServo.attach(pinGate);
  sPlastic.attach(pinS1Plastic);
  sMetal.attach(pinS2Metal);
  sWet.attach(pinS3Wet);

  resetServos();

  updateDisplay("SYSTEM", "READY");

  Serial.println("SYSTEM READY");
}

void loop() {

  if (!client.connected()) reconnect();
  client.loop();

  // Metal Detection
  if (digitalRead(sensorMetal) == HIGH) {

    if (!metalMemory) {
      Serial.println("Metal Detected");
      metalMemory = true;
    }
  }

  // Object Entry
  if (digitalRead(irMainGate) == LOW) {

    Serial.println("Object Entered");

    updateDisplay("OBJECT", "ANALYZING");
    client.publish("smartbin/action", "ANALYZING");

    delay(1500);

    int rainVal = analogRead(sensorRain);

    Serial.print("Rain Value: ");
    Serial.println(rainVal);

    if (metalMemory) {
      wasteType = "METAL";
    }
    else if (rainVal < 2800) {
      wasteType = "WET";
    }
    else {
      wasteType = "PLASTIC";
    }

    Serial.print("Detected: ");
    Serial.println(wasteType);

    updateDisplay("TYPE", wasteType);

    client.publish("smartbin/waste_type", wasteType.c_str());

    Serial.println("Opening Gate");

    gateServo.write(90);
    delay(1500);
    gateServo.write(0);

    metalMemory = false;

    client.publish("smartbin/action", "ON CONVEYOR");
  }

  // Sorting
  checkAndSort(irMetal, sMetal, "METAL");
  checkAndSort(irWet, sWet, "WET");
  checkAndSort(irPlastic, sPlastic, "PLASTIC");

  // Bin Monitoring
  static unsigned long lastUpdate = 0;

  if (millis() - lastUpdate > 4000) {

    readBinLevels();

    lastUpdate = millis();
  }
}

// Smooth Servo Movement
void smoothMove(Servo &s, int startPos, int endPos) {

  if (startPos < endPos) {

    for (int pos = startPos; pos <= endPos; pos++) {
      s.write(pos);
      delay(servoSpeed);
    }

  } else {

    for (int pos = startPos; pos >= endPos; pos--) {
      s.write(pos);
      delay(servoSpeed);
    }
  }
}

// Sorting Logic
void checkAndSort(int irPin, Servo &s, String type) {

  if (wasteType == type && digitalRead(irPin) == LOW) {

    Serial.print(type);
    Serial.println(" Reached Sorting");

    delay(500);

    if (digitalRead(irPin) == LOW) {

      updateDisplay("SORTING", type);

      client.publish("smartbin/action", ("PUSHING " + type).c_str());

      for (int i = 0; i < 2; i++) {

        smoothMove(s, HOME_POS, PUSH_POS);
        delay(200);

        smoothMove(s, PUSH_POS, HOME_POS);
        delay(200);
      }

      Serial.println("Sorting Done");

      wasteType = "NONE";

      updateDisplay("READY", "WAITING");

      client.publish("smartbin/action", "READY");
    }
  }
}

// Ultrasonic Bin Level
void readBinLevels() {

  mLevel = sonarM.ping_cm();
  wLevel = sonarW.ping_cm();
  pLevel = sonarP.ping_cm();
  gLevel = sonarG.ping_cm();

  Serial.print("Metal:");
  Serial.print(mLevel);

  Serial.print(" Wet:");
  Serial.print(wLevel);

  Serial.print(" Plastic:");
  Serial.print(pLevel);

  Serial.print(" General:");
  Serial.println(gLevel);

  client.publish("smartbin/bin/metal", String(mLevel).c_str());
  client.publish("smartbin/bin/wet", String(wLevel).c_str());
  client.publish("smartbin/bin/plastic", String(pLevel).c_str());
  client.publish("smartbin/bin/general", String(gLevel).c_str());
}

// Reset Servo
void resetServos() {

  gateServo.write(0);

  sPlastic.write(HOME_POS);
  sMetal.write(HOME_POS);
  sWet.write(HOME_POS);
}

// WiFi Setup
void setup_wifi() {

  Serial.print("Connecting WiFi");

  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {

    delay(500);
    Serial.print(".");
  }

  Serial.println("Connected");
}

// MQTT Reconnect
void reconnect() {

  while (!client.connected()) {

    Serial.print("MQTT Connecting");

    if (client.connect("ESP32_Rahul_Final", mqtt_user, mqtt_pass)) {

      Serial.println("Connected");

      client.publish("smartbin/system", "ONLINE");

    } else {

      Serial.println("Retrying");

      delay(5000);
    }
  }
}

// OLED
void updateDisplay(String header, String message) {

  display.clearDisplay();

  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("DIY CIRCUITS");

  display.drawLine(0, 10, 128, 10, WHITE);

  display.setCursor(0, 18);
  display.println(header);

  display.setTextSize(2);
  display.setCursor(0, 38);
  display.println(message);

  display.display();
}