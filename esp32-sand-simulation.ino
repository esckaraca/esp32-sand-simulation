// esckaraca — colorful sand simulation for the ESP32-S3-Touch-LCD-1.28 (Waveshare)
// Tilt the device and the sand flows that way (accelerometer).
// Tap the screen: switch color palette (rainbow -> purple -> yellow/orange -> green -> blue).
// Hold the screen for 1 second: refill the sand from scratch.
// Flick your wrist quickly (gyroscope): sand bursts like fireworks, then falls back.
// Library: "GFX Library for Arduino" (moononournation)
// Board: ESP32S3 Dev Module, esp32 core 3.x
//
// ORIENTATION: If the sand flows the wrong way after the first upload,
// change the SWAP_XY / INV_X / INV_Y settings below. The Serial Monitor (115200)
// prints the raw accelerometer values, which helps.

#include <Wire.h>
#include <Arduino_GFX_Library.h>
#include "sand.h"

// Display pins
#define LCD_DC   8
#define LCD_CS   9
#define LCD_SCK  10
#define LCD_MOSI 11
#define LCD_MISO 12
#define LCD_RST  14
#define LCD_BL   2

// I2C: touch (CST816S) and IMU (QMI8658) share the same bus
#define I2C_SDA  6
#define I2C_SCL  7
#define TP_RST   13
#define TP_ADDR  0x15

// ---- Orientation settings ----
#define SWAP_XY  true
#define INV_X    false
#define INV_Y    true

// Simulation steps per frame: higher = faster flowing sand
#define SUBSTEPS 2

// How long to hold the screen to refill the sand (ms)
#define HOLD_MS   1000

// Gyro burst: sand bursts above this rotation speed (deg/s).
// Raise it if it bursts during normal tilting, lower it if it's hard to trigger.
#define BURST_DPS     250.0f
// Burst reaches full power at this speed
#define BURST_FULL    600.0f
// Minimum time between two bursts (ms)
#define BURST_MS      900

#define W 240
#define H 240

Arduino_DataBus *bus = new Arduino_ESP32SPI(LCD_DC, LCD_CS, LCD_SCK, LCD_MOSI, LCD_MISO);
Arduino_GFX *gfx = new Arduino_GC9A01(bus, LCD_RST, 0 /* rotation */, true /* IPS */);

uint16_t *fb = nullptr;

// ---------- I2C helpers ----------
void i2cWrite(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

bool i2cRead(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, n) != n) return false;
  for (int i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

// ---------- IMU (QMI8658) ----------
uint8_t imuAddr = 0;

bool imuBegin() {
  const uint8_t addrs[2] = {0x6B, 0x6A};
  for (uint8_t a : addrs) {
    uint8_t who = 0;
    if (i2cRead(a, 0x00, &who, 1) && who == 0x05) { imuAddr = a; break; }
  }
  if (!imuAddr) return false;
  i2cWrite(imuAddr, 0x60, 0xB0);   // reset
  delay(20);
  i2cWrite(imuAddr, 0x02, 0x40);   // CTRL1: address auto-increment, little endian
  i2cWrite(imuAddr, 0x03, 0x05);   // CTRL2: accel +-2g, ~235 Hz
  i2cWrite(imuAddr, 0x04, 0x55);   // CTRL3: gyro +-512 dps, ~235 Hz
  i2cWrite(imuAddr, 0x08, 0x03);   // CTRL7: accelerometer + gyroscope enabled
  delay(20);
  return true;
}

// raw acceleration in g
float gyroZ = 0;   // rotation around the screen axis (deg/s)

bool imuRead(float &ax, float &ay, float &az) {
  uint8_t b[12];
  if (!i2cRead(imuAddr, 0x35, b, 12)) return false;
  gyroZ = (int16_t)(b[11] << 8 | b[10]) / 64.0f;   // +-512 dps scale
  ax = (int16_t)(b[1] << 8 | b[0]) / 16384.0f;
  ay = (int16_t)(b[3] << 8 | b[2]) / 16384.0f;
  az = (int16_t)(b[5] << 8 | b[4]) / 16384.0f;
  return true;
}

// ---------- Touch ----------
void touchBegin() {
  pinMode(TP_RST, OUTPUT);
  digitalWrite(TP_RST, LOW);  delay(10);
  digitalWrite(TP_RST, HIGH); delay(50);
  i2cWrite(TP_ADDR, 0xFE, 0x01);   // disable auto sleep
}

bool touched() {
  uint8_t f = 0;
  return i2cRead(TP_ADDR, 0x02, &f, 1) && f > 0;
}

// ---------- Main loop ----------
float gx = 0, gy = 1;   // smoothed gravity (screen coordinates)

void setup() {
  Serial.begin(115200);

  pinMode(LCD_BL, OUTPUT);
  digitalWrite(LCD_BL, HIGH);

  if (!gfx->begin(80000000)) {
    Serial.println("Display init failed");
    while (true) delay(1000);
  }
  gfx->fillScreen(0x0000);

  fb = (uint16_t *)heap_caps_malloc(W * H * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!fb) fb = (uint16_t *)ps_malloc(W * H * 2);
  if (!fb) { Serial.println("Out of memory"); while (true) delay(1000); }
  memset(fb, 0, W * H * 2);

  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  touchBegin();
  if (!imuBegin()) Serial.println("IMU not found, sand will only fall down");

  sand::init();
}

void loop() {
  static uint32_t lastPrint = 0, frames = 0;
  static bool wasTouched = false;

  // gravity
  float ax = 0, ay = 0, az = 0;
  if (imuAddr && imuRead(ax, ay, az)) {
    float sx = SWAP_XY ? ay : ax;
    float sy = SWAP_XY ? ax : ay;
    if (INV_X) sx = -sx;
    if (INV_Y) sy = -sy;
    gx = gx * 0.6f + sx * 0.4f;   // reduce jitter
    gy = gy * 0.6f + sy * 0.4f;

  }

  // touch: short tap = change color, hold = refill the sand
  static uint32_t touchStart = 0;
  static bool holdDone = false;
  bool t = touched();
  if (t && !wasTouched) { touchStart = millis(); holdDone = false; }
  if (t && !holdDone && millis() - touchStart > HOLD_MS) {
    holdDone = true;
    sand::init();
    Serial.println("sand refilled");
  }
  if (!t && wasTouched && !holdDone) {
    sand::nextPalette();
    Serial.printf("palette %d\n", sand::palette);
  }
  wasTouched = t;

  // gyroscope: quick wrist flick triggers a burst (both directions count)
  static uint32_t lastBurst = 0;
  float dps = fabsf(gyroZ);
  if (dps > BURST_DPS && millis() - lastBurst > BURST_MS) {
    lastBurst = millis();
    float power = 0.5f + 0.5f * (dps - BURST_DPS) / (BURST_FULL - BURST_DPS);
    sand::burst(power);
    Serial.printf("burst! %.0f dps power %.2f\n", dps, power);
  }

  for (int i = 0; i < SUBSTEPS; i++) sand::step(gx, gy);
  sand::render(fb);
  gfx->draw16bitRGBBitmap(0, 0, fb, W, H);

  frames++;
  if (millis() - lastPrint > 1000) {
    Serial.printf("fps %lu | accel x %.2f y %.2f z %.2f | rotation %.0f dps\n", (unsigned long)frames, ax, ay, az, gyroZ);
    frames = 0;
    lastPrint = millis();
  }
}
