/*
 * ADS_IMU.ino
 *
 * Purpose  : Combined battery-voltage (ADS1115) and orientation (MPU6050)
 *            monitor. Prompts on the Serial Monitor for voltage-divider
 *            resistor values, calibrates the IMU (offsets persisted in
 *            EEPROM), then prints battery voltage, filtered accel/gyro data
 *            and complementary-filter roll/pitch estimates once per second.
 * Board    : ESP32 (uses both hardware I2C controllers + EEPROM emulation)
 * Wiring   : ADS1115 : VDD -> 3.3V, GND -> GND, SDA -> GPIO 18,
 *                      SCL -> GPIO 19, ADDR -> GND (I2C address 0x48),
 *                      Battery + -> R1 -> A0 -> R2 -> GND (divider tap on A0)
 *            MPU6050 : VCC -> 3.3V, GND -> GND, SDA -> GPIO 21,
 *                      SCL -> GPIO 22, AD0 -> GND (I2C address 0x68)
 * Libraries: "Adafruit ADS1X15", "Adafruit MPU6050",
 *            "Adafruit Unified Sensor" (Arduino Library Manager);
 *            EEPROM (bundled with the ESP32 Arduino core)
 * Serial   : 115200 baud — the sketch waits for user input at startup,
 *            so open the Serial Monitor to proceed.
 */

#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <EEPROM.h>

// I2C configuration
const int ADS_SDA_PIN = 18;
const int ADS_SCL_PIN = 19;
const int MPU_SDA_PIN = 21;
const int MPU_SCL_PIN = 22;
const uint8_t ADS_I2C_ADDRESS = 0x48; // ADDR pin tied to GND
const uint8_t MPU_I2C_ADDRESS = 0x68; // AD0 pin tied to GND

// GAIN_ONE => full-scale ±4.096V, 1 LSB = 0.125 mV
const float ADS_FULL_SCALE_V = 4.096;
const float ADS_MAX_COUNTS   = 32768.0; // 2^15 (signed 16-bit result)

// Sanity limit for user-entered resistor values
const float R_MAX_OHMS = 10000000.0; // 10 MOhm

const float GRAVITY_MS2 = 9.80665; // standard gravity, used to remove g from Z accel

// Auto-recalibration settings
const unsigned long RECAL_CHECK_INTERVAL_MS = 300000; // check every 5 minutes
const float LEVEL_THRESHOLD_DEG = 5.0; // only recalibrate when roughly level (Z up)

const unsigned long LOOP_DELAY_MS = 1000;

// Initialize ADS1115
Adafruit_ADS1115 ads;

// Initialize MPU6050
Adafruit_MPU6050 mpu;

// Second hardware I2C controller for the MPU6050 (SDA=21, SCL=22).
// Must be bus 1: the global `Wire` object already uses controller 0,
// so TwoWire(0) here would clash with Wire.begin(18, 19) below.
TwoWire I2C_MPU = TwoWire(1);

// ADS1115 Voltage Divider Variables
float R1 = 0.0;
float R2 = 0.0;
bool useVoltageDivider = true;

// MPU6050 Calibration Offsets
float accelOffsetX = 0, accelOffsetY = 0, accelOffsetZ = 0;
float gyroOffsetX = 0, gyroOffsetY = 0, gyroOffsetZ = 0;
bool isCalibrated = false;

// MPU6050 Complementary Filter Variables
float roll = 0, pitch = 0;
const float alpha = 0.98; // Complementary filter weight (0.98 for gyro, 0.02 for accel)

// MPU6050 Moving Average Filter Variables
const int WINDOW_SIZE = 5;
float accelXBuffer[WINDOW_SIZE], accelYBuffer[WINDOW_SIZE], accelZBuffer[WINDOW_SIZE];
float gyroXBuffer[WINDOW_SIZE], gyroYBuffer[WINDOW_SIZE], gyroZBuffer[WINDOW_SIZE];
int bufferIndex = 0;
int bufferFill = 0; // number of valid samples in the buffers (saturates at WINDOW_SIZE)

// EEPROM Addresses for MPU6050 Calibration
#define EEPROM_CALIB_FLAG 0
#define EEPROM_ACCEL_X 4
#define EEPROM_ACCEL_Y 8
#define EEPROM_ACCEL_Z 12
#define EEPROM_GYRO_X 16
#define EEPROM_GYRO_Y 20
#define EEPROM_GYRO_Z 24
#define EEPROM_SIZE 64

