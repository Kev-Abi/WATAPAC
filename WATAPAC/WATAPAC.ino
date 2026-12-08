/*
 * ============================================================
 *  WATAPAC Prototype - Arduino Uno
 * ============================================================
 *  PIN MAP
 *   D10 -> MOSFET module 1 (Generator 1 charging ON/OFF)
 *   D8  -> MOSFET module 2 (Generator 2 charging ON/OFF)
 *   D7  -> WS2812B LED strip DIN (330 ohm resistor in series)
 *   A0  <- Voltage sensor S (battery voltage)
 *   A1  <- Flow sensor signal (yellow wire)
 *   A2  <- Rain sensor DO
 *   A3  <- Rain sensor AO
 *   A4  -- spare
 *
 *  All GNDs must be connected together (common ground).
 *  Library needed: Adafruit NeoPixel (Tools > Manage Libraries)
 * ============================================================
 */

#include <Adafruit_NeoPixel.h>

// ----- PINS -----
#define MOSFET1_PIN   10
#define MOSFET2_PIN   8
#define LED_PIN       7
#define VOLTAGE_PIN   A0
#define FLOW_PIN      A1
#define RAIN_DO_PIN   A2
#define RAIN_AO_PIN   A3

// ----- SETTINGS -----
#define NUM_LEDS      6

// Battery: 11.1V Li-ion (3 cells). 11.1V is only the label (nominal) voltage.
//   Full charge = 12.6V (4.2V x 3), empty = about 9.9V (3.3V x 3).
float BATTERY_FULL   = 12.6;   // stop charging here
float BATTERY_RESUME = 12.3;   // charge again below this
float BATTERY_EMPTY  = 9.9;    // 0% on the LED bar

// Voltage sensor calibration. Compare with a multimeter and adjust.
float VOLTAGE_CAL = 1.00;

// Rain: above this % = raining
int RAIN_LIMIT = 30;

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// ----- FUNCTIONS (written below loop) -----
void readBattery();
void readRain();
void readFlow();
void controlCharging();
void printReadings();
void updateLEDs();

// ----- VARIABLES -----
volatile unsigned long flowPulses = 0;   // counted by the interrupt below

float batteryVoltage = 0;
int   batteryPercent = 0;
int   rainPercent    = 0;
bool  isRaining      = false;
float flowRate       = 0;   // L/min
float totalWater     = 0;   // liters
bool  charging       = true;

unsigned long lastPrint = 0;
unsigned long lastBlink = 0;
bool blinkOn = false;


// ============================================================
//  FLOW SENSOR
//  A1 has no normal attachInterrupt(), so we use the "pin change"
//  interrupt. This runs every time the A1 signal changes, and we
//  count one pulse when it goes LOW.
// ============================================================
ISR(PCINT1_vect) {
  if (digitalRead(FLOW_PIN) == LOW) {
    flowPulses++;
  }
}


void setup() {
  Serial.begin(9600);

  pinMode(MOSFET1_PIN, OUTPUT);
  pinMode(MOSFET2_PIN, OUTPUT);
  digitalWrite(MOSFET1_PIN, LOW);   // generators OFF while starting
  digitalWrite(MOSFET2_PIN, LOW);

  pinMode(RAIN_DO_PIN, INPUT);
  pinMode(FLOW_PIN, INPUT_PULLUP);

  // turn on the pin change interrupt for A1
  PCICR  |= (1 << PCIE1);
  PCMSK1 |= (1 << PCINT9);

  strip.begin();
  strip.setBrightness(40);
  strip.clear();
  strip.show();

  readBattery();   // first reading so the LEDs start correct

  Serial.println("WATAPAC ready");
}


void loop() {
  // ---- every 1 second: read sensors, control charging, print ----
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();

    readBattery();
    readRain();
    readFlow();
    controlCharging();
    printReadings();
  }

  // ---- every 0.5 second: blink timer for the LEDs ----
  if (millis() - lastBlink >= 500) {
    lastBlink = millis();
    blinkOn = !blinkOn;
    updateLEDs();
  }
}


// ============================================================
//  BATTERY VOLTAGE (A0)
//  Voltage sensor divides by 5, so 25V in = 5V on the pin.
// ============================================================
void readBattery() {
  long total = 0;
  for (int i = 0; i < 10; i++) {      // average 10 readings
    total = total + analogRead(VOLTAGE_PIN);
  }
  float reading = total / 10.0;

  batteryVoltage = reading * (5.0 / 1023.0) * 5.0 * VOLTAGE_CAL;

  batteryPercent = (batteryVoltage - BATTERY_EMPTY) * 100.0 / (BATTERY_FULL - BATTERY_EMPTY);
  if (batteryPercent < 0)   batteryPercent = 0;
  if (batteryPercent > 100) batteryPercent = 100;
}


