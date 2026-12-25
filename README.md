# ADS1115 Battery Voltage Monitoring (ESP32)

A small collection of Arduino sketches for the **ADS1115** 16-bit I2C ADC on the **ESP32**, ranging from a minimal single-channel reader to a combined battery-voltage + IMU (MPU6050) monitor with orientation estimation.

All sketches read a voltage on ADS1115 channel **A0** (optionally through an external R1/R2 voltage divider for batteries above the ADC range) and print results to the Serial Monitor at **115200 baud**.

## Sketches

| Sketch | Description |
|---|---|
| [`Simple_Code`](Simple_Code/Simple_Code.ino) | Minimal example: reads A0 once per second and prints the voltage. |
| [`ADS1115_Viewer_v1`](ADS1115_Viewer_v1/ADS1115_Viewer_v1.ino) | Interactive monitor: asks for R1/R2 divider values over Serial at startup, then prints measured and computed battery voltage. |
| [`ADS1115_Viewer_v2`](ADS1115_Viewer_v2/ADS1115_Viewer_v2.ino) | Same monitor with a fixed compile-time divider (default 10 kΩ / 10 kΩ) — no Serial input needed. |
| [`ADS_IMU`](ADS_IMU/ADS_IMU.ino) | Battery voltage + MPU6050 IMU: EEPROM-persisted calibration, moving-average filtering, complementary-filter roll/pitch, periodic auto-recalibration. |

Each sketch lives in its own folder (required by the Arduino IDE, which compiles all `.ino` files in a folder together). Open the folder's `.ino` file directly in the IDE.

## Hardware

- ESP32 development board (all sketches call `Wire.begin(SDA, SCL)` with ESP32 GPIO numbers; `ADS_IMU` additionally uses the second I2C controller and ESP32 EEPROM emulation)
- ADS1115 16-bit ADC breakout
- MPU6050 accelerometer/gyroscope breakout (`ADS_IMU` only)
- Optional: two resistors (R1, R2) for a battery voltage divider

### Parts

<table>
  <tr>
    <td align="center" valign="top" width="33%"><img src="docs/components/esp32.jpg" width="250" alt="ESP32 dev board"><br><b>ESP32 dev board</b><br>Runs every sketch</td>
    <td align="center" valign="top" width="33%"><img src="docs/components/ads1115.jpg" width="250" alt="ADS1115 breakout board"><br><b>ADS1115</b><br>16-bit ADC on the I2C bus</td>
    <td align="center" valign="top" width="33%"><img src="docs/components/gy521.jpg" width="250" alt="GY-521 board with the MPU6050"><br><b>GY-521 (MPU6050)</b><br><code>ADS_IMU</code> only</td>
  </tr>
  <tr>
    <td align="center" valign="top" width="33%"><img src="docs/components/resistors.jpg" width="250" alt="Through-hole resistors"><br><b>Resistors</b><br>R1 and R2 of the voltage divider</td>
    <td align="center" valign="top" width="33%"><img src="docs/components/battery_holder.jpg" width="250" alt="AA battery holder"><br><b>Battery holder</b><br>The battery you want to measure</td>
  </tr>
</table>

The photos show the type of part, not this exact build. Credits: [docs/CREDITS.md](docs/CREDITS.md).

## Wiring

The sketches use different I2C pins — wire according to the sketch you flash:

### `Simple_Code`

| ADS1115 pin | ESP32 pin |
|---|---|
| VDD | 3.3V |
| GND | GND |
| SDA | GPIO 21 |
| SCL | GPIO 22 |
| ADDR | GND (address 0x48) |
| A0 | Voltage to measure |

**Wiring picture**

![ADS1115 to ESP32 (Simple_Code)](docs/wiring_simple.png)

**Schematic**

![ADS1115 to ESP32 (Simple_Code), schematic](docs/schematic_simple.svg)

### `ADS1115_Viewer_v1` / `ADS1115_Viewer_v2`

| ADS1115 pin | ESP32 pin |
|---|---|
| VDD | 3.3V |
| GND | GND |
| SDA | GPIO 18 |
| SCL | GPIO 19 |
| ADDR | GND (address 0x48) |
| A0 | Divider tap (Battery + → R1 → **A0** → R2 → GND) |

**Wiring picture**

![ADS1115 battery viewer wiring](docs/wiring_viewer.png)

**Schematic**

![ADS1115 battery viewer wiring, schematic](docs/schematic_viewer.svg)

### `ADS_IMU`

| Device / pin | ESP32 pin |
|---|---|
| ADS1115 SDA | GPIO 18 |
| ADS1115 SCL | GPIO 19 |
| ADS1115 ADDR | GND (address 0x48) |
| ADS1115 A0 | Divider tap (Battery + → R1 → **A0** → R2 → GND) |
| MPU6050 SDA | GPIO 21 |
| MPU6050 SCL | GPIO 22 |
| MPU6050 AD0 | GND (address 0x68) |
| Both VDD/VCC | 3.3V |
| Both GND | GND |