void flushSerial() {
  while (Serial.available() > 0) {
    Serial.read();
  }
}

void waitForUserInput() {
  Serial.println("🔧 Enter resistor values for voltage divider (in Ohms):");
  Serial.print("R1 (connected to battery +): ");
  while (!Serial.available()) {
    delay(10);
  }
  R1 = Serial.parseFloat();
  Serial.println(R1);
  flushSerial();

  Serial.print("R2 (connected to R1 and GND): ");
  while (!Serial.available()) {
    delay(10);
  }
  R2 = Serial.parseFloat();
  Serial.println(R2);
  flushSerial();

  // Check for invalid values (parseFloat returns 0 on timeout/garbage)
  if (!(R1 > 0) || !(R2 > 0) || R1 > R_MAX_OHMS || R2 > R_MAX_OHMS) {
    Serial.println("⚠️ Warning: One or both resistor values are zero, negative, or out of range.");
    Serial.println("➡️ Proceeding without voltage divider. Direct battery voltage will be measured.");
    useVoltageDivider = false;
    return;
  }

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

void loadCalibration() {
  if (EEPROM.read(EEPROM_CALIB_FLAG) == 1) {
    EEPROM.get(EEPROM_ACCEL_X, accelOffsetX);
    EEPROM.get(EEPROM_ACCEL_Y, accelOffsetY);
    EEPROM.get(EEPROM_ACCEL_Z, accelOffsetZ);
    EEPROM.get(EEPROM_GYRO_X, gyroOffsetX);
    EEPROM.get(EEPROM_GYRO_Y, gyroOffsetY);
    EEPROM.get(EEPROM_GYRO_Z, gyroOffsetZ);
    isCalibrated = true;
    Serial.println("✅ Loaded MPU6050 calibration from EEPROM");
  }
}

void saveCalibration() {
  EEPROM.write(EEPROM_CALIB_FLAG, 1);
  EEPROM.put(EEPROM_ACCEL_X, accelOffsetX);
  EEPROM.put(EEPROM_ACCEL_Y, accelOffsetY);
  EEPROM.put(EEPROM_ACCEL_Z, accelOffsetZ);
  EEPROM.put(EEPROM_GYRO_X, gyroOffsetX);
  EEPROM.put(EEPROM_GYRO_Y, gyroOffsetY);
  EEPROM.put(EEPROM_GYRO_Z, gyroOffsetZ);
  EEPROM.commit();
  Serial.println("✅ Saved MPU6050 calibration to EEPROM");
}

// NOTE: assumes the sensor is stationary and level with Z pointing up
// (gravity is subtracted from the Z axis only).
void calibrateIMU() {
  const int numSamples = 1000;
  float accelXSum = 0, accelYSum = 0, accelZSum = 0;
  float gyroXSum = 0, gyroYSum = 0, gyroZSum = 0;

  Serial.println("🔧 Calibrating MPU6050... Keep sensor stationary.");
  for (int i = 0; i < numSamples; i++) {
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    accelXSum += a.acceleration.x;
    accelYSum += a.acceleration.y;
    accelZSum += a.acceleration.z - GRAVITY_MS2; // Adjust for gravity (Z up)
    gyroXSum += g.gyro.x;
    gyroYSum += g.gyro.y;
    gyroZSum += g.gyro.z;
    delay(2);
  }

  accelOffsetX = accelXSum / numSamples;
  accelOffsetY = accelYSum / numSamples;
  accelOffsetZ = accelZSum / numSamples;
  gyroOffsetX = gyroXSum / numSamples;
  gyroOffsetY = gyroYSum / numSamples;
  gyroOffsetZ = gyroZSum / numSamples;

  saveCalibration();
  isCalibrated = true;

  Serial.println("✅ MPU6050 Calibration complete!");
  Serial.print("Accel Offsets (X, Y, Z): ");
  Serial.print(accelOffsetX, 2); Serial.print(", ");
  Serial.print(accelOffsetY, 2); Serial.print(", ");
  Serial.print(accelOffsetZ, 2); Serial.println(" m/s^2");
  Serial.print("Gyro Offsets (X, Y, Z): ");
  Serial.print(gyroOffsetX, 2); Serial.print(", ");
  Serial.print(gyroOffsetY, 2); Serial.print(", ");
  Serial.print(gyroOffsetZ, 2); Serial.println(" rad/s");
}

float movingAverage(float* buffer, float newValue) {
  buffer[bufferIndex] = newValue;
  // Average only over the samples collected so far, so the first readings
  // are not dragged toward the zero-initialized buffer contents.
  int count = (bufferFill < WINDOW_SIZE) ? bufferFill + 1 : WINDOW_SIZE;
  float sum = 0;
  for (int i = 0; i < count; i++) {
    sum += buffer[i];
  }
  return sum / count;
}

bool checkCalibrationNeeded() {
  const int checkSamples = 50;
  float accelXSum = 0, accelYSum = 0, accelZSum = 0;
  float accelXSumSq = 0, accelYSumSq = 0, accelZSumSq = 0;

  for (int i = 0; i < checkSamples; i++) {
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    accelXSum += a.acceleration.x;
    accelYSum += a.acceleration.y;
    accelZSum += a.acceleration.z;
    accelXSumSq += a.acceleration.x * a.acceleration.x;
    accelYSumSq += a.acceleration.y * a.acceleration.y;
    accelZSumSq += a.acceleration.z * a.acceleration.z;
    delay(2);
  }

  float varianceX = (accelXSumSq / checkSamples) - pow(accelXSum / checkSamples, 2);
  float varianceY = (accelYSumSq / checkSamples) - pow(accelYSum / checkSamples, 2);
  float varianceZ = (accelZSumSq / checkSamples) - pow(accelZSum / checkSamples, 2);

  const float varianceThreshold = 0.01;
  return (varianceX < varianceThreshold && varianceY < varianceThreshold && varianceZ < varianceThreshold);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("⚡ Battery Voltage & IMU Monitor using ADS1115 + MPU6050 + ESP32 ⚡");

  // ESP32 EEPROM emulation requires explicit begin() before read/write
  EEPROM.begin(EEPROM_SIZE);

  // Initialize I2C buses
  I2C_MPU.begin(MPU_SDA_PIN, MPU_SCL_PIN); // MPU6050 on SDA=21, SCL=22 (controller 1)
  Wire.begin(ADS_SDA_PIN, ADS_SCL_PIN);    // ADS1115 on SDA=18, SCL=19 (controller 0)

  // Initialize ADS1115
  waitForUserInput();
  if (!ads.begin(ADS_I2C_ADDRESS, &Wire)) {
    Serial.println("❌ ADS1115 not detected at 0x48. Check your wiring and ADDR pin!");
    while (1) { delay(1000); }
  }
  ads.setGain(GAIN_ONE); // ±4.096V range
  Serial.println("✅ ADS1115 Initialized.");

  if (useVoltageDivider) {
    float voltage_ratio = (R1 + R2) / R2;
    float Vmax = ADS_FULL_SCALE_V * voltage_ratio;
    float Vmin = 0.0;
    Serial.print("📏 Voltage Divider Range: Vmin = ");
    Serial.print(Vmin, 3);
    Serial.print(" V, Vmax = ");
    Serial.print(Vmax, 3);
    Serial.println(" V\n");
  }

  // Initialize MPU6050
  if (!mpu.begin(MPU_I2C_ADDRESS, &I2C_MPU)) {
    Serial.println("❌ Failed to find MPU6050 chip at 0x68. Check your wiring and AD0 pin!");
    while (1) { delay(1000); }
  }
  Serial.println("✅ MPU6050 Found!");
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  // Initialize MPU6050 moving average buffers
  for (int i = 0; i < WINDOW_SIZE; i++) {
    accelXBuffer[i] = accelYBuffer[i] = accelZBuffer[i] = 0;
    gyroXBuffer[i] = gyroYBuffer[i] = gyroZBuffer[i] = 0;
  }

  // Load MPU6050 calibration
  loadCalibration();
  if (!isCalibrated) {
    calibrateIMU();
  }

  Serial.println("✅ Setup complete!");
}

void loop() {
  static unsigned long lastUpdate = 0;
  unsigned long now = millis();
  float dt = (lastUpdate > 0) ? (now - lastUpdate) / 1000.0 : 0;
  lastUpdate = now;

  // ADS1115 Voltage Reading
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
  Serial.print(" V | 🔋 Battery Voltage: ");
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

  // MPU6050 Reading
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  if (isnan(a.acceleration.x) || isnan(a.acceleration.y) || isnan(a.acceleration.z) ||
      isnan(g.gyro.x) || isnan(g.gyro.y) || isnan(g.gyro.z) ||
      isnan(temp.temperature)) {
    Serial.println("❌ Error: Invalid MPU6050 sensor data");
  } else {
    // Apply calibration offsets
    float accelX = a.acceleration.x - accelOffsetX;
    float accelY = a.acceleration.y - accelOffsetY;
    float accelZ = a.acceleration.z - accelOffsetZ;
    float gyroX = g.gyro.x - gyroOffsetX;
    float gyroY = g.gyro.y - gyroOffsetY;
    float gyroZ = g.gyro.z - gyroOffsetZ;

    // Apply moving average filter
    accelX = movingAverage(accelXBuffer, accelX);
    accelY = movingAverage(accelYBuffer, accelY);
    accelZ = movingAverage(accelZBuffer, accelZ);
    gyroX = movingAverage(gyroXBuffer, gyroX);
    gyroY = movingAverage(gyroYBuffer, gyroY);
    gyroZ = movingAverage(gyroZBuffer, gyroZ);
    bufferIndex = (bufferIndex + 1) % WINDOW_SIZE; // wrap to avoid overflow/negative index
    if (bufferFill < WINDOW_SIZE) {
      bufferFill++;
    }

    // Complementary filter for orientation
    // (gyro rates are in rad/s; converted to °/s before integrating over dt)
    float accelRoll = atan2(accelY, accelZ) * 180 / PI;
    float accelPitch = atan(-accelX / sqrt(accelY * accelY + accelZ * accelZ)) * 180 / PI;
    roll = alpha * (roll + gyroX * dt * 180 / PI) + (1 - alpha) * accelRoll;
    pitch = alpha * (pitch + gyroY * dt * 180 / PI) + (1 - alpha) * accelPitch;

    // Print MPU6050 data
    Serial.print("Acceleration X: ");
    Serial.print(accelX, 2);
    Serial.print(", Y: ");
    Serial.print(accelY, 2);
    Serial.print(", Z: ");
    Serial.print(accelZ, 2);
    Serial.println(" m/s^2");

    Serial.print("Rotation X: ");
    Serial.print(gyroX, 2);
    Serial.print(", Y: ");
    Serial.print(gyroY, 2);
    Serial.print(", Z: ");
    Serial.print(gyroZ, 2);
    Serial.println(" rad/s");

    Serial.print("Rotation X: ");
    Serial.print(gyroX * 180 / PI, 2);
    Serial.print(", Y: ");
    Serial.print(gyroY * 180 / PI, 2);
    Serial.print(", Z: ");
    Serial.print(gyroZ * 180 / PI, 2);
    Serial.println(" °/s");

    Serial.print("Estimated Roll: ");
    Serial.print(roll, 2);
    Serial.println(" °");

    Serial.print("Estimated Pitch: ");
    Serial.print(pitch, 2);
    Serial.println(" °");

    Serial.print("Temperature: ");
    Serial.print(temp.temperature, 2);
    Serial.println(" °C");
  }

  // Check if MPU6050 recalibration is needed (every 5 minutes).
  // Only recalibrate when the sensor is stationary AND roughly level:
  // calibrateIMU() assumes Z points up, so recalibrating while the board
  // rests at an angle would absorb the tilt into the accel offsets and
  // zero out the reported roll/pitch. Note each recalibration also
  // rewrites the EEPROM-stored offsets.
  static unsigned long lastCalibrationCheck = 0;
  if (now - lastCalibrationCheck > RECAL_CHECK_INTERVAL_MS) {
    if (checkCalibrationNeeded() &&
        fabs(roll) < LEVEL_THRESHOLD_DEG && fabs(pitch) < LEVEL_THRESHOLD_DEG) {
      Serial.println("🔧 Sensor appears stationary and level. Recalibrating MPU6050...");
      calibrateIMU();
    }
    lastCalibrationCheck = now;
  }

  Serial.println("---");
  delay(LOOP_DELAY_MS); // Update every 1 second
}
