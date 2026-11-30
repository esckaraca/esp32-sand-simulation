# Sand Sim for a Round ESP32-S3 Display ⏳

A colorful falling-sand simulation for the **Waveshare ESP32-S3-Touch-LCD-1.28** (round 240×240 touch display with built-in IMU). Tilt the device and the sand flows that way.

## Controls

| Action | What happens |
|---|---|
| Tilt the device | Sand flows with gravity (accelerometer) |
| Tap the screen | Switch color palette (rainbow → purple → yellow/orange → green → blue) |
| Hold for 1 second | Refill the sand from scratch |
| Flick your wrist quickly | Sand bursts like fireworks, then falls back (gyroscope) |

## Hardware

- [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/esp32-s3-touch-lcd-1.28.htm)
  - GC9A01 round display, CST816S touch, QMI8658 IMU
- No extra wiring needed, everything is on the board.

## Setup (Arduino IDE)

1. Install the **esp32** board package by Espressif (core **3.x**).
2. Install the library **"GFX Library for Arduino"** by moononournation (Library Manager).
3. Open `esp32-sand-simulation.ino`.
4. Board: **ESP32S3 Dev Module**, then upload.

## Sand flows the wrong way?

Every board ends up mounted a little differently. If the sand moves in the wrong direction, change these at the top of `esp32-sand-simulation.ino`:

```cpp
#define SWAP_XY  true
#define INV_X    false
#define INV_Y    true
```

Open the Serial Monitor at **115200** baud. It prints the raw accelerometer values, FPS and burst events, which helps you figure out the right combination.

## Tweaking

- `esp32-sand-simulation.ino`
  - `SUBSTEPS`: higher = faster flowing sand
  - `BURST_DPS`: wrist speed (deg/s) needed for a burst. Raise it if it bursts too easily.
  - `HOLD_MS`: how long to hold for a refill
- `sand.h`
  - `N`: number of sand grains (default 1100)
  - `SPREAD`: higher = flows like water, lower = steeper sand piles
  - `ELAST`: bounciness on impact

## How it works

The screen is split into a 60×60 grid, each cell drawn as a 4×4 pixel "LED dot". Everything outside the circle counts as a wall. Each grain has its own position and velocity, gravity comes from the IMU, and the frame is drawn into a framebuffer and pushed to the display in one go.

Feel free to open an issue if something is unclear.

---

Made by [@esckaraca](https://github.com/esckaraca) 💜 · MIT License
