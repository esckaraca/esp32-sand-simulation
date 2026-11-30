// esckaraca — sand simulation core
// The screen is split into a 60x60 grid, each cell is 4x4 pixels (LED dot look).
// Everything outside the round screen counts as a wall.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <math.h>

namespace sand {

// ---- Settings ----
const int GW = 60, GH = 60;   // grid size (cells)
const int CELL = 4;           // pixels per cell (60*4 = 240)
const int N = 1100;           // number of sand grains
const int SC = 256;           // 1 cell = 256 sub-units
const int MAXV = 256;         // at most 1 cell per frame
const int GRAV = 30;          // velocity added per frame at 1g
const float SWIRL = 0.0f;     // (unused)
const float FLING = 0.0f;     // (unused)
const float BURST_FLOAT = 0.97f;   // how much gravity is reduced right after a burst (hang time)
const float BURST_FADE = 0.96f;    // how fast gravity returns to normal (closer to 1 = floats longer)
const int BURST_HOLD = 40;         // steps with no gravity after a burst (sand flies freely)
const int ELAST = 40;         // velocity kept on impact (0-256), low = more sand-like
const int JIT = 3;            // small randomness, helps grains slide
const int SPREAD = 140;        // sideways slide chance (0-255): high = flows like water, low = steep sand piles

const uint16_t OFF_DOT = 0x2104;   // unlit LED (dark gray)
const uint16_t OFF_EDGE = 0x1082;

const int16_t FREE = -1, WALL = -2;

struct Grain { int16_t x, y, vx, vy; uint16_t color; uint8_t t; };  // t: grain's stripe position (0-255)

Grain g[N];
int16_t occ[GH][GW];   // -1 free, -2 wall, >=0 grain index
int count = 0;
int16_t order[N];
float GX = 0, GY = 1;   // last gravity direction (normalized)
float FX[N], FY[N];     // per-grain force direction this frame (normalized)
float lowG = 0;         // reduced gravity after a burst (1 = weakest, 0 = normal)
int burstHold = 0;       // number of zero-gravity steps left after a burst


static uint32_t rs = 0x9E3779B9;
inline int rnd(int lo, int hi) {
  rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5;
  return lo + (int)(rs % (uint32_t)(hi - lo + 1));
}

inline uint16_t rgb565(int r, int g, int b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

inline uint16_t hsv565(float h, float s, float v) {
  h = fmodf(h, 360.0f);
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c;
  float r, gg, b;
  if (h < 60)       { r = c; gg = x; b = 0; }
  else if (h < 120) { r = x; gg = c; b = 0; }
  else if (h < 180) { r = 0; gg = c; b = x; }
  else if (h < 240) { r = 0; gg = x; b = c; }
  else if (h < 300) { r = x; gg = 0; b = c; }
  else              { r = c; gg = 0; b = x; }
  return rgb565((int)((r + m) * 255), (int)((gg + m) * 255), (int)((b + m) * 255));
}

inline uint16_t dim(uint16_t c) { return (c >> 1) & 0x7BEF; }

// ---- Color palettes: each one is a hue range (hue start, hue end) ----
// Cycled in order on tap: rainbow, purple, yellow-orange, green, blue
struct Palette { float h0, h1, s; };
const Palette PALETTES[] = {
  {  0, 300, 0.85f},   // rainbow (RGB)
  {255, 320, 0.80f},   // purple - pink
  { 10,  58, 0.95f},   // orange - yellow
  { 75, 165, 0.85f},   // green
  {180, 245, 0.90f},   // blue
};
const int PALETTE_COUNT = sizeof(PALETTES) / sizeof(PALETTES[0]);
int palette = 0;

void applyPalette() {
  const Palette &P = PALETTES[palette];
  for (int i = 0; i < count; i++) {
    float t = g[i].t / 255.0f;
    // vary brightness slightly so the stripes stand out
    float v = (palette == 0) ? 1.0f : 0.65f + 0.35f * (0.5f + 0.5f * sinf(t * 18.0f));
    g[i].color = hsv565(P.h0 + (P.h1 - P.h0) * t, P.s, v);
  }
}

void nextPalette() {
  palette = (palette + 1) % PALETTE_COUNT;
  applyPalette();
}

void init() {
  // round wall
  float c = (GW - 1) / 2.0f, r = GW / 2.0f - 0.6f;
  for (int y = 0; y < GH; y++)
    for (int x = 0; x < GW; x++) {
      float dx = x - c, dy = y - c;
      occ[y][x] = (dx * dx + dy * dy <= r * r) ? FREE : WALL;
    }

  // fill sand from the bottom up (start as if settled)
  count = 0;
  int minY = GH, maxY = 0;
  for (int y = GH - 1; y >= 0 && count < N; y--)
    for (int x = 0; x < GW && count < N; x++) {
      if (occ[y][x] != FREE) continue;
      Grain &p = g[count];
      p.x = x * SC + SC / 2; p.y = y * SC + SC / 2;
      p.vx = p.vy = 0;
      occ[y][x] = count++;
      if (y < minY) minY = y;
      if (y > maxY) maxY = y;
    }

  for (int i = 0; i < count; i++) { order[i] = i; FX[i] = 0; FY[i] = 1; }

  // colors: rainbow stripes by row
  for (int i = 0; i < count; i++) {
    int y = g[i].y / SC;
    float t = (float)(maxY - y) / (float)(maxY - minY + 1);
    g[i].t = (uint8_t)(t * 255.0f);
  }
  applyPalette();
}

inline int bounce(int v) { return -v * ELAST / 256; }

void moveGrain(int i) {
  Grain &p = g[i];
  int nx = p.x + p.vx, ny = p.y + p.vy;
  if (nx < 0) nx = 0; if (nx >= GW * SC) nx = GW * SC - 1;
  if (ny < 0) ny = 0; if (ny >= GH * SC) ny = GH * SC - 1;
  int ox = p.x / SC, oy = p.y / SC, cx = nx / SC, cy = ny / SC;

  if (ox == cx && oy == cy) { p.x = nx; p.y = ny; return; }   // stayed in the same cell

  auto moveTo = [&](int x, int y) {
    occ[oy][ox] = FREE;
    occ[y / SC][x / SC] = i;
    p.x = x; p.y = y;
  };

  if (occ[cy][cx] == FREE) { moveTo(nx, ny); return; }

  bool mx = cx != ox, my = cy != oy;
  if (mx && my) {
    // diagonal move blocked: try sliding along the faster axis first
    bool xFirst = abs(p.vx) >= abs(p.vy);
    if (xFirst) {
      if (occ[oy][cx] == FREE) { moveTo(nx, p.y); p.vy = (lowG > 0.3f) ? p.vy : bounce(p.vy); return; }
      if (occ[cy][ox] == FREE) { moveTo(p.x, ny); p.vx = (lowG > 0.3f) ? p.vx : bounce(p.vx); return; }
    } else {
      if (occ[cy][ox] == FREE) { moveTo(p.x, ny); p.vx = (lowG > 0.3f) ? p.vx : bounce(p.vx); return; }
      if (occ[oy][cx] == FREE) { moveTo(nx, p.y); p.vy = (lowG > 0.3f) ? p.vy : bounce(p.vy); return; }
    }
  }
  // during a burst: the grain ahead is flying too, so don't bounce back, wait your turn
  if (lowG > 0.3f) {
    if (occ[cy][cx] >= 0) return;
    p.vx = bounce(p.vx); p.vy = bounce(p.vy);   // hit a wall
    return;
  }
  // stuck: slide to a free neighbor close to the gravity direction (sand pile flow)
  static const int8_t DX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
  static const int8_t DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
  float best = -1.0f; int bk = -1;
  for (int k = 0; k < 8; k++) {
    int tx = ox + DX[k], ty = oy + DY[k];
    if (tx < 0 || ty < 0 || tx >= GW || ty >= GH || occ[ty][tx] != FREE) continue;
    if (DX[k] && DY[k] && occ[oy][tx] != FREE && occ[ty][ox] != FREE) continue;  // don't squeeze through diagonals
    float d = (DX[k] * FX[i] + DY[k] * FY[i]) * ((DX[k] && DY[k]) ? 0.7071f : 1.0f);
    if (d < -0.05f) continue;                 // no climbing up
    if (d < 0.3f && rnd(0, 255) > SPREAD) continue;   // spread sideways only sometimes
    d += rnd(0, 20) * 0.001f;   // pick randomly on ties
    if (d > best) { best = d; bk = k; }
  }
  if (bk >= 0) {
    int tx = ox + DX[bk], ty = oy + DY[bk];
    moveTo(tx * SC + SC / 2, ty * SC + SC / 2);
    p.vx = p.vx / 2; p.vy = p.vy / 2;
    return;
  }
  p.vx = bounce(p.vx); p.vy = bounce(p.vy);
}

// Burst: sand shoots outward from the center of the pile and against gravity.
// power: strength between 0 and 1
void burst(float power) {
  if (power > 1) power = 1;
  float cx = 0, cy = 0;
  for (int i = 0; i < count; i++) { cx += g[i].x; cy += g[i].y; }
  cx /= count; cy /= count;
  for (int i = 0; i < count; i++) {
    Grain &p = g[i];
    float dx = p.x - cx, dy = p.y - cy;
    float l = sqrtf(dx * dx + dy * dy) + 1.0f;
    float k = (0.8f + rnd(0, 20) / 100.0f) * (0.7f + 0.3f * power) * MAXV;
    // outward + up (against gravity)
    float vx = dx / l * 0.7f - GX * 1.0f + rnd(-35, 35) / 100.0f;
    float vy = dy / l * 0.7f - GY * 1.0f + rnd(-35, 35) / 100.0f;
    float vl = sqrtf(vx * vx + vy * vy) + 0.001f;
    p.vx = (int16_t)(vx / vl * k);
    p.vy = (int16_t)(vy / vl * k);
  }
  lowG = 1.0f;
  burstHold = (int)(BURST_HOLD * (0.6f + 0.4f * power));
}

// gx, gy: gravity in screen coordinates (in g). x right, y down.
// w: rotation speed around the screen axis (rad/s, from gyro). 0 = not rotating.
void step(float gx, float gy, float w = 0.0f) {
  if (burstHold > 0) {              // burst: sand first flies with no gravity
    burstHold--;
    gx = 0; gy = 0;
  } else if (lowG > 0.01f) {        // then gravity slowly comes back
    float sc = 1.0f - BURST_FLOAT * lowG;
    gx *= sc; gy *= sc;
    lowG *= BURST_FADE;
  } else lowG = 0;
  const float C = GW * SC / 2.0f, R = GW * SC / 2.0f;
  float wt = -w * SWIRL;            // sand lags behind while the device rotates
  float wc = w * w * FLING;
  for (int i = 0; i < count; i++) {
    Grain &p = g[i];
    float fx = gx * GRAV, fy = gy * GRAV;
    if (w != 0.0f) {
      float dx = (p.x - C) / R, dy = (p.y - C) / R;   // position relative to center (-1..1)
      fx += -dy * wt + dx * wc;
      fy +=  dx * wt + dy * wc;
    }
    float fl = sqrtf(fx * fx + fy * fy);
    if (fl > 0.5f) { FX[i] = fx / fl; FY[i] = fy / fl; } else { FX[i] = GX; FY[i] = GY; }
    int vx = p.vx + (int)fx + rnd(-JIT, JIT);
    int vy = p.vy + (int)fy + rnd(-JIT, JIT);
    int v2 = vx * vx + vy * vy;
    if (v2 > MAXV * MAXV) {
      float k = MAXV / sqrtf((float)v2);
      vx = (int)(vx * k); vy = (int)(vy * k);
    }
    p.vx = vx; p.vy = vy;
  }
  float gl = sqrtf(gx * gx + gy * gy);
  if (gl > 0.15f) { GX = gx / gl; GY = gy / gl; }
  // grains furthest along gravity move first (insertion sort, nearly sorted)
  for (int a = 1; a < count; a++) {
    int16_t id = order[a];
    float key = g[id].x * GX + g[id].y * GY;
    int b = a - 1;
    while (b >= 0 && g[order[b]].x * GX + g[order[b]].y * GY < key) { order[b + 1] = order[b]; b--; }
    order[b + 1] = id;
  }
  // during a burst sand flies upward: topmost grains move first
  if (lowG > 0.3f) for (int k = count - 1; k >= 0; k--) moveGrain(order[k]);
  else             for (int k = 0; k < count; k++) moveGrain(order[k]);
}

// draw as LED dots into the 240x240 RGB565 framebuffer
void render(uint16_t *fb) {
  const int W = GW * CELL;
  for (int cy = 0; cy < GH; cy++)
    for (int cx = 0; cx < GW; cx++) {
      int16_t o = occ[cy][cx];
      if (o == WALL) continue;
      uint16_t c = (o >= 0) ? g[o].color : OFF_DOT;
      uint16_t e = (o >= 0) ? dim(c) : OFF_EDGE;
      uint16_t *p = fb + (cy * CELL) * W + cx * CELL;
      p[0] = e; p[1] = c; p[2] = e;  p += W;
      p[0] = c; p[1] = c; p[2] = c;  p += W;
      p[0] = e; p[1] = c; p[2] = e;
    }
}

}  // namespace sand
