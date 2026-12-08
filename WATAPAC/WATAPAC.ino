/*
 * ============================================================
 *  WATAPAC Prototype - Arduino Uno firmware
 * ============================================================
 *  Arduino jobs:
 *    - Read the battery voltage (0-25V voltage sensor module)
 *    - Read the rain sensor (LM393 module, AO + DO)
 *    - Count water flow (YF-S201 flow sensor)
 *    - Turn ON/OFF the 2 MOSFET modules that connect Generator 1 / 2
 *      to the battery (stops charging when the battery is full)
 *    - Show battery level / charging on the WS2812B LED strip
 *    - Send all readings to the Raspberry Pi over USB serial
 *      (every second, one sensor per row) and accept simple commands
 *
 *  PIN MAP (only D10, D8, D7, A0-A4 are used)
 *  ------------------------------------------------------------
 *   D10 -> MOSFET module 1  TRIG/PWM   (Generator 1 -> battery)
 *   D8  -> MOSFET module 2  TRIG/PWM   (Generator 2 -> battery)
 *   D7  -> WS2812B LED strip DIN       (use a 330 ohm resistor in series)
 *   A0  <- Voltage sensor   S          (battery voltage)
 *   A1  <- YF-S201 flow sensor signal  (yellow wire)
 *   A2  <- Rain sensor LM393 module DO (LOW = wet)
 *   A3  <- Rain sensor LM393 module AO (analog wetness)
 *   A4  -- SPARE (also I2C SDA; keep free for an LCD/OLED later)
 *
 *  IMPORTANT: every module's GND must be connected to Arduino GND
 *  (common ground), otherwise readings and MOSFET control will be wrong.
 *
 *  Library needed: "Adafruit NeoPixel"
 *    (Arduino IDE -> Tools -> Manage Libraries -> search "Adafruit NeoPixel")
 * ============================================================
 */

#include <Adafruit_NeoPixel.h>

// ---------------- PINS ----------------
const uint8_t PIN_MOSFET_GEN1 = 10;  // D10
const uint8_t PIN_MOSFET_GEN2 = 8;   // D8
const uint8_t PIN_LED_STRIP   = 7;   // D7
const uint8_t PIN_BATT_VOLT   = A0;
const uint8_t PIN_RAIN_AO     = A3;
const uint8_t PIN_RAIN_DO     = A2;
const uint8_t PIN_FLOW        = A1;  // read with a pin-change interrupt
// A4 = spare

// ---------------- SETTINGS (adjust to your build) ----------------
// Battery: assumed 3S Li-ion pack (3 cells in series, 12.6V full).
// If you use a different battery, change these 3 numbers.
const float BATT_FULL_V   = 12.6;  // stop charging at this voltage
const float BATT_RESUME_V = 12.3;  // start charging again below this
const float BATT_EMPTY_V  = 9.9;   // treated as 0% on the LED bar

// Voltage sensor module (30k / 7.5k divider = x5).
// Calibrate: measure the battery with a multimeter, compare with the
// "v" value printed on Serial, then adjust VOLT_CAL (e.g. 1.02).
const float ADC_REF_V       = 5.0;
const float VOLT_DIVIDER    = 5.0;
const float VOLT_CAL        = 1.00;

// Rain sensor: wetness above this % counts as "raining"
const uint8_t RAIN_THRESHOLD_PCT = 30;

// YF-S201 flow sensor: pulse frequency (Hz) = 7.5 x flow (L/min)
// -> 450 pulses per liter
const float FLOW_PULSES_PER_LPM_HZ = 7.5;
const float FLOW_PULSES_PER_LITER  = 450.0;

// LED strip
const uint8_t NUM_LEDS       = 6;
const uint8_t LED_BRIGHTNESS = 40;  // 0-255, keep low to save battery

// Timing
const unsigned long REPORT_INTERVAL_MS = 1000;
const unsigned long LED_INTERVAL_MS    = 100;

// ---------------- GLOBALS ----------------
Adafruit_NeoPixel strip(NUM_LEDS, PIN_LED_STRIP, NEO_GRB + NEO_KHZ800);

volatile unsigned long flowPulseCount = 0;  // changed inside the interrupt

float batteryVolts   = 0.0;
uint8_t batteryPct   = 0;
uint8_t rainPct      = 0;
bool raining         = false;
float flowLpm        = 0.0;
float totalLiters    = 0.0;
bool chargeAllowed   = true;   // auto battery-full protection state

// Generator control mode, can be changed by the Raspberry Pi
enum GenMode { MODE_AUTO, MODE_ON, MODE_OFF };
GenMode gen1Mode = MODE_AUTO;
GenMode gen2Mode = MODE_AUTO;
bool gen1On = false;
bool gen2On = false;

