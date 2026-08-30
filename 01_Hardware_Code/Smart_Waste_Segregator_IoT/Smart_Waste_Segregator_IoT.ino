/*
 * -----------------------------------------------------------------------
 * Project Name: IoT Based Solid Waste Segregator (Phase II)
 * Author: Rahul Warade (DIY Circuits)
 * Description: Automatic detection and sorting of Metal, Wet, and Plastic 
 * waste using ESP32, Stepper, Servos, and HiveMQ Cloud.
 * YouTube Channel: Rahul Warade Vlogs / DIY Circuits
 * Location: Nagpur, Maharashtra
 * Date: February 2026
 * -----------------------------------------------------------------------
 */
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#include <Stepper.h>
#include <NewPing.h>

// --- HiveMQTT & WiFi Credentials ---
const char* ssid         = "Airtel_Zerotouch";
const char* password     = "Airtel@123";
const char* mqtt_host    = "dd4770b26a7d4a7291371cea6d74c060.s1.eu.hivemq.cloud";
const int   mqtt_port    = 8883;
const char* mqtt_user    = "admin";
const char* mqtt_pass    = "Pass@123";

// --- MQTT Topics ---
const char* topic_status  = "smartbin/system";
const char* topic_waste   = "smartbin/waste_type";
const char* topic_bin     = "smartbin/bin_level";
const char* topic_action  = "smartbin/action";

WiFiClientSecure espClient;
PubSubClient client(espClient);

// --- OLED & Hardware ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

const int stepsPerRev = 2048;
Stepper conveyor(stepsPerRev, 16, 14, 12, 27); 

#define TRIGGER_PIN  17
#define ECHO_PIN     18
#define MAX_DISTANCE 7 
NewPing sonar(TRIGGER_PIN, ECHO_PIN, MAX_DISTANCE);

Servo mainGate, s1Plastic, s2Metal, s3Wet;
const int pinGate = 13, pinS1 = 15, pinS2 = 2, pinS3 = 4;
const int irBox = 35, sensorMetal = 34, sensorRain = 32, ir1P = 33, ir2M = 25, ir3W = 26;

// Logic Variables
String wasteType = "NONE";
String binStatus = "100%";
bool isMetalDetected = false;

// --- Functions ---

