/*
 * ============================================================
 *  WATAPAC Prototype - Arduino Uno
 * ============================================================
 *  PIN MAP
 *   A0  <- Battery voltage sensor S
 *   A1  <- Voltage/Current sensor 1  VT  (Generator 1 voltage)
 *   A2  <- Voltage/Current sensor 1  AT  (Generator 1 current)
 *   A3  <- Voltage/Current sensor 2  VT  (Generator 2 voltage)
 *   A4  <- Voltage/Current sensor 2  AT  (Generator 2 current)
 *   D7  <- Flow sensor signal (yellow wire)
 *   D8  <- Rain sensor module DO (LOW = wet)
 *   D10 -> WS2812B LED strip DIN (330 ohm resistor in series)
 *
 *  All GNDs must be connected together (common ground).
 *  Library needed: Adafruit NeoPixel (Tools > Manage Libraries)
 * ============================================================
 */

#include <Adafruit_NeoPixel.h>

// ----- PINS -----
#define BATTERY_PIN   A0
#define GEN1_VT_PIN   A1
#define GEN1_AT_PIN   A2
#define GEN2_VT_PIN   A3
#define GEN2_AT_PIN   A4
#define FLOW_PIN      7
#define RAIN_PIN      8
#define LED_PIN       10

// ----- SETTINGS -----
#define NUM_LEDS      6

// Battery: 11.1V Li-ion (3 cells). 11.1V is only the label (nominal) voltage.
//   Full charge = 12.6V (4.2V x 3), empty = about 9.9V (3.3V x 3).
float BATTERY_FULL  = 12.6;
float BATTERY_EMPTY = 9.9;

// Voltage/Current sensor (VT, AT, GND module):
//   VT: voltage divided by 5   -> 1V on the pin = 5V
//   AT: 1V on the pin = 1A
float VT_RATIO = 5.0;
float AT_RATIO = 1.0;

// Calibration. Compare with a multimeter and adjust (example: 1.02).
float BATTERY_CAL = 1.00;
float GEN1_V_CAL  = 1.00;
float GEN1_A_CAL  = 1.00;
float GEN2_V_CAL  = 1.00;
float GEN2_A_CAL  = 1.00;

// Below this current, the generator counts as "not charging"
float MIN_CURRENT = 0.02;   // amps

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// ----- FUNCTIONS (written below loop) -----
float readPinVolts(int pin);
void readBattery();
void readGenerators();
void readFlow();
void readRain();
void printReadings();
void updateLEDs();

// ----- VARIABLES -----
volatile unsigned long flowPulses = 0;   // counted by the interrupt below

float batteryVoltage = 0;
int   batteryPercent = 0;

float gen1Voltage = 0;
float gen1Current = 0;
float gen1Power   = 0;
float gen2Voltage = 0;
float gen2Current = 0;
float gen2Power   = 0;

float flowRate   = 0;   // L/min
float totalWater = 0;   // liters

bool isRaining = false;

unsigned long lastPrint = 0;
unsigned long lastBlink = 0;
bool blinkOn = false;


// ============================================================
//  FLOW SENSOR (D7)
//  D7 has no normal attachInterrupt() on the Uno (only D2 and D3
//  do), so we use the "pin change" interrupt. This runs every time
//  the D7 signal changes, and we count one pulse when it goes LOW.
// ============================================================
ISR(PCINT2_vect) {
  if (digitalRead(FLOW_PIN) == LOW) {
    flowPulses++;
  }
}


void setup() {
  Serial.begin(9600);

  pinMode(FLOW_PIN, INPUT_PULLUP);
  pinMode(RAIN_PIN, INPUT);

  // turn on the pin change interrupt for D7
  PCICR  |= (1 << PCIE2);
  PCMSK2 |= (1 << PCINT23);

  strip.begin();
  strip.setBrightness(40);
  strip.clear();
  strip.show();

  readBattery();   // first reading so the LEDs start correct

  Serial.println("WATAPAC ready");
}


