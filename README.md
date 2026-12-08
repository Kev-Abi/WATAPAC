# WATAPAC

Arduino Uno firmware for the WATAPAC prototype: `WATAPAC/WATAPAC.ino`.

## Pin map (Arduino Uno)

| Pin | Connects to | Notes |
|-----|-------------|-------|
| D10 | MOSFET module 1 TRIG/PWM | Turns Generator 1 charging ON/OFF |
| D8  | MOSFET module 2 TRIG/PWM | Turns Generator 2 charging ON/OFF |
| D7  | WS2812B LED strip DIN | Put a 330 Ω resistor in series |
| A0  | Voltage sensor `S` | Battery voltage (0–25 V module) |
| A1  | YF-S201 flow sensor signal (yellow) | Counted with a pin-change interrupt |
| A2  | Rain sensor LM393 module `DO` | LOW = wet (set threshold with the module's pot) |
| A3  | Rain sensor LM393 module `AO` | Analog wetness |
| A4  | Spare | Also I2C SDA, keep free for an LCD/OLED later |

**Power and ground**
- Voltage sensor, rain module, flow sensor: VCC to 5V, GND to GND
- LED strip: 5V from the XL4015 or 5V rail (not the Arduino 5V pin if you add many LEDs)
- MOSFET module signal GND, sensor GND, LED strip GND and Arduino GND must all be **common**
- Arduino gets power and serial from the Raspberry Pi through the USB cable

## What the code does

- **Charging protection:** both MOSFETs are ON while the battery is below 12.6 V. They turn OFF when it is full, and turn back ON below 12.3 V (3S Li-ion assumed; change `BATT_FULL_V`, `BATT_RESUME_V` and `BATT_EMPTY_V` for another battery)
- **LED strip:** battery-level bar (green > 60%, yellow 30–60%, red < 30%). A blinking blue pixel means water is flowing and charging. The whole strip blinks red when the battery is below 10%
- **Serial Monitor / Raspberry Pi (USB serial, 9600 baud):** prints every second, one sensor per row:

  ```
  ========== WATAPAC ==========
  Battery Voltage : 12.31 V
  Battery Level   : 89 %
  Rain Sensor     : 34 %  (RAINING)
  Water Flow      : 2.35 L/min
  Total Water     : 1.234 L
  Generator 1     : ON   (AUTO)
  Generator 2     : ON   (AUTO)
  ```

  Commands it accepts (newline-terminated): `G1 ON`, `G1 OFF`, `G1 AUTO`, `G2 ON`, `G2 OFF`, `G2 AUTO`, `RESET LITERS`.
  Overcharge protection still applies in `ON` mode.

## Setup

1. Arduino IDE: Tools → Manage Libraries → install **Adafruit NeoPixel**
2. Open `WATAPAC/WATAPAC.ino`, select **Arduino Uno**, then upload
3. Open Serial Monitor at 9600 baud and check the readings
4. Calibrate the voltage: compare `v` with a multimeter reading of the battery and adjust `VOLT_CAL`
