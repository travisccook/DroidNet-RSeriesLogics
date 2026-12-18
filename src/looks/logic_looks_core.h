// DroidNet: the logics' own looks, ids 125 to 135 (fork-owned). Copyright (c) 2026 Travis Cook.
// SPDX-License-Identifier: LGPL-2.1-only
//
// Ten looks for the front and rear logic displays, the same ideas as the PSI Pro fork's ESP32 looks (DroidNet-PSIPro,
// include/psi_looks.h) and numbered after them: logic id = 100 + the PSI's mode, so 0T35 on a PSI and ~RTLE1135... on
// a logic are the same boot. The four events keep the PSI's lengths and phase times, so one stored WCB command that
// starts both PSIs and both logics plays as one moment.
//
//   id  look       what it does                                                    length
//  125  heartbeat  a double thump about 70 a minute, spreading out from the centre  until the next command
//  126  breathe    the whole display fading slowly up and down, every 4.5 s         until the next command
//  127  rain       drops falling down the front's columns; a data stream along the  until the next command
//                  rear's rows
//  128  glitch     a steady display hit by bursts of corruption                     4 s, then the default look
//  129  ripple     rings spreading from random points                               until the next command
//  131  scanner    a beam sweeping back and forth with a fading trail, lighting     until the next command
//                  blips as it passes
//  132  warp       streaks racing out from the centre, a white flash, a fade        5.5 s, then the default look
//  133  stars      twinkling stars and now and then a shooting star                 until the next command
//  134  brownout   flicker, a sag into dim amber with LEDs dropping out, near-dark, 5 s, then the default look
//                  a halting recovery
//  135  boot       each LED in turn, a white bar, red, green, blue, then the        4.6 s, then the default look
//                  display's colours
//
// The command is upstream's ~RTLE: display, id, colour digit, speed digit, seconds (LEECSNN, README_UPSTREAM.md), so
// ~RTLE11350000 boots the front logics and ~RTLE21350000 the rear. An id of 100 or more needs its display digit: the
// engine reads a 9-character LE command's first digit as the display (LogicEngine.h, handleCommand), so one line
// cannot start both displays.
//   * Colour digit: 0 is the display's own colours (front blue and white, rear green and yellow); 1 to 9 are
//     upstream's colours (red, orange, yellow, green, cyan, blue, purple, magenta, pink), with a paler second colour.
//     The heartbeat is red unless a colour is given; boot's colour test and the brownout's amber stay as they are.
//   * Speed digit: 5 (or 0) is the normal pace; lower is faster, higher slower, as upstream's speeds are. It changes
//     the looks that run until the next command; the events keep the PSI's timing.
//   * Seconds: the engine ends any look after them. An event given more seconds than its own length repeats (glitch,
//     brownout), cruises at speed before it fades (warp) or holds its last picture (boot) until then.
//
// Everything here is plain C++ on a pixel buffer, no Arduino, FastLED or Reeltwo, so the host suite runs it as the
// board does (test/host/test_logic_looks.cpp). LogicLooks.h puts it on the engine. Every look is drawn from the time
// since it started, not from a frame count, and its dice are its own (a seeded xorshift), so a test can replay it.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

namespace logiclooks {

enum : uint8_t {
  HEARTBEAT = 125, BREATHE = 126, RAIN = 127, GLITCH = 128, RIPPLE = 129,
  SCANNER = 131, WARP = 132, STARS = 133, BROWNOUT = 134, BOOT = 135
};
static const uint8_t FIRST = HEARTBEAT, LAST = BOOT;
static const int MAX_W = 32, MAX_H = 10, MAX_N = MAX_W * MAX_H;   // the largest display the engine drives
static const uint32_t GLITCH_MS = 4000, WARP_MS = 5500, BROWNOUT_MS = 5000, BOOT_MS = 4600;   // the PSI's

inline bool isLook(unsigned id) { return id >= FIRST && id <= LAST && id != 130; }
inline bool isEvent(unsigned id) { return id == GLITCH || id == WARP || id == BROWNOUT || id == BOOT; }
inline uint32_t naturalMs(unsigned id) {
  return id == GLITCH ? GLITCH_MS : id == WARP ? WARP_MS : id == BROWNOUT ? BROWNOUT_MS : id == BOOT ? BOOT_MS : 0;
}

struct Px { uint8_t r, g, b; };
typedef Px Frame[MAX_H][MAX_W];

// What a selection asks for. w and h are clamped to MAX_W and MAX_H; rear chooses the default colours.
struct Params {
  uint8_t id = 0, w = 8, h = 10;
  bool rear = false;
  uint8_t colour = 0;    // the LE command's colour digit, 0..9
  uint8_t speed = 0;     // its speed digit, 0..9
  uint8_t seconds = 0;   // its seconds, 0..99 (0: the look's own length)
  uint32_t seed = 1;
};

// ---- small helpers --------------------------------------------------------------------------------------------------
static const float TAU = 6.2831853f;
struct RGBf { float r, g, b; };
inline RGBf rgb(float r, float g, float b) { RGBf c = { r, g, b }; return c; }
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline RGBf scale(RGBf c, float k) { return rgb(c.r * k, c.g * k, c.b * k); }
inline RGBf mix(RGBf a, RGBf b, float f) { f = clamp01(f); return rgb(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f); }
inline RGBf add(RGBf a, RGBf b) { return rgb(a.r + b.r, a.g + b.g, a.b + b.b); }
// v squared: a level that reads as even steps to the eye on LEDs.
inline RGBf dim(RGBf c, float v) { v = clamp01(v); return scale(c, v * v); }
inline float smooth(float a, float b, float x) { const float t = clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); }
inline Px toPx(RGBf c) {
  Px p;
  p.r = (uint8_t)(clamp01(c.r) * 255.0f + 0.5f); p.g = (uint8_t)(clamp01(c.g) * 255.0f + 0.5f);
  p.b = (uint8_t)(clamp01(c.b) * 255.0f + 0.5f);
  return p;
}
static const RGBf WHITE = { 1, 1, 1 }, BLACK = { 0, 0, 0 };
// "now is at or past then", across the 32-bit millisecond counter's wrap.
inline bool due(uint32_t t, uint32_t at) { return (int32_t)(t - at) >= 0; }
// A phase in radians (rate in radians a second) kept to one turn in double precision, so a look left running for
// days stays smooth (a float of the milliseconds loses it after about a day).
inline float phase(double ms, double perSec) { return (float)fmod(ms * perSec / 1000.0, (double)TAU); }