void loop() {
  // ---- every 1 second: read sensors and print ----
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();

    readBattery();
    readGenerators();
    readFlow();
    readRain();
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
//  Reads a pin 10 times and returns the average in volts (0-5V)
// ============================================================
float readPinVolts(int pin) {
  long total = 0;
  for (int i = 0; i < 10; i++) {
    total = total + analogRead(pin);
  }
  return (total / 10.0) * (5.0 / 1023.0);
}


// ============================================================
//  BATTERY VOLTAGE (A0)
//  Voltage sensor divides by 5, so 25V in = 5V on the pin.
// ============================================================
void readBattery() {
  batteryVoltage = readPinVolts(BATTERY_PIN) * 5.0 * BATTERY_CAL;

  batteryPercent = (batteryVoltage - BATTERY_EMPTY) * 100.0 / (BATTERY_FULL - BATTERY_EMPTY);
  if (batteryPercent < 0)   batteryPercent = 0;
  if (batteryPercent > 100) batteryPercent = 100;
}


// ============================================================
//  GENERATORS (A1-A4)
//  Sensor 1: VT = A1, AT = A2  (Generator 1)
//  Sensor 2: VT = A3, AT = A4  (Generator 2)
//  Power (W) = Voltage x Current
// ============================================================
void readGenerators() {
  gen1Voltage = readPinVolts(GEN1_VT_PIN) * VT_RATIO * GEN1_V_CAL;
  gen1Current = readPinVolts(GEN1_AT_PIN) * AT_RATIO * GEN1_A_CAL;
  if (gen1Current < MIN_CURRENT) gen1Current = 0;   // ignore noise
  gen1Power = gen1Voltage * gen1Current;

  gen2Voltage = readPinVolts(GEN2_VT_PIN) * VT_RATIO * GEN2_V_CAL;
  gen2Current = readPinVolts(GEN2_AT_PIN) * AT_RATIO * GEN2_A_CAL;
  if (gen2Current < MIN_CURRENT) gen2Current = 0;   // ignore noise
  gen2Power = gen2Voltage * gen2Current;
}


// ============================================================
//  FLOW SENSOR (D7) - YF-S201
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
//  RAIN SENSOR (D8)
//  Uses the module's DO pin: LOW = wet (raining), HIGH = dry.
//  Turn the small blue screw (potentiometer) on the module to
//  change how wet it must be before it says "raining".
// ============================================================
void readRain() {
  if (digitalRead(RAIN_PIN) == LOW) {
    isRaining = true;
  } else {
    isRaining = false;
  }
}


// ============================================================
//  SERIAL MONITOR - one reading per row
// ============================================================
void printReadings() {
  Serial.println("========== WATAPAC ==========");

  Serial.print("Battery Voltage   : ");
  Serial.print(batteryVoltage, 2);
  Serial.println(" V");

  Serial.print("Battery Level     : ");
  Serial.print(batteryPercent);
  Serial.println(" %");

  Serial.print("Battery Status    : ");
  if (batteryVoltage >= BATTERY_FULL)        Serial.println("FULL");
  else if (gen1Current > 0 || gen2Current > 0) Serial.println("CHARGING");
  else if (batteryPercent < 10)              Serial.println("LOW");
  else                                       Serial.println("NOT CHARGING");

  Serial.println("----- Generator 1 -----");
  Serial.print("Voltage           : ");
  Serial.print(gen1Voltage, 2);
  Serial.println(" V");
  Serial.print("Current           : ");
  Serial.print(gen1Current, 3);
  Serial.println(" A");
  Serial.print("Power             : ");
  Serial.print(gen1Power, 2);
  Serial.println(" W");

  Serial.println("----- Generator 2 -----");
  Serial.print("Voltage           : ");
  Serial.print(gen2Voltage, 2);
  Serial.println(" V");
  Serial.print("Current           : ");
  Serial.print(gen2Current, 3);
  Serial.println(" A");
  Serial.print("Power             : ");
  Serial.print(gen2Power, 2);
  Serial.println(" W");

  Serial.println("-----------------------");
  Serial.print("Total Power       : ");
  Serial.print(gen1Power + gen2Power, 2);
  Serial.println(" W");

  Serial.print("Water Flow        : ");
  Serial.print(flowRate, 2);
  Serial.println(" L/min");

  Serial.print("Total Water       : ");
  Serial.print(totalWater, 3);
  Serial.println(" L");

  Serial.print("Raining           : ");
  if (isRaining) Serial.println("YES");
  else           Serial.println("NO");

  Serial.println();
}


// ============================================================
//  LED STRIP (D10)
//  Water detected by the flow sensor = whole strip WHITE
//  No water:
//  Bar = battery level: green > 60%, yellow 30-60%, red < 30%
//  Blinking blue = generators are charging
//  All blinking red = battery below 10%
// ============================================================
void updateLEDs() {
  strip.clear();

  // water flowing: whole strip white
  if (flowRate > 0) {
    for (int i = 0; i < NUM_LEDS; i++) {
      strip.setPixelColor(i, strip.Color(255, 255, 255));
    }
    strip.show();
    return;
  }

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

  // blue blinking LED when a generator is charging
  bool charging = (gen1Current > 0 || gen2Current > 0);
  if (charging && blinkOn) {
    int blueLed = ledsOn;
    if (blueLed >= NUM_LEDS) blueLed = NUM_LEDS - 1;
    strip.setPixelColor(blueLed, strip.Color(0, 80, 255));
  }

  strip.show();
}