**Wiring picture**

![ADS_IMU dual I2C bus wiring](docs/wiring_ads_imu.png)

**Schematic**

![ADS_IMU dual I2C bus wiring, schematic](docs/schematic_ads_imu.svg)

> **Safety:** the ADS1115 input pins must never exceed its supply voltage by more than 0.3 V, regardless of the gain setting. When powered from 3.3 V, keep the divider tap below about 3.6 V — size R1/R2 accordingly for your maximum battery voltage.

## Required Libraries

Install via the Arduino IDE **Library Manager** (exact names):

| Library | Needed by |
|---|---|
| `Adafruit ADS1X15` | all sketches |
| `Adafruit MPU6050` | `ADS_IMU` |
| `Adafruit Unified Sensor` | `ADS_IMU` (dependency of Adafruit MPU6050) |

`Wire` and `EEPROM` are bundled with the ESP32 Arduino core (install "esp32 by Espressif Systems" via the Boards Manager).

## Usage

1. Wire the hardware for the chosen sketch (tables above).
2. Open the sketch folder in the Arduino IDE, select your ESP32 board and port, and upload.
3. Open the Serial Monitor at **115200 baud**.

Per sketch:

- **Simple_Code** — prints the A0 voltage once per second. No configuration.
- **ADS1115_Viewer_v1** — *waits for Serial input at startup*: enter R1 and then R2 in ohms, then confirm with `y`. Enter `0` (or anything invalid) to skip the divider and measure A0 directly. Prints measured voltage, computed battery voltage, and the divider's measurable range.
- **ADS1115_Viewer_v2** — edit the `R1` / `R2` constants at the top of the sketch to match your divider, then flash. Runs unattended.
- **ADS_IMU** — *waits for Serial input at startup* (same R1/R2 prompts as v1). On first boot it calibrates the MPU6050 — keep it **stationary and level (Z up)** during calibration; offsets are stored in EEPROM and reloaded on later boots. Prints battery voltage, filtered acceleration (m/s²), rotation rates (rad/s and °/s), complementary-filter roll/pitch (°), and temperature every second. Every 5 minutes it recalibrates automatically if the sensor is stationary and level.

## ADS1115 Gain / Range Reference

The gain setting selects the full-scale input range and the size of one ADC count (LSB):

| Gain setting | Full-scale range | 1 LSB |
|---|---|---|
| `GAIN_TWOTHIRDS` | ±6.144 V | 0.1875 mV |
| `GAIN_ONE` | ±4.096 V | 0.125 mV |
| `GAIN_TWO` | ±2.048 V | 0.0625 mV |
| `GAIN_FOUR` | ±1.024 V | 0.03125 mV |
| `GAIN_EIGHT` | ±0.512 V | 0.015625 mV |
| `GAIN_SIXTEEN` | ±0.256 V | 0.0078125 mV |

All sketches here use `GAIN_ONE` and convert counts with `volts = counts × 4.096 / 32768`. If you change the gain, change the conversion factor to match. Note that a larger full-scale range does **not** allow inputs above the supply rail (see safety note above).

## Photos

Wiring pictures, schematics and part photos are in `docs/`. Photos of the real build go in `docs/photos/`.

<!-- Drop photos of your build into docs/photos/ and uncomment:
![Assembled build](docs/photos/build.jpg)
-->

## Troubleshooting

- **"ADS1115 not detected"** — check SDA/SCL wiring against the table for your sketch (the pins differ between sketches), and verify the I2C address: the ADDR pin selects it — GND = `0x48`, VDD = `0x49`, SDA = `0x4A`, SCL = `0x4B`. All sketches expect ADDR → GND (`0x48`).
- **"Failed to find MPU6050"** (`ADS_IMU`) — the MPU6050 is on its own bus (GPIO 21/22). AD0 → GND gives address `0x68`; AD0 → VCC would be `0x69`, which the sketch does not use.
- **Sketch appears to hang after upload** — `ADS1115_Viewer_v1` and `ADS_IMU` block waiting for resistor values; open the Serial Monitor and type the inputs.
- **Readings stuck at ~4.095 V** — input is at or above the ADC's full-scale range; your divider ratio is too small for the battery voltage.
- **Readings are 0 or noisy** — confirm a common ground between the battery/divider, the ADS1115, and the ESP32.
- **Wrong roll/pitch after moving the device** (`ADS_IMU`) — recalibration requires the sensor stationary and level; if bad offsets were saved, erase flash (or change the EEPROM flag) to force a fresh calibration.

---

Built by **Kassam Dakhlalah** - Robotics & AI Developer, Dubai UAE. 
Portfolio: **[kassam-dakhlalah.com](https://kassam-dakhlalah.com)** | [CV](https://kassam-dakhlalah.com/assets/Kassam-Dakhlalah-CV.pdf)