struct Rng {
  uint32_t s = 1;
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  // lo..hi-1, as Arduino's random(lo, hi)
  int32_t range(int32_t lo, int32_t hi) { return hi <= lo ? lo : lo + (int32_t)(next() % (uint32_t)(hi - lo)); }
  float unit() { return (next() >> 8) * (1.0f / 16777216.0f); }
  float range(float lo, float hi) { return lo + (hi - lo) * unit(); }
};

// ---- the state of one display's look ---------------------------------------------------------------------------------
struct Drop { float head, speed, tail; };
struct Ring { float cx, cy; uint32_t born; bool on, second; };
struct Streak { float ox, oy, dx, dy, rho, k; bool on; };
struct Blip { uint16_t led; uint32_t lit; uint8_t sweeps; };

struct State {
  Params p;
  int w = 8, h = 10, n = 80;
  bool wide = false;       // a strip-like display (the rear): lanes run along its length
  RGBf prim, sec;          // the display's two colours
  float pace = 1;          // the speed digit as a rate
  Rng rng;
  uint32_t lastMs = 0;
  bool started = false;
  // The paced clock: the look's time scaled by the speed digit, advanced by each frame's step so it never jumps when
  // the engine's 32-bit millisecond clock wraps (every 49.7 days). 64 bits, so it never wraps itself; the schedules
  // take it modulo 2^32 and compare with due(), which crosses that wrap smoothly.
  uint64_t paced = 0;
  double pacedFrac = 0;
  // The "logic texture" glitch, brownout and boot draw on: each LED a colour (prim or sec) and a slow shimmer.
  uint8_t texSec[MAX_N], texPh[MAX_N], texRate[MAX_N];
  uint16_t order[MAX_N];   // the LEDs in a random order (brownout's dropouts, the blips, the stars)
  union {
    struct { Drop d[2 * MAX_H > MAX_W ? 2 * MAX_H : MAX_W]; int lanes, perLane; } rain;
    struct { Px frame[MAX_N]; uint32_t burstAt, burstEnd, frameAt; } glitch;
    struct { Ring r[6]; uint32_t nextAt; bool second; } ripple;
    struct { float lit[MAX_N]; float lastPos; Blip b[6]; int nb; } scan;
    struct { Streak s[24]; float spawn; } warp;
    struct { uint8_t w[MAX_N], ph[MAX_N], tint[MAX_N]; uint32_t shootAt, shootStart; bool shooting; float sx, sy, dx, dy; } stars;
    struct { uint32_t flickAt; float flickLevel; int16_t off[8]; } brown;
  } u;
};

// ---- geometry --------------------------------------------------------------------------------------------------------
inline float cxOf(const State& s) { return (s.w - 1) * 0.5f; }
inline float cyOf(const State& s) { return (s.h - 1) * 0.5f; }
// 0 at the centre, 1 at the farthest LED. On a strip, the distance along it only.
inline float radiusN(const State& s, int x, int y) {
  const float dx = x - cxOf(s), dy = y - cyOf(s);
  if (s.wide) return fabsf(dx) / (cxOf(s) > 0 ? cxOf(s) : 1);
  const float far = sqrtf(cxOf(s) * cxOf(s) + cyOf(s) * cyOf(s));
  return sqrtf(dx * dx + dy * dy) / (far > 0 ? far : 1);
}

