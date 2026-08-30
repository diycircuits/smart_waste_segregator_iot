/*
----------------------------------------------------
PROJECT : IoT Smart Waste Segregator
Controller : ESP32
----------------------------------------------------
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>

const char* ssid = "Airtel_Zerotouch";
const char* password = "Airtel@123";

const char* mqtt_host = "dd4770b26a7d4a7291371cea6d74c060.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;
const char* mqtt_user = "admin";
const char* mqtt_pass = "Pass@123";

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

Adafruit_SSD1306 display(SCREEN_WIDTH,SCREEN_HEIGHT,&Wire,-1);

WiFiClientSecure espClient;
PubSubClient client(espClient);

Servo gateServo;
Servo servoPlastic;
Servo servoMetal;
Servo servoWet;

#define PIN_GATE 13
#define PIN_PLASTIC 12
#define PIN_METAL 14
#define PIN_WET 27

#define SENSOR_METAL 34
#define SENSOR_RAIN 35
#define SENSOR_IR_GATE 32
#define TOUCH_PIN 4

#define IR_PLASTIC 33
#define IR_METAL 25
#define IR_WET 26

#define TRIG_PIN 5
#define ECHO_METAL 19
#define ECHO_WET 23
#define ECHO_PLASTIC 18
#define ECHO_DRY 17

int HOME_POS = 140;
int PUSH_POS = 0;
int servoSpeed = 6;

String wasteType="NONE";

volatile bool plasticTrig=false;
volatile bool metalTrig=false;
volatile bool wetTrig=false;

int countPlastic=0;
int countMetal=0;
int countWet=0;
int countDry=0;

void IRAM_ATTR isrPlastic()
{
 if(wasteType=="PLASTIC") plasticTrig=true;
}

void IRAM_ATTR isrMetal()
{
 if(wasteType=="METAL") metalTrig=true;
}

void IRAM_ATTR isrWet()
{
 if(wasteType=="WET") wetTrig=true;
}

float readSensor(int echoPin)
{
 digitalWrite(TRIG_PIN, LOW);
 delayMicroseconds(3);

 digitalWrite(TRIG_PIN, HIGH);
 delayMicroseconds(10);
 digitalWrite(TRIG_PIN, LOW);

 long duration = pulseIn(echoPin, HIGH, 30000);

 if(duration==0) return 30;

 float distance = duration * 0.034 / 2;

 return distance;
}

void showDisplay(String header,String message)
{
 display.clearDisplay();

 display.setTextColor(WHITE);

 display.setTextSize(1);
 display.setCursor(0,5);
 display.print(header);

 display.drawLine(0,15,128,15,WHITE);

 display.setTextSize(2);
 display.setCursor(0,30);
 display.print(message);

 display.display();
}

void pushServo(Servo &s,String type)
{
 showDisplay("SORTING",type);

 client.publish("smartbin/action",("PUSH "+type).c_str());

 // SLOW FORWARD PUSH
 for(int i=HOME_POS;i>=PUSH_POS;i-=2)
 {
  s.write(i);
  delay(5);
 }

 delay(400);

 // SLOW RETURN
 for(int i=PUSH_POS;i<=HOME_POS;i+=2)
 {
  s.write(i);
  delay(5);
 }

 wasteType="NONE";

 showDisplay("SYSTEM","READY");
}

void connectMQTT()
{
 while(!client.connected())
 {
  if(client.connect("ESP32_BIN",mqtt_user,mqtt_pass))
  {
   client.publish("smartbin/status","ONLINE");
  }
  else
  {
   delay(3000);
  }
 }
}

void setup()
{
 Serial.begin(115200);

 Wire.begin(21,22);

 display.begin(SSD1306_SWITCHCAPVCC,0x3C);

 showDisplay("SMART BIN","BOOTING");

 pinMode(TRIG_PIN,OUTPUT);

 pinMode(ECHO_METAL,INPUT);
 pinMode(ECHO_WET,INPUT);
 pinMode(ECHO_PLASTIC,INPUT);
 pinMode(ECHO_DRY,INPUT);

 pinMode(SENSOR_METAL,INPUT);
 pinMode(SENSOR_RAIN,INPUT);
 pinMode(SENSOR_IR_GATE,INPUT);

 pinMode(IR_PLASTIC,INPUT_PULLUP);
 pinMode(IR_METAL,INPUT_PULLUP);
 pinMode(IR_WET,INPUT_PULLUP);

 attachInterrupt(digitalPinToInterrupt(IR_PLASTIC),isrPlastic,FALLING);
 attachInterrupt(digitalPinToInterrupt(IR_METAL),isrMetal,FALLING);
 attachInterrupt(digitalPinToInterrupt(IR_WET),isrWet,FALLING);

 gateServo.attach(PIN_GATE);
 servoPlastic.attach(PIN_PLASTIC);
 servoMetal.attach(PIN_METAL);
 servoWet.attach(PIN_WET);

 gateServo.write(0);
 servoPlastic.write(HOME_POS);
 servoMetal.write(HOME_POS);
 servoWet.write(HOME_POS);

 WiFi.begin(ssid,password);

 while(WiFi.status()!=WL_CONNECTED)
 delay(500);

 espClient.setInsecure();

 client.setServer(mqtt_host,mqtt_port);

 showDisplay("SYSTEM","READY");
}

void loop()
{
 if(!client.connected()) connectMQTT();
 client.loop();

 int metalState=digitalRead(SENSOR_METAL);
 int touchValue=touchRead(TOUCH_PIN);
 int rainValue=analogRead(SENSOR_RAIN);
 int gateIR=digitalRead(SENSOR_IR_GATE);

 bool openDoor=false;

 if(metalState==HIGH)
 {
  wasteType="METAL";
  openDoor=true;
 }
 else if(touchValue<50)
 {
  wasteType="PLASTIC";
  openDoor=true;
 }
 else if(rainValue<2500)
 {
  wasteType="WET";
  openDoor=true;
 }
 else if(gateIR==LOW)
 {
  wasteType="DRY";
  openDoor=true;
 }

 if(openDoor)
 {
  showDisplay("DETECTED",wasteType);
  client.publish("smartbin/waste_type",wasteType.c_str());

  if(wasteType=="PLASTIC") countPlastic++;
  if(wasteType=="METAL") countMetal++;
  if(wasteType=="WET") countWet++;
  if(wasteType=="DRY") countDry++;

  gateServo.write(90);
  delay(2000);
  gateServo.write(0);
 }

 if(plasticTrig)
 {
  delay(550);
  pushServo(servoPlastic,"PLASTIC");
  plasticTrig=false;
 }

 if(metalTrig)
 {
  delay(550);
  pushServo(servoMetal,"METAL");
  metalTrig=false;
 }

 if(wetTrig)
 {
  delay(50);
  pushServo(servoWet,"WET");
  wetTrig=false;
 }

 static unsigned long lastUpdate=0;

 if(millis()-lastUpdate>3000)
 {
  float dMetal = readSensor(ECHO_METAL);
  delay(120);

  float dWet = readSensor(ECHO_WET);
  delay(120);

  float dPlastic = readSensor(ECHO_PLASTIC);
  delay(120);

  float dDry = readSensor(ECHO_DRY);
  delay(120);

  int pMetal=map(constrain(dMetal,2,16),2,16,100,0);
  int pWet=map(constrain(dWet,2,16),2,16,100,0);
  int pPlastic=map(constrain(dPlastic,2,16),2,16,100,0);
  int pDry=map(constrain(dDry,2,24),2,24,100,0);

  client.publish("smartbin/bin/metal",String(pMetal).c_str());
  client.publish("smartbin/bin/wet",String(pWet).c_str());
  client.publish("smartbin/bin/plastic",String(pPlastic).c_str());
  client.publish("smartbin/bin/dry",String(pDry).c_str());

  lastUpdate=millis();
 }
}
