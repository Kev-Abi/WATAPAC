# WATAPAC

Arduino Uno code for the WATAPAC prototype: `WATAPAC/WATAPAC.ino`.

## Pin map (Arduino Uno)

| Pin | Connects to | Notes |
|-----|-------------|-------|
| A0  | Battery voltage sensor `S` | 0–25 V module |
| A1  | Voltage/Current sensor 1 `VT` | Generator 1 voltage |
| A2  | Voltage/Current sensor 1 `AT` | Generator 1 current |
| A3  | Voltage/Current sensor 2 `VT` | Generator 2 voltage |
| A4  | Voltage/Current sensor 2 `AT` | Generator 2 current |
| D7  | YF-S201 flow sensor signal (yellow) | Counted with a pin-change interrupt |
| D8  | Rain sensor module `DO` | LOW = wet (set sensitivity with the module's blue screw) |
| D10 | WS2812B LED strip DIN | Put a 330 Ω resistor in series |

**Power and ground**
- All sensors: VCC to 5V, GND to GND
- LED strip: 5V from the XL4015 set to 5.0V (not the Arduino 5V pin)
- Every GND (sensors, LED strip, XL4015, Arduino) must be **common**

## What the code does

- **Battery:** reads the voltage on A0 and turns it into a % (11.1V 3-cell Li-ion: 12.6V = full, 9.9V = empty)
- **Generators 1 and 2:** reads voltage (VT), current (AT) and calculates power (W) for each
- **Flow sensor:** water flow in L/min and total liters
- **Rain sensor:** YES/NO raining
- **LED strip:** the whole strip lights **white** while the flow sensor detects water. When there is no water, it shows a battery-level bar (green > 60%, yellow 30–60%, red < 30%). A blinking blue LED means a generator is charging. The whole strip blinks red when the battery is below 10%
- **Serial Monitor (9600 baud):** prints every second, one reading per row:

  ```
  ========== WATAPAC ==========
  Battery Voltage   : 11.85 V
  Battery Level     : 72 %
  Battery Status    : CHARGING
  ----- Generator 1 -----
  Voltage           : 13.20 V
  Current           : 0.350 A
  Power             : 4.62 W
  ----- Generator 2 -----
  Voltage           : 12.90 V
  Current           : 0.280 A
  Power             : 3.61 W
  -----------------------
  Total Power       : 8.23 W
  Water Flow        : 2.35 L/min
  Total Water       : 1.234 L
  Raining           : YES
  ```

## Setup

1. Arduino IDE: Tools → Manage Libraries → install **Adafruit NeoPixel**
2. Open `WATAPAC/WATAPAC.ino`, select **Arduino Uno**, then upload
3. Open Serial Monitor at 9600 baud and check the readings
4. Calibrate with a multimeter: adjust `BATTERY_CAL`, `GEN1_V_CAL`, `GEN1_A_CAL`, `GEN2_V_CAL`, `GEN2_A_CAL` until the readings match