inline RGBf digitColour(uint8_t c) {
  switch (c) {
    case 1: return rgb(1.00f, 0.00f, 0.00f);   // red
    case 2: return rgb(1.00f, 0.40f, 0.00f);   // orange
    case 3: return rgb(1.00f, 0.85f, 0.00f);   // yellow
    case 4: return rgb(0.00f, 1.00f, 0.10f);   // green
    case 5: return rgb(0.00f, 0.90f, 1.00f);   // cyan
    case 6: return rgb(0.05f, 0.20f, 1.00f);   // blue
    case 7: return rgb(0.55f, 0.00f, 1.00f);   // purple
    case 8: return rgb(1.00f, 0.00f, 0.80f);   // magenta
    case 9: return rgb(1.00f, 0.35f, 0.55f);   // pink
    default: return WHITE;
  }
}

inline void shuffle(State& s) {
  for (int i = 0; i < s.n; i++) s.order[i] = (uint16_t)i;
  for (int i = s.n - 1; i > 0; i--) { const int j = s.rng.range(0, i + 1); const uint16_t t = s.order[i]; s.order[i] = s.order[j]; s.order[j] = t; }
}

// The texture at time t: what the display shows "normally" in these looks.
inline RGBf texture(const State& s, int i, uint32_t t) {
  const float w = 0.4f + s.texRate[i] * (1.4f / 255.0f);
  const float k = 0.5f + 0.5f * sinf(phase(t, w) + s.texPh[i] * (TAU / 256.0f));
  return dim(s.texSec[i] ? s.sec : s.prim, 0.55f + 0.45f * k);
}

// ---- setup -----------------------------------------------------------------------------------------------------------
inline void rainDrop(State& s, Drop& d, bool first, int len) {
  const bool wide = s.wide;
  d.speed = wide ? s.rng.range(9.0f, 18.0f) : s.rng.range(5.0f, 10.0f);   // LEDs a second
  d.tail = wide ? s.rng.range(3.0f, 7.0f) : s.rng.range(2.0f, 4.5f);
  d.head = first ? s.rng.range(-(float)len, (float)len) : -s.rng.range(0.5f, wide ? 10.0f : 5.0f);
}
inline void blipPlace(State& s, Blip& b) {
  for (int tries = 0; tries < 50; tries++) {
    b.led = (uint16_t)s.rng.range(0, s.n);
    const int x = b.led % s.w, y = b.led / s.w;
    bool taken = false;                                    // one blip an LED
    for (int k = 0; k < s.u.scan.nb; k++) if (&s.u.scan.b[k] != &b && s.u.scan.b[k].led == b.led) taken = true;
    if (!taken && radiusN(s, x, y) > 0.2f) break;
  }
  b.lit = 0; b.sweeps = (uint8_t)s.rng.range(2, 5);
}

inline void begin(State& s, const Params& p) {
  memset((void*)&s, 0, sizeof s);
  s.p = p;
  s.w = p.w < 1 ? 1 : p.w > MAX_W ? MAX_W : p.w;
  s.h = p.h < 1 ? 1 : p.h > MAX_H ? MAX_H : p.h;
  s.n = s.w * s.h;
  s.wide = s.w >= 2 * s.h;
  s.rng.s = p.seed ? p.seed : 0x9E3779B9u;
  if (p.colour >= 1 && p.colour <= 9) { s.prim = digitColour(p.colour); s.sec = mix(s.prim, WHITE, 0.55f); }
  else if (p.rear) { s.prim = rgb(0.05f, 0.85f, 0.15f); s.sec = rgb(1.0f, 0.75f, 0.0f); }   // green and yellow
  else { s.prim = rgb(0.10f, 0.35f, 1.0f); s.sec = rgb(0.85f, 0.90f, 1.0f); }               // blue and white
  const uint8_t sp = (p.speed == 0) ? 5 : p.speed;
  s.pace = powf(1.6f, (5 - (int)sp) * 0.5f);       // 1 at 5; about 2.6 at 1 and 0.4 at 9
  for (int i = 0; i < s.n; i++) {
    s.texSec[i] = (uint8_t)(s.rng.range(0, 10) < 3);
    s.texPh[i] = (uint8_t)s.rng.range(0, 256);
    s.texRate[i] = (uint8_t)s.rng.range(0, 256);
  }
  shuffle(s);
  switch (p.id) {
    case RAIN: {
      s.u.rain.lanes = s.wide ? s.h : s.w;
      s.u.rain.perLane = s.wide ? 2 : 1;
      const int len = s.wide ? s.w : s.h;
      for (int i = 0; i < s.u.rain.lanes * s.u.rain.perLane; i++) rainDrop(s, s.u.rain.d[i], true, len);
      break;
    }
    case GLITCH:
      s.u.glitch.burstAt = (uint32_t)s.rng.range(150, 600);
      s.u.glitch.burstEnd = s.u.glitch.burstAt + (uint32_t)s.rng.range(60, 260);
      break;
    case RIPPLE:
      s.u.ripple.nextAt = 0;
      break;
    case SCANNER:
      s.u.scan.nb = s.n >= 60 ? 6 : 4;
      for (int i = 0; i < s.u.scan.nb; i++) s.u.scan.b[i].led = 0xFFFF;   // none placed yet
      for (int i = 0; i < s.u.scan.nb; i++) blipPlace(s, s.u.scan.b[i]);
      s.u.scan.lastPos = 0;
      break;
    case STARS: {
      const int count = s.n * 35 / 100;
      for (int k = 0; k < count; k++) {
        const int i = s.order[k];
        s.u.stars.w[i] = (uint8_t)s.rng.range(1, 256);
        s.u.stars.ph[i] = (uint8_t)s.rng.range(0, 256);
        const int32_t r = s.rng.range(0, 8);
        s.u.stars.tint[i] = (uint8_t)(r < 2 ? 1 : r == 2 ? 2 : 0);
      }
      s.u.stars.shootAt = (uint32_t)s.rng.range(1500, 4000);
      break;
    }
    case BROWNOUT:
      for (int k = 0; k < 8; k++) s.u.brown.off[k] = -1;
      break;
    default: break;
  }
}