// ============================================================
//  RAIN SENSOR (A3 analog, A2 digital)
//  AO: 1023 = dry, lower = wetter
//  DO: LOW = wet
// ============================================================
void readRain() {
  int reading = analogRead(RAIN_AO_PIN);
  rainPercent = map(reading, 1023, 0, 0, 100);

  if (digitalRead(RAIN_DO_PIN) == LOW || rainPercent >= RAIN_LIMIT) {
    isRaining = true;
  } else {
    isRaining = false;
  }
}


// ============================================================
//  FLOW SENSOR (A1) - YF-S201
//  pulses per second / 7.5 = liters per minute
//  450 pulses = 1 liter
// ============================================================
void readFlow() {
  noInterrupts();
  unsigned long pulses = flowPulses;   // pulses in the last 1 second
  flowPulses = 0;
  interrupts();

  flowRate   = pulses / 7.5;
  totalWater = totalWater + (pulses / 450.0);
}


// ============================================================
//  CHARGING CONTROL (D10, D8)
//  Battery full (12.6V)   -> MOSFETs OFF (stop charging)
//  Battery below 12.3V    -> MOSFETs ON  (charge again)
// ============================================================
void controlCharging() {
  if (batteryVoltage >= BATTERY_FULL) {
    charging = false;
  }
  if (batteryVoltage <= BATTERY_RESUME) {
    charging = true;
  }

  if (charging) {
    digitalWrite(MOSFET1_PIN, HIGH);
    digitalWrite(MOSFET2_PIN, HIGH);
  } else {
    digitalWrite(MOSFET1_PIN, LOW);
    digitalWrite(MOSFET2_PIN, LOW);
  }
}


// ============================================================
//  SERIAL MONITOR - one sensor per row
// ============================================================
void printReadings() {
  Serial.println("========== WATAPAC ==========");

  Serial.print("Battery Voltage : ");
  Serial.print(batteryVoltage, 2);
  Serial.println(" V");

  Serial.print("Battery Level   : ");
  Serial.print(batteryPercent);
  Serial.println(" %");

  Serial.print("Rain Sensor     : ");
  Serial.print(rainPercent);
  Serial.println(" %");

  Serial.print("Raining         : ");
  if (isRaining) Serial.println("YES");
  else           Serial.println("NO");

  Serial.print("Water Flow      : ");
  Serial.print(flowRate, 2);
  Serial.println(" L/min");

  Serial.print("Total Water     : ");
  Serial.print(totalWater, 3);
  Serial.println(" L");

  Serial.print("Generator 1     : ");
  if (charging) Serial.println("ON");
  else          Serial.println("OFF");

  Serial.print("Generator 2     : ");
  if (charging) Serial.println("ON");
  else          Serial.println("OFF");

  Serial.println();
}


// ============================================================
//  LED STRIP (D7)
//  Bar = battery level: green > 60%, yellow 30-60%, red < 30%
//  Blinking blue = water flowing and charging
//  All blinking red = battery below 10%
// ============================================================
void updateLEDs() {
  strip.clear();

  // battery very low: blink all red
  if (batteryPercent < 10) {
    if (blinkOn) {
      for (int i = 0; i < NUM_LEDS; i++) {
        strip.setPixelColor(i, strip.Color(255, 0, 0));
      }
    }
    strip.show();
    return;
  }

  // pick the bar color
  uint32_t color;
  if (batteryPercent > 60)      color = strip.Color(0, 255, 0);     // green
  else if (batteryPercent > 30) color = strip.Color(255, 160, 0);   // yellow
  else                          color = strip.Color(255, 0, 0);     // red

  // how many LEDs to light
  int ledsOn = (batteryPercent * NUM_LEDS + 99) / 100;
  if (ledsOn > NUM_LEDS) ledsOn = NUM_LEDS;

  for (int i = 0; i < ledsOn; i++) {
    strip.setPixelColor(i, color);
  }

  // blue blinking LED when water is flowing and charging
  if (charging && flowRate > 0.1 && blinkOn) {
    int blueLed = ledsOn;
    if (blueLed >= NUM_LEDS) blueLed = NUM_LEDS - 1;
    strip.setPixelColor(blueLed, strip.Color(0, 80, 255));
  }

  strip.show();
}
