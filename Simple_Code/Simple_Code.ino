/*
 * Simple_Code.ino
 *
 * Purpose  : Minimal example — reads channel A0 of an ADS1115 16-bit ADC
 *            and prints the measured voltage once per second.
 * Board    : ESP32 (uses Wire.begin(SDA, SCL) with custom pins)
 * Wiring   : ADS1115 VDD -> 3.3V, GND -> GND,
 *            SDA -> GPIO 21, SCL -> GPIO 22, ADDR -> GND (I2C address 0x48),
 *            voltage to measure -> A0.
 *            NOTE: A0 must never exceed VDD + 0.3V, regardless of gain.
 * Library  : "Adafruit ADS1X15" (Arduino Library Manager)
 * Serial   : 115200 baud
 */

#include <Wire.h>
#include <Adafruit_ADS1X15.h>

// I2C configuration
const int I2C_SDA_PIN = 21;
const int I2C_SCL_PIN = 22;
const uint8_t ADS_I2C_ADDRESS = 0x48; // ADDR pin tied to GND

// GAIN_ONE => full-scale ±4.096V, 1 LSB = 0.125 mV
const float ADS_FULL_SCALE_V = 4.096;
const float ADS_MAX_COUNTS   = 32768.0; // 2^15 (signed 16-bit result)

const unsigned long READ_INTERVAL_MS = 1000;

Adafruit_ADS1115 ads;

void setup() {
  Serial.begin(115200);

  // Initialize I2C with custom pins (SDA = 21, SCL = 22)
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

  if (!ads.begin(ADS_I2C_ADDRESS)) {
    Serial.println("ADS1115 not found at 0x48. Check connections and ADDR pin!");
    while (1) { delay(1000); }
  }

  ads.setGain(GAIN_ONE);  // ±4.096V range (enough for 3.3V)
  Serial.println("ADS1115 ready (no voltage divider)");
}

void loop() {
  int16_t adc0 = ads.readADC_SingleEnded(0);
  if (adc0 < 0) adc0 = 0; // single-ended input cannot be negative; clamp noise around 0V

  // Convert ADC reading to actual voltage (GAIN_ONE: 0.125 mV per count)
  float voltage = adc0 * ADS_FULL_SCALE_V / ADS_MAX_COUNTS;

  Serial.print("Battery Voltage: ");
  Serial.print(voltage, 3);
  Serial.println(" V");

  delay(READ_INTERVAL_MS);
}