// ---- the looks -------------------------------------------------------------------------------------------------------
inline float beatEnv(float dt) {   // one thump: 40 ms up, then an exponential fall
  if (dt < 0) return 0;
  if (dt < 40) return dt / 40.0f;
  return expf(-(dt - 40) / 170.0f);
}
inline void drawHeartbeat(State& s, double tt, Frame out) {
  const float period = 860.0f;
  const RGBf c = (s.p.colour >= 1 && s.p.colour <= 9) ? s.prim : rgb(1.0f, 0.04f, 0.10f);
  const float tp0 = (float)fmod(tt, (double)period);
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const float tp = fmodf(tp0 - radiusN(s, x, y) * 150.0f + period, period);   // the beat spreads outward
    float b = beatEnv(tp) + 0.6f * beatEnv(tp - 250.0f) + 0.6f * beatEnv(tp + period - 250.0f);
    out[y][x] = toPx(dim(c, 0.10f + 0.90f * clamp01(b)));
  }
}
inline void drawBreathe(State& s, double tt, Frame out) {
  const float period = 4500.0f;
  const float t0 = (float)fmod(tt, (double)period);
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const float ph = (t0 - radiusN(s, x, y) * 350.0f) / period;   // the centre leads the edge a little
    const float v = 0.5f - 0.5f * cosf(TAU * ph);
    out[y][x] = toPx(dim(s.prim, 0.15f + 0.85f * v));
  }
}
inline void drawRain(State& s, float dt, Frame out) {
  const int lanes = s.u.rain.lanes, per = s.u.rain.perLane, len = s.wide ? s.w : s.h;
  for (int i = 0; i < lanes * per; i++) {
    Drop& d = s.u.rain.d[i];
    d.head += d.speed * dt;
    if (d.head - d.tail > len) rainDrop(s, d, false, len);
  }
  const RGBf headCol = mix(s.prim, s.sec, 0.75f);   // white-headed on the front, yellow on the rear
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    // On the front the drops fall down a column; on the rear they stream right to left along a row.
    const int lane = s.wide ? y : x;
    const float pos = s.wide ? (float)(s.w - 1 - x) : (float)y;
    RGBf c = BLACK;
    for (int k = 0; k < per; k++) {
      const Drop& d = s.u.rain.d[lane * per + k];
      const float behind = d.head - pos;
      if (behind < -0.5f) continue;
      RGBf v;
      if (behind < 0.5f) v = dim(headCol, 1.0f - fabsf(behind) * 0.6f);
      else v = dim(s.prim, 1.0f - (behind - 0.5f) / d.tail);
      c = rgb(fmaxf(c.r, v.r), fmaxf(c.g, v.g), fmaxf(c.b, v.b));
    }
    out[y][x] = toPx(c);
  }
}
inline void glitchFrame(State& s, uint32_t t) {
  Px* f = s.u.glitch.frame;
  const int32_t kind = s.rng.range(0, 4);
  for (int i = 0; i < s.n; i++) f[i] = toPx(scale(texture(s, i, t), 0.6f));
  if (kind == 0) {                       // tears: rows torn off, shifted sideways, recoloured
    for (int k = s.rng.range(1, s.wide ? 3 : 4); k > 0; k--) {
      const int row = s.rng.range(0, s.h), shift = s.rng.range(1, s.w), from = s.rng.range(0, s.w / 2 + 1);
      const RGBf c = s.rng.range(0, 2) ? s.sec : WHITE;
      Px moved[MAX_W];
      for (int x = 0; x < s.w; x++) moved[(x + shift) % s.w] = f[row * s.w + x];
      for (int x = 0; x < s.w; x++)
        f[row * s.w + x] = x >= from ? toPx(mix(rgb(moved[x].r / 255.0f, moved[x].g / 255.0f, moved[x].b / 255.0f), c, 0.6f)) : moved[x];
    }
  } else if (kind == 1) {                // noise: a third of the display scrambled
    for (int i = 0; i < s.n; i++) {
      if (s.rng.range(0, 3)) continue;
      const int32_t k = s.rng.range(0, 4);
      f[i] = toPx(k == 0 ? WHITE : k == 1 ? s.sec : k == 2 ? BLACK : s.prim);
    }
  } else if (kind == 2) {                // dropout: dark but for a band across it
    const int along = s.wide ? s.w : s.h, band = along >= 16 ? along / 6 : 2;
    const int at = s.rng.range(0, along - band + 1);
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
      const int v = s.wide ? x : y;
      if (v < at || v >= at + band) f[y * s.w + x] = toPx(BLACK);
      else f[y * s.w + x] = toPx(s.prim);
    }
  } else {                               // banded: rows of the two colours, full on
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) f[y * s.w + x] = toPx((y & 1) ? s.prim : s.sec);
  }
}
inline void drawGlitch(State& s, uint32_t t, Frame out) {
  if (due(t, s.u.glitch.burstEnd) && due(t, s.u.glitch.burstAt)) {   // the burst is over: plan the next one
    s.u.glitch.burstAt = t + (uint32_t)s.rng.range(200, 900);
    s.u.glitch.burstEnd = s.u.glitch.burstAt + (uint32_t)s.rng.range(60, 260);
  }
  const bool burst = due(t, s.u.glitch.burstAt) && !due(t, s.u.glitch.burstEnd);
  if (burst) {
    if (s.u.glitch.frameAt == 0 || due(t, s.u.glitch.frameAt)) {     // a new corruption every 40 to 80 ms
      glitchFrame(s, t);
      s.u.glitch.frameAt = t + (uint32_t)s.rng.range(40, 80);
      if (s.u.glitch.frameAt == 0) s.u.glitch.frameAt = 1;
    }
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) out[y][x] = s.u.glitch.frame[y * s.w + x];
    return;
  }
  s.u.glitch.frameAt = 0;
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) out[y][x] = toPx(scale(texture(s, y * s.w + x, t), 0.6f));
  if (s.rng.range(0, 5) == 0) { const int i = s.rng.range(0, s.n); out[i / s.w][i % s.w] = toPx(WHITE); }   // a stray pixel
}
inline void drawRipple(State& s, double tt, Frame out) {
  const uint32_t t = (uint32_t)fmod(tt, 4294967296.0);
  const float life = 1800.0f;
  const float speed = 0.5f * (s.w > s.h ? s.w : s.h);   // LEDs a second: across half the display's length in 1 s
  if (due(t, s.u.ripple.nextAt)) {
    for (Ring& r : s.u.ripple.r) {
      if (r.on && (float)(t - r.born) < life) continue;
      const int i = s.rng.range(0, s.n);
      r.cx = (float)(i % s.w); r.cy = (float)(i / s.w); r.born = t; r.on = true;
      r.second = s.u.ripple.second; s.u.ripple.second = !s.u.ripple.second;
      break;
    }
    s.u.ripple.nextAt = t + (uint32_t)s.rng.range(600, 1500);
  }
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    RGBf c = scale(s.prim, 0.04f);
    for (const Ring& r : s.u.ripple.r) {
      if (!r.on) continue;
      const float age = (float)(t - r.born);
      if (age >= life) continue;
      const float dx = x - r.cx, dy = y - r.cy;
      const float off = (sqrtf(dx * dx + dy * dy) - speed * age / 1000.0f) / 0.8f;
      const float fade = 1.0f - age / life;
      c = add(c, scale(r.second ? s.sec : s.prim, expf(-off * off) * fade * fade));
    }
    out[y][x] = toPx(c);
  }
}
inline void drawScanner(State& s, double tt, float dtMs, Frame out) {
  // The beam runs along the display's length: across the rear's columns, down and up the front's rows.
  const int along = s.wide ? s.w : s.h;
  const float sweep = 400.0f + along * 30.0f;              // ms one way: 1.24 s on the rear's 28, 0.7 s on the front
  const float cyc = (float)fmod(tt, (double)(2 * sweep));
  const float pos = (cyc < sweep ? cyc / sweep : 2.0f - cyc / sweep) * (along - 1);
  const uint32_t t = (uint32_t)fmod(tt, 4294967296.0);
  const float decay = expf(-dtMs / 100.0f);                // the trail: a 100 ms fade
  for (int i = 0; i < s.n; i++) s.u.scan.lit[i] *= decay;
  const float lo = fminf(pos, s.u.scan.lastPos) - 0.5f, hi = fmaxf(pos, s.u.scan.lastPos) + 0.5f;
  const bool first = !s.started;
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const float v = (float)(s.wide ? x : y);
    if (first ? fabsf(v - pos) <= 0.5f : (v >= lo && v <= hi)) {
      s.u.scan.lit[y * s.w + x] = 1.0f;
      for (int k = 0; k < s.u.scan.nb; k++) {              // a blip lights as the beam passes it
        Blip& b = s.u.scan.b[k];
        if (b.led != y * s.w + x || first) continue;
        if (b.lit && (uint32_t)(t - b.lit) < 200u) continue;   // the same pass
        if (b.lit && --b.sweeps == 0) blipPlace(s, b);
        else b.lit = t ? t : 1;
      }
    }
  }
  s.u.scan.lastPos = pos;
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const int i = y * s.w + x;
    RGBf c = dim(s.prim, 0.05f + 0.95f * s.u.scan.lit[i]);
    for (int k = 0; k < s.u.scan.nb; k++) {
      const Blip& b = s.u.scan.b[k];
      if (b.led != i || !b.lit) continue;
      const float e = expf(-(float)(uint32_t)(t - b.lit) / 1200.0f);
      c = mix(c, s.sec, e * e);                            // toward the second colour, never brighter than it
    }
    out[y][x] = toPx(c);
  }
}
// Stars streak outward faster and faster, the display flashes white at the jump, and the streaks fade out. On the
// rear they race from the middle to both ends along the rows; on the front, out from the centre in every direction.
static const float WARP_JUMP = 3600.0f, WARP_FLASH = 300.0f, WARP_FADE = 1600.0f;
inline void drawWarp(State& s, uint32_t t, float dt, uint32_t lenMs, Frame out) {
  const float tf = (float)t;
  const float len = lenMs ? (float)lenMs : 1e9f;
  const float fadeFrom = len - WARP_FADE;
  const float unit = 0.5f * (s.wide ? s.w : (s.w > s.h ? s.w : s.h)) / 3.0f;   // the PSI's radius is 3 rows
  float speed = tf < WARP_JUMP ? 0.5f + 8.5f * powf(tf / WARP_JUMP, 2.2f) : 9.0f;   // PSI rows a second
  const float spawnRate = (3.0f + speed * 2.0f) * (s.wide ? s.h / 2.0f : 1.6f);
  s.u.warp.spawn += spawnRate * dt;
  while (s.u.warp.spawn >= 1.0f) {
    s.u.warp.spawn -= 1.0f;
    for (Streak& k : s.u.warp.s) {
      if (k.on) continue;
      k.on = true; k.k = s.rng.range(0.7f, 1.3f); k.rho = s.rng.range(0.1f, 0.6f) * unit;
      if (s.wide) { k.ox = cxOf(s); k.oy = (float)s.rng.range(0, s.h); k.dx = s.rng.range(0, 2) ? 1.0f : -1.0f; k.dy = 0; }
      else { const float a = s.rng.range(0.0f, TAU); k.ox = cxOf(s); k.oy = cyOf(s); k.dx = cosf(a); k.dy = sinf(a); }
      break;
    }
  }
  const float reach = (s.wide ? cxOf(s) : sqrtf(cxOf(s) * cxOf(s) + cyOf(s) * cyOf(s))) + 1.5f;
  for (Streak& k : s.u.warp.s) if (k.on && (k.rho += speed * unit * k.k * dt) > reach) k.on = false;
  const float trail = (0.25f + speed * 0.12f) * unit;
  const RGBf col = mix(s.prim, WHITE, 0.7f);
  float fade = 1.0f;
  if (tf >= fadeFrom) fade = clamp01(1.0f - (tf - fadeFrom) / WARP_FADE);
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    float lvl = 0;
    for (const Streak& k : s.u.warp.s) {
      if (!k.on) continue;
      const float px = x - k.ox, py = y - k.oy;
      const float al = px * k.dx + py * k.dy;               // along the streak's line
      if (al < 0) continue;
      const float lat = px * k.dy - py * k.dx;
      const float ahead = al - k.rho;                       // the head is at rho; its trail runs inward
      if (ahead > 0.4f || ahead < -trail) continue;
      const float wv = expf(-(lat * lat) / 0.35f) * (ahead > 0 ? 1.0f - ahead / 0.4f : 1.0f + ahead / trail);
      if (wv > lvl) lvl = wv;
    }
    RGBf c = scale(col, clamp01(lvl) * fade * fade);   // linear along the trail: longer streaks than dim()'s square
    if (tf >= WARP_JUMP && tf < WARP_JUMP + WARP_FLASH && len > WARP_JUMP)   // the jump
      c = mix(c, scale(WHITE, fade), 1.0f - (tf - WARP_JUMP) / WARP_FLASH);
    out[y][x] = toPx(c);
  }
}
inline void drawStars(State& s, double tt, Frame out) {
  const uint32_t t = (uint32_t)fmod(tt, 4294967296.0);
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const int i = y * s.w + x;
    if (!s.u.stars.w[i]) { out[y][x] = toPx(BLACK); continue; }
    const float rate = 0.6f + s.u.stars.w[i] * (1.6f / 255.0f);
    const float v = 0.5f + 0.5f * sinf(phase(tt, rate) + s.u.stars.ph[i] * (TAU / 256.0f));
    const RGBf c = s.u.stars.tint[i] == 1 ? mix(s.prim, WHITE, 0.3f) : s.u.stars.tint[i] == 2 ? s.sec : WHITE;
    out[y][x] = toPx(dim(c, 0.08f + 0.92f * powf(v, 4.0f)));
  }
  // A shooting star every 4 to 9 s: along a row of the rear, diagonally down the front.
  if (!s.u.stars.shooting && due(t, s.u.stars.shootAt)) {
    s.u.stars.shooting = true; s.u.stars.shootStart = t;
    if (s.wide) { s.u.stars.sy = (float)s.rng.range(0, s.h); s.u.stars.sx = -1; s.u.stars.dx = 1; s.u.stars.dy = 0; }
    else { s.u.stars.sx = (float)s.rng.range(-1, s.w / 2); s.u.stars.sy = -1; s.u.stars.dx = 0.75f; s.u.stars.dy = 1.0f; }
  }
  if (s.u.stars.shooting) {
    const float head = (float)(t - s.u.stars.shootStart) * (s.wide ? 15.0f : 10.0f) / 1000.0f;   // LEDs along its path
    const float tail = s.wide ? 4.0f : 2.5f;
    const float hx = s.u.stars.sx + s.u.stars.dx * head, hy = s.u.stars.sy + s.u.stars.dy * head;
    if (hx - s.u.stars.dx * tail > s.w + 1 || hy - s.u.stars.dy * tail > s.h + 1) {
      s.u.stars.shooting = false;
      s.u.stars.shootAt = t + (uint32_t)s.rng.range(4000, 9000);
    } else {
      const float nrm = sqrtf(s.u.stars.dx * s.u.stars.dx + s.u.stars.dy * s.u.stars.dy);
      for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
        const float px = x - s.u.stars.sx, py = y - s.u.stars.sy;
        const float al = (px * s.u.stars.dx + py * s.u.stars.dy) / nrm;
        const float lat = (px * s.u.stars.dy - py * s.u.stars.dx) / nrm;
        const float behind = head * nrm - al;   // head is in steps of (dx, dy); al and tail in LEDs
        if (behind < -0.5f || behind > tail || fabsf(lat) > 0.6f) continue;
        const float v = (1.0f - fabsf(lat) / 0.6f) * (behind < 0 ? 1.0f + behind * 2 : 1.0f - behind / tail);
        const Px o = out[y][x];
        const RGBf mixd = mix(rgb(o.r / 255.0f, o.g / 255.0f, o.b / 255.0f), WHITE, clamp01(v));
        out[y][x] = toPx(mixd);
      }
    }
  }
}
// One 5 s cycle, as the PSI's: normal, flicker, a sag into a dim amber with LEDs dropping out, near-dark with two
// stutters, a halting recovery, an overshoot, normal again. Longer lengths repeat the cycle.
inline void drawBrownout(State& s, uint32_t t, Frame out) {
  const float c = (float)(t % BROWNOUT_MS);
  const RGBf amber = rgb(1.0f, 0.35f, 0.04f);
  float level = 1.0f, warm = 0.0f, gone = 0.0f, over = 0.0f;
  bool flicker = false;
  if (c < 700) {
  } else if (c < 1700) {
    flicker = true;
  } else if (c < 2900) {
    const float k = smooth(1700, 2900, c);
    level = 0.85f - 0.73f * k; warm = 0.7f * k; gone = 0.4f * k;
  } else if (c < 3500) {
    level = 0.06f; warm = 0.7f; gone = 0.4f;
    if ((c >= 3100 && c < 3150) || (c >= 3300 && c < 3340)) level = 0.4f;   // two stutters
  } else if (c < 4300) {
    const float k = smooth(3500, 4300, c);
    level = 0.1f + 0.9f * k; warm = 0.7f * (1 - k); gone = 0.4f * (1 - k);
    if (c >= 3900 && c < 3980) level = 0.3f;                               // a hiccup on the way up
  } else if (c < 4450) {
    over = 1.0f - (c - 4300) / 150.0f;                                     // the overshoot
  }
  const int offs = s.n / 24 < 2 ? 2 : s.n / 24 > 8 ? 8 : s.n / 24;        // LEDs a flicker blinks out
  if (flicker) {
    if (due(t, s.u.brown.flickAt)) {     // a new level every 50 to 90 ms, held in between
      s.u.brown.flickAt = t + (uint32_t)s.rng.range(50, 90);
      s.u.brown.flickLevel = s.rng.range(0, 3) ? s.rng.range(0.3f, 0.9f) : 1.0f;
      for (int k = 0; k < offs; k++) s.u.brown.off[k] = s.rng.range(0, 2) ? (int16_t)s.rng.range(0, s.n) : (int16_t)-1;
    }
    level = s.u.brown.flickLevel;
  } else {
    for (int k = 0; k < 8; k++) s.u.brown.off[k] = -1;
  }
  const int out_ = (int)(gone * s.n + 0.5f);
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const RGBf base = mix(mix(texture(s, y * s.w + x, t), amber, warm), WHITE, 0.5f * over);
    out[y][x] = toPx(scale(base, level));   // linear: the near-dark still glows a little, as a sagging supply does
  }
  for (int k = 0; k < out_; k++) { const int i = s.order[k]; out[i / s.w][i % s.w] = toPx(BLACK); }
  for (int k = 0; k < 8; k++) { const int i = s.u.brown.off[k]; if (i >= 0 && i < s.n) out[i / s.w][i % s.w] = toPx(BLACK); }
}
// Dark; each LED lit in turn (a power-on test, in rows); a white bar down the front or across the rear; red, green and
// blue; a blink; then the display's colours fade in, and the default look takes over. Longer lengths hold them.
inline void drawBoot(State& s, uint32_t t, Frame out) {
  const RGBf dimWhite = rgb(0.24f, 0.24f, 0.24f);
  const float per = 1440.0f / s.n;                     // the pixel test takes 1.44 s whatever the display's size
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    const int i = y * s.w + x;
    RGBf c = BLACK;
    if (t < 300) {
    } else if (t < 1740) {
      const float on = i * per, k = (float)(t - 300);
      if (k >= on) c = mix(WHITE, dimWhite, (k - on) / 90.0f);
    } else if (t < 2340) {                             // the bar in 600 ms
      const int along = s.wide ? s.w : s.h;
      const float bar = (float)(t - 1740) / 600.0f * (along + 1) - 1.0f;
      const float d = fabsf((float)(s.wide ? x : y) - bar);
      c = d < 1.0f ? mix(WHITE, dimWhite, d) : dimWhite;
    } else if (t < 2790) {                             // red, green, blue: 150 ms each
      const uint32_t k = (t - 2340) / 150;
      c = k == 0 ? rgb(1, 0, 0) : k == 1 ? rgb(0, 1, 0) : rgb(0, 0, 1);
    } else if (t < 3090) {
    } else {                                           // the display's colours, in over 800 ms
      c = scale(texture(s, i, t), clamp01((float)(t - 3090) / 800.0f));
    }
    out[y][x] = toPx(c);
  }
}