void setup_wifi() {
  Serial.println();
  Serial.print("Connecting to WiFi: "); Serial.println(ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");
  espClient.setInsecure(); 
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Attempting MQTT connection...");
    if (client.connect("ESP32_Rahul_SmartBin", mqtt_user, mqtt_pass)) {
      Serial.println("Connected to HiveMQ!");
      client.publish(topic_status, "ONLINE");
    } else {
      Serial.print("Failed, rc="); Serial.print(client.state());
      Serial.println(" Retrying in 5 seconds...");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("--- DIY CIRCUITS: SMART BIN SYSTEM STARTING ---");
  
  setup_wifi();
  client.setServer(mqtt_host, mqtt_port);

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) Serial.println("OLED Failed");
  display.clearDisplay();
  display.setTextColor(WHITE);

  mainGate.attach(pinGate); s1Plastic.attach(pinS1); s2Metal.attach(pinS2); s3Wet.attach(pinS3);
  mainGate.write(100); s1Plastic.write(90); s2Metal.write(90); s3Wet.write(90);

  pinMode(irBox, INPUT); pinMode(sensorMetal, INPUT); pinMode(sensorRain, INPUT);
  pinMode(ir1P, INPUT); pinMode(ir2M, INPUT); pinMode(ir3W, INPUT);
  
  conveyor.setSpeed(12);
  Serial.println("System Initialized. Waiting for waste...");
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  conveyor.step(5); 

  // 1. BIN MONITORING
  static unsigned long lastPing = 0;
  if (millis() - lastPing > 1000) {
    int distance = sonar.ping_cm();
    String oldBin = binStatus;
    if (distance == 0 || distance > 6) binStatus = "100%";
    else if (distance >= 4) binStatus = "50%";
    else if (distance >= 2) binStatus = "25%";
    else binStatus = "FULL";
    
    if(oldBin != binStatus) {
      Serial.print("Dustbin Level Changed: "); Serial.println(binStatus);
      client.publish(topic_bin, binStatus.c_str());
    }
    lastPing = millis();
  }

  // 2. METAL SENSOR CHECK
  if (digitalRead(sensorMetal) == HIGH) {
    if(!isMetalDetected) Serial.println("Sensing: METAL DETECTED by Top Sensor!");
    isMetalDetected = true;
  }

  // 3. MAIN BOX ENTRY
  if (digitalRead(irBox) == LOW) {
    Serial.println("Box IR Triggered. Analyzing waste type...");
    client.publish(topic_action, "ANALYZING");
    updateDisplay("OBJECT", "ANALYZING");
    
    delay(1000); 
    int rainVal = analogRead(sensorRain);
    
    if (isMetalDetected) wasteType = "METAL";
    else if (rainVal < 3000) wasteType = "WET";
    else wasteType = "PLASTIC";

    Serial.print("Classification Result: "); Serial.println(wasteType);
    client.publish(topic_waste, wasteType.c_str());
    updateDisplay("TYPE:", wasteType);
    
    Serial.println("Opening Main Gate...");
    smoothMove(mainGate, 100, 180, 8); 
    delay(1500); 
    Serial.println("Closing Main Gate.");
    smoothMove(mainGate, 180, 100, 8);
    
    isMetalDetected = false; 
    client.publish(topic_action, "ON CONVEYOR");
  }

  // 4. SORTING PROCESS
  handleSorting(wasteType);
}

void handleSorting(String type) {
  int targetIR = -1; Servo* targetServo = nullptr; String name = "";
  if (type == "PLASTIC") { targetIR = ir1P; targetServo = &s1Plastic; name = "PLASTIC"; }
  else if (type == "METAL") { targetIR = ir2M; targetServo = &s2Metal; name = "METAL"; }
  else if (type == "WET") { targetIR = ir3W; targetServo = &s3Wet; name = "WET"; }

  if (targetIR != -1 && digitalRead(targetIR) == LOW) {
    Serial.print(name); Serial.println(" reached sorting gate. Waiting for it to pass...");
    client.publish(topic_action, (name + " passing...").c_str());
    
    while(digitalRead(targetIR) == LOW) { conveyor.step(3); }

    // Stability Check
    unsigned long clearStartTime = millis();
    bool confirmedClear = false;
    while (!confirmedClear) {
      conveyor.step(2);
      if (digitalRead(targetIR) == LOW) {
        clearStartTime = millis();
        Serial.println("Sensor fluctuation detected, resetting timer.");
      }
      if (millis() - clearStartTime > 400) confirmedClear = true;
    }
    
    Serial.print("Clearance Confirmed. Multi-Pushing "); Serial.println(name);
    executeMultiPushSort(*targetServo, name);
    wasteType = "NONE"; 
    client.publish(topic_action, "READY");
    updateDisplay("READY", "WAITING...");
  }
}

void executeMultiPushSort(Servo &s, String name) {
  client.publish(topic_action, ("PUSHING " + name).c_str());
  updateDisplay("PUSHING", name);
  for (int i = 0; i < 3; i++) {
    Serial.print("Push "); Serial.println(i+1);
    s.write(20); delay(300);
    s.write(90); delay(200);
  }
  Serial.println("Sorting Completed.");
}

void smoothMove(Servo &s, int start, int end, int d) {
  if (start < end) { for (int p = start; p <= end; p += 2) { s.write(p); delay(d); } }
  else { for (int p = start; p >= end; p -= 2) { s.write(p); delay(d); } }
}

void updateDisplay(String head, String msg) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(85, 0); display.print("BIN:" + binStatus);
  display.setCursor(0, 10); display.println(head);
  display.setCursor(0, 35); display.setTextSize(2); display.println(msg);
  display.display();
}