String serialLine;

// ---------------- FLOW SENSOR INTERRUPT ----------------
// A1 = PC1 = PCINT9 (pin-change interrupt group 1).
// Only A1 is enabled in that group, so every trigger is from the flow sensor.
ISR(PCINT1_vect) {
  if (!(PINC & _BV(PC1))) {  // count falling edges only
    flowPulseCount++;
  }
}

void setupFlowInterrupt() {
  pinMode(PIN_FLOW, INPUT_PULLUP);
  PCMSK1 |= _BV(PCINT9);   // enable A1 in group 1
  PCIFR  |= _BV(PCIF1);    // clear any old flag
  PCICR  |= _BV(PCIE1);    // enable group 1 interrupts
}

// ---------------- SENSOR READING ----------------
float readBatteryVolts() {
  long sum = 0;
  for (uint8_t i = 0; i < 16; i++) {
    sum += analogRead(PIN_BATT_VOLT);
  }
  float adc = sum / 16.0;
  return adc * (ADC_REF_V / 1023.0) * VOLT_DIVIDER * VOLT_CAL;
}

uint8_t voltsToPercent(float v) {
  if (v <= BATT_EMPTY_V) return 0;
  if (v >= BATT_FULL_V)  return 100;
  return (uint8_t)((v - BATT_EMPTY_V) * 100.0 / (BATT_FULL_V - BATT_EMPTY_V));
}

void readRainSensor() {
  int ao = analogRead(PIN_RAIN_AO);          // ~1023 = dry, lower = wetter
  rainPct = (uint8_t)map(ao, 1023, 0, 0, 100);
  bool doWet = (digitalRead(PIN_RAIN_DO) == LOW);  // module pot threshold
  raining = doWet || (rainPct >= RAIN_THRESHOLD_PCT);
}

void updateFlow(unsigned long elapsedMs) {
  noInterrupts();
  unsigned long pulses = flowPulseCount;
  flowPulseCount = 0;
  interrupts();

  float hz = pulses * 1000.0 / elapsedMs;
  flowLpm = hz / FLOW_PULSES_PER_LPM_HZ;
  totalLiters += pulses / FLOW_PULSES_PER_LITER;
}

// ---------------- CHARGING CONTROL ----------------
// AUTO mode: connect the generators while the battery is not full.
// Uses hysteresis (12.6V off / 12.3V back on) so the MOSFETs don't flicker.
// Overcharge protection always wins, even in manual ON mode.
void updateCharging() {
  if (batteryVolts >= BATT_FULL_V) {
    chargeAllowed = false;
  } else if (batteryVolts <= BATT_RESUME_V) {
    chargeAllowed = true;
  }

  gen1On = (gen1Mode == MODE_ON)   ? (batteryVolts < BATT_FULL_V)
         : (gen1Mode == MODE_AUTO) ? chargeAllowed
         : false;
  gen2On = (gen2Mode == MODE_ON)   ? (batteryVolts < BATT_FULL_V)
         : (gen2Mode == MODE_AUTO) ? chargeAllowed
         : false;

  digitalWrite(PIN_MOSFET_GEN1, gen1On ? HIGH : LOW);
  digitalWrite(PIN_MOSFET_GEN2, gen2On ? HIGH : LOW);
}

// ---------------- LED STRIP ----------------
// Bar graph = battery level (green > 60%, yellow 30-60%, red < 30%).
// Blinking blue pixel after the bar = water flowing & generators charging.
// Whole strip blinks red when the battery is below 10%.
void updateLeds() {
  static bool blink = false;
  static uint8_t tick = 0;
  if (++tick >= 5) {  // toggle every 500 ms
    tick = 0;
    blink = !blink;
  }

  strip.clear();

  if (batteryPct < 10) {
    if (blink) {
      for (uint8_t i = 0; i < NUM_LEDS; i++) strip.setPixelColor(i, strip.Color(255, 0, 0));
    }
    strip.show();
    return;
  }

  uint32_t color;
  if (batteryPct > 60)      color = strip.Color(0, 255, 0);
  else if (batteryPct > 30) color = strip.Color(255, 160, 0);
  else                      color = strip.Color(255, 0, 0);

  uint8_t lit = (uint8_t)((batteryPct * NUM_LEDS + 99) / 100);  // round up
  if (lit > NUM_LEDS) lit = NUM_LEDS;
  for (uint8_t i = 0; i < lit; i++) strip.setPixelColor(i, color);

  bool charging = (gen1On || gen2On) && flowLpm > 0.1;
  if (charging && blink) {
    uint8_t idx = (lit < NUM_LEDS) ? lit : NUM_LEDS - 1;
    strip.setPixelColor(idx, strip.Color(0, 80, 255));
  }

  strip.show();
}