// One frame of the look at `ms` since it started. Returns false once an event given no seconds has run its own length
// (the engine then goes back to its default look); every other look returns true and the engine ends it.
inline bool draw(State& s, uint32_t ms, Frame out) {
  const Params& p = s.p;
  const uint32_t lenMs = isEvent(p.id) ? (p.seconds ? (uint32_t)p.seconds * 1000u : naturalMs(p.id)) : 0;
  float dtMs = s.started ? (float)(uint32_t)(ms - s.lastMs) : 0.0f;
  if (dtMs > 100.0f) dtMs = 100.0f;
  const float dt = dtMs / 1000.0f;
  if (!s.started) {          // look time starts at 0, so the schedules set in begin() count from the look's start
    s.paced = 0;
    s.pacedFrac = 0;
  } else {
    const double adv = (double)(uint32_t)(ms - s.lastMs) * s.pace + s.pacedFrac;   // unclamped: schedules keep time
    const uint64_t whole = (uint64_t)adv;
    s.paced += whole;
    s.pacedFrac = adv - (double)whole;
  }
  const double tt = (double)s.paced + s.pacedFrac;   // the paced clock of the looks that run until the next command
  for (int y = 0; y < MAX_H; y++) for (int x = 0; x < MAX_W; x++) { out[y][x].r = out[y][x].g = out[y][x].b = 0; }
  switch (p.id) {
    case HEARTBEAT: drawHeartbeat(s, tt, out); break;
    case BREATHE:   drawBreathe(s, tt, out); break;
    case RAIN:      drawRain(s, dt * s.pace, out); break;
    case GLITCH:    drawGlitch(s, ms, out); break;
    case RIPPLE:    drawRipple(s, tt, out); break;
    case SCANNER:   drawScanner(s, tt, dtMs * s.pace, out); break;
    case WARP:      drawWarp(s, ms, dt, lenMs, out); break;
    case STARS:     drawStars(s, tt, out); break;
    case BROWNOUT:  drawBrownout(s, ms, out); break;
    case BOOT:      drawBoot(s, ms, out); break;
    default: break;
  }
  s.started = true;
  s.lastMs = ms;
  if (isEvent(p.id) && !p.seconds && ms >= lenMs) return false;
  return true;
}

}  // namespace logiclooks
