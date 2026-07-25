/*
 * ADS1115_Viewer_v1.ino
 *
 * Purpose  : Interactive battery-voltage monitor. Prompts on the Serial
 *            Monitor for the R1/R2 values of an external voltage divider,
 *            then continuously prints the measured (A0) and computed
 *            battery voltage.
 * Board    : ESP32 (uses Wire.begin(SDA, SCL) with custom pins)
 * Wiring   : ADS1115 VDD -> 3.3V, GND -> GND,
 *            SDA -> GPIO 18, SCL -> GPIO 19, ADDR -> GND (I2C address 0x48),
 *            Battery + -> R1 -> A0 -> R2 -> GND (A0 reads the divider tap).
 *            NOTE: the divider tap (A0) must never exceed VDD + 0.3V.
 * Library  : "Adafruit ADS1X15" (Arduino Library Manager)
 * Serial   : 115200 baud — the sketch waits for user input at startup,
 *            so open the Serial Monitor to proceed.
 */

#include <Wire.h>
#include <Adafruit_ADS1X15.h>

// I2C configuration
const int I2C_SDA_PIN = 18;
const int I2C_SCL_PIN = 19;
const uint8_t ADS_I2C_ADDRESS = 0x48; // ADDR pin tied to GND

// GAIN_ONE => full-scale ±4.096V, 1 LSB = 0.125 mV
const float ADS_FULL_SCALE_V = 4.096;
const float ADS_MAX_COUNTS   = 32768.0; // 2^15 (signed 16-bit result)

// Sanity limit for user-entered resistor values
const float R_MAX_OHMS = 10000000.0; // 10 MOhm

const unsigned long READ_INTERVAL_MS = 1000;

Adafruit_ADS1115 ads;

float R1 = 0.0;
float R2 = 0.0;
bool useVoltageDivider = true;

void flushSerial() {
  while (Serial.available() > 0) {
    Serial.read();
  }
}

void waitForUserInput() {
  Serial.println("🔧 Enter resistor values for voltage divider (in Ohms):");

  // Get R1
  Serial.print("R1 (connected to battery +): ");
  while (!Serial.available()) {
    delay(10);
  }
  R1 = Serial.parseFloat();
  Serial.println(R1);
  flushSerial(); // Clear remaining characters

  // Get R2
  Serial.print("R2 (connected between R1 and GND): ");
  while (!Serial.available()) {
    delay(10);
  }
  R2 = Serial.parseFloat();
  Serial.println(R2);
  flushSerial(); // Clear remaining characters

  // Check for invalid values (parseFloat returns 0 on timeout/garbage)
  if (!(R1 > 0) || !(R2 > 0) || R1 > R_MAX_OHMS || R2 > R_MAX_OHMS) {
    Serial.println("⚠️ Warning: One or both resistor values are zero, negative, or out of range.");
    Serial.println("➡️ Proceeding without voltage divider. Direct battery voltage will be measured.");
    useVoltageDivider = false;
    return;
  }

  // Confirm from user
  Serial.println("⚠️ Ensure the divider tap (A0 node) never exceeds the ADS1115 supply voltage + 0.3V.");
  Serial.print("Do you confirm these resistor values are safe? (y/n): ");
  while (!Serial.available()) {
    delay(10);
  }
  char confirm = Serial.read();
  Serial.println(confirm);
  flushSerial();

  if (confirm != 'y' && confirm != 'Y') {
    Serial.println("➡️ Proceeding without voltage divider.");
    useVoltageDivider = false;
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("⚡ Battery Voltage Monitor using ADS1115 + ESP32 ⚡");

  waitForUserInput();

  // Start I2C on custom pins (SDA = 18, SCL = 19)
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

  if (!ads.begin(ADS_I2C_ADDRESS)) {
    Serial.println("❌ ADS1115 not detected at 0x48. Check your wiring and ADDR pin!");
    while (1) { delay(1000); }
  }

  ads.setGain(GAIN_ONE); // ±4.096V range (suitable for battery voltage)
  Serial.println("✅ ADS1115 Initialized.\n");

  // Display voltage range if using voltage divider
  if (useVoltageDivider) {
    float voltage_ratio = (R1 + R2) / R2;
    float Vmax = ADS_FULL_SCALE_V * voltage_ratio; // Max measurable voltage based on ADC range
    float Vmin = 0.0; // Min measurable voltage (ground)
    Serial.print("📏 Voltage Divider Range: Vmin = ");
    Serial.print(Vmin, 3);
    Serial.print(" V, Vmax = ");
    Serial.print(Vmax, 3);
    Serial.println(" V\n");
  }
}

void loop() {
  int16_t adc0 = ads.readADC_SingleEnded(0);
  if (adc0 < 0) adc0 = 0; // single-ended input cannot be negative; clamp noise around 0V
  float v_measured = adc0 * ADS_FULL_SCALE_V / ADS_MAX_COUNTS; // in volts (GAIN_ONE: 0.125 mV/count)
  float battery_voltage = v_measured;
  float voltage_ratio = 1.0;

  if (useVoltageDivider) {
    voltage_ratio = (R1 + R2) / R2;
    battery_voltage = v_measured * voltage_ratio;
  }

  Serial.print("📏 Measured Voltage (ADS1115): ");
  Serial.print(v_measured, 3);
  Serial.print(" V | ");

  Serial.print("🔋 Battery Voltage: ");
  Serial.print(battery_voltage, 3);
  Serial.print(" V");

  if (useVoltageDivider) {
    Serial.print(" | Divider Ratio: ");
    Serial.print(voltage_ratio, 2);
    Serial.print(" | Vmin: 0.000 V, Vmax: ");
    Serial.print(ADS_FULL_SCALE_V * voltage_ratio, 3);
    Serial.print(" V");
  } else {
    Serial.print(" | ⚠️ No Voltage Divider Used");
  }

  Serial.println();
  delay(READ_INTERVAL_MS);
}