// ---------------- SERIAL (Raspberry Pi) ----------------
const char* modeName(GenMode m) {
  return m == MODE_AUTO ? "AUTO" : (m == MODE_ON ? "ON" : "OFF");
}

// Readings every second, one sensor per row (easy to read in Serial Monitor)
void sendReport() {
  Serial.println(F("========== WATAPAC =========="));
  Serial.print(F("Battery Voltage : ")); Serial.print(batteryVolts, 2); Serial.println(F(" V"));
  Serial.print(F("Battery Level   : ")); Serial.print(batteryPct);      Serial.println(F(" %"));
  Serial.print(F("Rain Sensor     : ")); Serial.print(rainPct);         Serial.print(F(" %  "));
  Serial.println(raining ? F("(RAINING)") : F("(DRY)"));
  Serial.print(F("Water Flow      : ")); Serial.print(flowLpm, 2);      Serial.println(F(" L/min"));
  Serial.print(F("Total Water     : ")); Serial.print(totalLiters, 3);  Serial.println(F(" L"));
  Serial.print(F("Generator 1     : ")); Serial.print(gen1On ? F("ON ") : F("OFF"));
  Serial.print(F("  (")); Serial.print(modeName(gen1Mode)); Serial.println(F(")"));
  Serial.print(F("Generator 2     : ")); Serial.print(gen2On ? F("ON ") : F("OFF"));
  Serial.print(F("  (")); Serial.print(modeName(gen2Mode)); Serial.println(F(")"));
  Serial.println();
}

// Commands (send from the Pi or Serial Monitor, end with newline):
//   G1 ON | G1 OFF | G1 AUTO   (same for G2)
//   RESET LITERS
void handleCommand(String cmd) {
  cmd.trim();
  cmd.toUpperCase();
  if (cmd.length() == 0) return;

  if (cmd.startsWith("G1 ") || cmd.startsWith("G2 ")) {
    GenMode* target = (cmd.charAt(1) == '1') ? &gen1Mode : &gen2Mode;
    String arg = cmd.substring(3);
    if (arg == "ON")        *target = MODE_ON;
    else if (arg == "OFF")  *target = MODE_OFF;
    else if (arg == "AUTO") *target = MODE_AUTO;
    else { Serial.println(F(">> Error: use ON, OFF or AUTO")); return; }
    updateCharging();
    Serial.println(F(">> OK"));
  } else if (cmd == "RESET LITERS") {
    totalLiters = 0;
    Serial.println(F(">> OK, total water reset"));
  } else {
    Serial.println(F(">> Error: unknown command"));
  }
}

void readSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      handleCommand(serialLine);
      serialLine = "";
    } else if (serialLine.length() < 32) {
      serialLine += c;
    }
  }
}

// ---------------- SETUP / LOOP ----------------
void setup() {
  // MOSFETs OFF first, so generators are disconnected during boot
  pinMode(PIN_MOSFET_GEN1, OUTPUT);
  pinMode(PIN_MOSFET_GEN2, OUTPUT);
  digitalWrite(PIN_MOSFET_GEN1, LOW);
  digitalWrite(PIN_MOSFET_GEN2, LOW);

  pinMode(PIN_RAIN_DO, INPUT);
  setupFlowInterrupt();

  Serial.begin(9600);
  serialLine.reserve(32);

  strip.begin();
  strip.setBrightness(LED_BRIGHTNESS);
  strip.clear();
  strip.show();

  batteryVolts = readBatteryVolts();
  batteryPct = voltsToPercent(batteryVolts);
  chargeAllowed = batteryVolts < BATT_FULL_V;

  Serial.println(F("WATAPAC ready"));
}

void loop() {
  static unsigned long lastReport = 0;
  static unsigned long lastLed = 0;
  unsigned long now = millis();

  readSerial();

  if (now - lastReport >= REPORT_INTERVAL_MS) {
    updateFlow(now - lastReport);
    lastReport = now;

    // smooth the voltage a bit so the % doesn't jump around
    batteryVolts = batteryVolts * 0.7 + readBatteryVolts() * 0.3;
    batteryPct = voltsToPercent(batteryVolts);
    readRainSensor();
    updateCharging();
    sendReport();
  }

  if (now - lastLed >= LED_INTERVAL_MS) {
    lastLed = now;
    updateLeds();
  }
}
