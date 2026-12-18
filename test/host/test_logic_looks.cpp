// DroidNet: host tests of the logics' own looks, ids 125 to 135 (src/looks/). Copyright (c) 2026 Travis Cook.
// SPDX-License-Identifier: LGPL-2.1-only
//
// Runs every look as the board does, a frame each 10 to 25 ms, on the front display (8 by 10) and on every rear size
// the engine has (16, 24 and 28 by 4, and 32 by 8), and checks what each should do: it draws and moves, events end
// at their own length or run on to the seconds given, the colour and speed digits, each look's own behaviour (the
// heartbeat's timing, the scanner reaching both ends, rain in every lane, a shooting star...), a look left running
// for weeks, and the engine adapter (LogicLooks.h): the effect object, the brightness, the end.
// run.sh stage 1L. LOGIC_LOOKS_DUMP=<dir> also writes a filmstrip of each look as a PPM, for a person to look at.
#define LOGIC_LOOKS_HOST 1
#include "../../src/looks/LogicLooks.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace logiclooks;

static int gFails = 0, gChecks = 0;
#define CHECK(cond, ...) do { gChecks++; if (!(cond)) { gFails++; printf("FAIL :%d  ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// The web page's sequence list, read from logic-sequences.h as WebPages.h reads it (name, value), values as text.
struct SeqEntry { const char* name; const char* val; };
static const SeqEntry kWebList[] = {
#define LOGICENGINE_SEQ(nam, val) { nam, #val },
#define BUILTIN_SEQ(nam, val) { nam, #val },
#include "../../logic-sequences.h"
#undef BUILTIN_SEQ
#undef LOGICENGINE_SEQ
};

struct Size { int w, h; bool rear; const char* name; };
static const Size kSizes[] = { { 8, 10, false, "front 8x10" }, { 28, 4, true, "rear 28x4" }, { 24, 4, true, "rear 24x4" },
                               { 16, 4, true, "rear 16x4" }, { 32, 8, true, "rear 32x8" } };
static const uint8_t kLooks[] = { HEARTBEAT, BREATHE, RAIN, GLITCH, RIPPLE, SCANNER, WARP, STARS, BROWNOUT, BOOT };

struct Shot { uint32_t t; std::vector<Px> px; bool more; };
// Run a look from 0 to ms, a frame every 10 to 25 ms (or exactly `step` when given), and keep every frame.
static std::vector<Shot> run(uint8_t id, const Size& z, uint32_t ms, uint8_t colour = 0, uint8_t speed = 0,
                             uint8_t seconds = 0, uint32_t seed = 7, uint32_t step = 0, uint32_t t0 = 0) {
  static State st; static Frame f;
  Params p; p.id = id; p.w = (uint8_t)z.w; p.h = (uint8_t)z.h; p.rear = z.rear; p.colour = colour; p.speed = speed;
  p.seconds = seconds; p.seed = seed;
  begin(st, p);
  Rng dice; dice.s = seed * 2654435761u + 1;
  std::vector<Shot> out;
  for (uint32_t t = 0; t <= ms; t += step ? step : (uint32_t)dice.range(10, 26)) {
    // a canary round the display: a look must never draw outside its w x h
    for (int y = 0; y < MAX_H; y++) for (int x = 0; x < MAX_W; x++) f[y][x] = Px{ 7, 7, 7 };
    const bool more = draw(st, t0 + t, f);
    Shot s; s.t = t; s.more = more;
    for (int y = 0; y < MAX_H; y++) for (int x = 0; x < MAX_W; x++) {
      if (x >= z.w || y >= z.h) {
        const Px& c = f[y][x];
        if (c.r || c.g || c.b) { CHECK(false, "look %d on %s drew outside the display at %d,%d", id, z.name, x, y); return out; }
      } else s.px.push_back(f[y][x]);
    }
    out.push_back(s);
    if (!more) break;
  }
  return out;
}
static int level(const Shot& s) {   // the field's mean of each LED's brightest channel, 0..255
  long sum = 0;
  for (const Px& c : s.px) sum += c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
  return s.px.empty() ? 0 : (int)(sum / (long)s.px.size());
}
static bool same(const Shot& a, const Shot& b) {
  for (size_t i = 0; i < a.px.size(); i++) if (a.px[i].r != b.px[i].r || a.px[i].g != b.px[i].g || a.px[i].b != b.px[i].b) return false;
  return true;
}
// Breaths: upward crossings of the middle of the field's range, more than 1 s apart.
static int breaths(const std::vector<Shot>& v) {
  int lo = 255, hi = 0; for (const Shot& s : v) { const int l = level(s); lo = l < lo ? l : lo; hi = l > hi ? l : hi; }
  const int mid = (lo + hi) / 2; int n = 0; uint32_t last = 0; bool below = level(v[0]) < mid;
  for (const Shot& s : v) { const int l = level(s); if (below && l >= mid && (n == 0 || s.t - last > 1000)) { n++; last = s.t; } below = l < mid; }
  return n;
}
static int maxChan(const std::vector<Shot>& v, int ch, uint32_t from = 0) {
  int m = 0;
  for (const Shot& s : v) if (s.t >= from) for (const Px& c : s.px) { const int k = ch == 0 ? c.r : ch == 1 ? c.g : c.b; if (k > m) m = k; }
  return m;
}

// ---- a filmstrip for a person (LOGIC_LOOKS_DUMP) ---------------------------------------------------------------------
static void dump(const char* dir, uint8_t id, const Size& z, uint32_t ms, uint32_t every) {
  std::vector<Shot> v = run(id, z, ms, 0, 0, 0, 7, 10);
  std::vector<const Shot*> pick;
  for (const Shot& s : v) if (s.t % every == 0) pick.push_back(&s);
  const int cell = 7, gap = 6, fw = z.w * cell, fh = z.h * cell;
  const int cols = z.w > 16 ? 4 : 10, rows = ((int)pick.size() + cols - 1) / cols;
  const int W = cols * (fw + gap) + gap, H = rows * (fh + gap) + gap;
  std::vector<unsigned char> img((size_t)W * H * 3, 18);
  for (size_t k = 0; k < pick.size(); k++) {
    const int ox = gap + (int)(k % cols) * (fw + gap), oy = gap + (int)(k / cols) * (fh + gap);
    for (int y = 0; y < z.h; y++) for (int x = 0; x < z.w; x++) {
      const Px& c = pick[k]->px[(size_t)y * z.w + x];
      for (int dy = 1; dy < cell - 1; dy++) for (int dx = 1; dx < cell - 1; dx++) {
        unsigned char* q = &img[(((size_t)(oy + y * cell + dy)) * W + ox + x * cell + dx) * 3];
        q[0] = c.r; q[1] = c.g; q[2] = c.b;
      }
      if (!z.rear && y == 4) for (int dx = 0; dx < cell; dx++) { unsigned char* q = &img[(((size_t)(oy + 5 * cell)) * W + ox + x * cell + dx) * 3]; q[0] = q[1] = q[2] = 60; }
    }
  }
  char path[512]; snprintf(path, sizeof path, "%s/look%d_%dx%d.ppm", dir, id, z.w, z.h);
  FILE* fp = fopen(path, "wb"); if (!fp) return;
  fprintf(fp, "P6\n%d %d\n255\n", W, H); fwrite(img.data(), 1, img.size(), fp); fclose(fp);
}

// ---- the engine adapter on a stand-in renderer ----------------------------------------------------------------------
struct FakeObj { virtual ~FakeObj() {} };
struct FakeRenderer {
  int w = 8, h = 10; unsigned id = 1; long val = 0, prevVal = -1; uint32_t ms = 0; uint8_t bri = 160;
  FakeObj* obj = nullptr; Px px[MAX_H][MAX_W] = {};
  bool hasEffectChanged() const { return val != prevVal; }
  FakeObj* getEffectObject() { return obj; }
  void setEffectObject(FakeObj* o) { delete obj; obj = o; }
  int width() const { return w; } int height() const { return h; } unsigned getID() const { return id; }
  int getEffectColor() const { return (int)((val % 10000) / 1000); }
  int getEffectSpeed() const { return (int)((val % 1000) / 100); }
  int getEffectLength() const { return (int)(val % 100); }
  uint32_t getEffectDuration() const { return ms; }
  uint8_t getBrightness() const { return bri; }
  void setPixelRGB(int x, int y, uint8_t r, uint8_t g, uint8_t b) { if (x >= 0 && x < w && y >= 0 && y < h) px[y][x] = Px{ r, g, b }; }
  // animate(), reduced (LogicEngine.h): the object goes on a change, the effect runs, the engine ends it after NN s
  bool frame(uint32_t now, uint32_t start) {
    if (hasEffectChanged()) setEffectObject(nullptr);
    ms = now - start;
    const unsigned seq = (unsigned)((val % 100000000L) / 10000L);
    bool more = true;
    switch (seq) {
      case BOOT: more = runLook<BOOT, FakeRenderer, FakeObj>(*this, 3); break;
      case WARP: more = runLook<WARP, FakeRenderer, FakeObj>(*this, 3); break;
      case BREATHE: more = runLook<BREATHE, FakeRenderer, FakeObj>(*this, 3); break;
      default: break;
    }
    prevVal = val;
    const int len = getEffectLength();
    return more && !(len > 0 && (uint32_t)len * 1000u < ms);
  }
  ~FakeRenderer() { delete obj; }
};

static void testAdapter() {
  {   // boot (135), no seconds: the object is made once, pixels scaled by the brightness, the end at 4.6 s
    FakeRenderer r; r.val = 1350000; r.bri = 160;
    FakeObj* first = nullptr; uint32_t endAt = 0; int peak = 0;
    for (uint32_t t = 0; t <= 6000; t += 10) {
      const bool more = r.frame(t, 0);
      if (t == 0) first = r.obj;
      CHECK(r.obj == first, "adapter: the effect object is made once per selection");
      for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) { const Px& c = r.px[y][x]; peak = c.r > peak ? c.r : peak; }
      if (!more) { endAt = t; break; }
    }
    CHECK(peak == 160, "adapter: boot's full red is drawn at the brightness, 160 (got %d)", peak);
    CHECK(endAt >= 4600 && endAt <= 4610, "adapter: boot ends itself at 4.6 s (at %u)", endAt);
  }
  {   // warp with 9 seconds: runs on past its own 5.5 s; the engine ends it at 9 s
    FakeRenderer r; r.val = 1320009; uint32_t endAt = 0;
    for (uint32_t t = 0; t <= 12000; t += 10) if (!r.frame(t, 0)) { endAt = t; break; }
    CHECK(endAt > 9000 && endAt <= 9010, "adapter: warp with 9 s ends at 9 s (at %u)", endAt);
  }
  {   // a new selection makes a new object (and the old one is freed: ASan would see a leak)
    FakeRenderer r; r.val = 1260000;
    for (uint32_t t = 0; t <= 200; t += 10) r.frame(t, 0);
    r.val = 1264000; r.frame(210, 210);
    const LookObject<FakeObj>* o = (const LookObject<FakeObj>*)r.obj;
    CHECK(o != nullptr && o->st.p.colour == 4 && o->st.p.id == BREATHE, "adapter: a new selection starts a new look");
    bool green = true;
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) { const Px& c = r.px[y][x]; if (c.r > c.g || c.b > c.g) green = false; }
    CHECK(green, "adapter: colour digit 4 breathes in green");
  }
  {   // brightness 0: dark, whatever the look
    FakeRenderer r; r.val = 1350000; r.bri = 0; bool dark = true;
    for (uint32_t t = 0; t <= 3000; t += 10) { r.frame(t, 0); for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) if (r.px[y][x].r || r.px[y][x].g || r.px[y][x].b) dark = false; }
    CHECK(dark, "adapter: at brightness 0 nothing lights");
  }
}

int main() {
  // 1. Every look on every size: frames inside the display, it moves, it is not dark for long, it ends as it should.
  for (const Size& z : kSizes) for (uint8_t id : kLooks) for (uint32_t seed : { 7u, 11u, 99u }) {
    const bool ev = isEvent(id);
    const uint32_t ms = ev ? naturalMs(id) + 1500 : 20000;
    std::vector<Shot> v = run(id, z, ms, 0, 0, 0, seed);
    if (v.empty()) continue;
    int changes = 0, n = 0; uint32_t darkFrom = 0, darkLong = 0; bool wasDark = false; uint32_t endAt = 0;
    for (size_t i = 1; i < v.size(); i++) {
      if (!v[i].more) { endAt = v[i].t; break; }
      n++; if (!same(v[i], v[i - 1])) changes++;
      const bool dark = level(v[i]) == 0;
      if (dark && !wasDark) darkFrom = v[i].t;
      if (dark && v[i].t - darkFrom > darkLong) darkLong = v[i].t - darkFrom;
      wasDark = dark;
    }
    const uint32_t allowedDark = id == BOOT ? 320 : id == WARP ? 400 : id == BROWNOUT ? 0 : 0;
    CHECK(changes > n / 3, "look %d on %s (seed %u): moves (%d changes in %d frames)", id, z.name, seed, changes, n);
    CHECK(darkLong <= allowedDark + 30, "look %d on %s (seed %u): dark for %u ms at a stretch", id, z.name, seed, darkLong);
    if (ev) CHECK(endAt >= naturalMs(id) && endAt <= naturalMs(id) + 25, "event %d on %s: ends at its own length (at %u)", id, z.name, endAt);
    else CHECK(endAt == 0, "look %d on %s: runs until the next command (ended at %u)", id, z.name, endAt);
  }
  const Size& F = kSizes[0];
  const Size& R = kSizes[1];

  // 2. Events with seconds: never end by themselves (the engine ends them), repeat or hold until then.
  for (uint8_t id : { GLITCH, WARP, BROWNOUT, BOOT }) {
    std::vector<Shot> v = run(id, R, 15000, 0, 0, 15, 7, 10);
    CHECK(v.back().more && v.back().t >= 14990, "event %d with 15 s: still going at 15 s", id);
    const int late = level(v[13000 / 10]);   // (warp fades out in its last 1.6 s)
    CHECK(late > 0, "event %d with 15 s: still lit at 13 s (level %d)", id, late);
  }
  {   // brownout with 12 s goes round again: the sag at 2.9 s comes back at 7.9 s
    std::vector<Shot> v = run(BROWNOUT, F, 12000, 0, 0, 12, 7, 10);
    CHECK(level(v[3000 / 10]) < level(v[500 / 10]) / 4 && level(v[8000 / 10]) < level(v[5500 / 10]) / 4,
          "brownout with 12 s: the sag repeats (%d %d / %d %d)", level(v[300]), level(v[50]), level(v[800]), level(v[550]));
  }
  {   // warp: a white flash at 3.6 s, dark by the end
    std::vector<Shot> v = run(WARP, R, 5500, 0, 0, 0, 7, 10);
    const int flash = level(v[3610 / 10]), before = level(v[3400 / 10]);
    CHECK(flash > 200 && flash > before + 60, "warp: the jump flashes white (%d, before %d)", flash, before);
    CHECK(level(v[5490 / 10]) < 15, "warp: faded out at the end (%d)", level(v[5490 / 10]));
  }
  {   // boot: dark, the pixel test lights LEDs in order, R, G, B
    std::vector<Shot> v = run(BOOT, F, 4600, 0, 0, 0, 7, 10);
    CHECK(level(v[20]) == 0, "boot: dark at the start");
    const Shot& red = v[2400 / 10]; const Shot& green = v[2550 / 10]; const Shot& blue = v[2700 / 10];
    CHECK(red.px[0].r == 255 && red.px[0].g == 0 && green.px[5].g == 255 && blue.px[9].b == 255 && blue.px[9].r == 0, "boot: red, green, blue");
    const Shot& mid = v[1000 / 10];
    int lit = 0; for (const Px& c : mid.px) if (c.r) lit++;
    CHECK(lit > 30 && lit < 50, "boot: half the front tested at 1 s (%d of 80)", lit);
    CHECK(mid.px[0].r > 0 && mid.px[79].r == 0, "boot: the test runs from the first LED to the last");
  }
  {   // glitch: bursts come and go
    std::vector<Shot> v = run(GLITCH, R, 4000, 0, 0, 0, 7, 10);
    int bursts = 0; bool in = false;
    for (const Shot& s : v) { int white = 0; for (const Px& c : s.px) if (c.r > 240 && c.g > 240 && c.b > 240) white++;
      const bool b = white > 1 || level(s) < 40 || level(s) > 150; if (b && !in) bursts++; in = b; }
    CHECK(bursts >= 3, "glitch: %d bursts in 4 s", bursts);
  }

  // 3. Colours. Default: front blue and white (no red, little green); rear green and yellow (no blue).
  for (uint8_t id : { BREATHE, RAIN, RIPPLE, SCANNER }) {
    std::vector<Shot> f = run(id, F, 6000), r = run(id, R, 6000);
    bool bluish = true; for (const Shot& s : f) for (const Px& c : s.px) if (c.r > c.b + 10) bluish = false;
    CHECK(bluish && maxChan(f, 2) > 150, "look %d front: blue and white (nothing redder than it is blue)", id);
    CHECK(maxChan(r, 2) < 60 && maxChan(r, 1) > 150, "look %d rear: green and yellow (max blue %d)", id, maxChan(r, 2));
    std::vector<Shot> g = run(id, R, 6000, 1);
    CHECK(maxChan(g, 0) > 150 && maxChan(g, 1) < 200 && maxChan(g, 2) < 200, "look %d colour 1: red", id);
    std::vector<Shot> gf = run(id, F, 6000, 1);
    CHECK(maxChan(gf, 0) > 150 && maxChan(gf, 1) < 200 && maxChan(gf, 2) < 200, "look %d front colour 1: red", id);
  }
  {   // the heartbeat is red unless given a colour
    std::vector<Shot> h = run(HEARTBEAT, F, 3000), c = run(HEARTBEAT, F, 3000, 6);
    CHECK(maxChan(h, 0) > 200 && maxChan(h, 2) < 60, "heartbeat: red by default");
    CHECK(maxChan(c, 2) > 200 && maxChan(c, 0) < 60, "heartbeat: colour 6 is blue");
  }

  // 4. Each look's own behaviour.
  {   // heartbeat: two thumps a beat, 250 ms then about 610 ms apart, at the centre
    std::vector<Shot> v = run(HEARTBEAT, F, 6000, 0, 0, 0, 7, 5);
    std::vector<uint32_t> peaks;
    const size_t c = (size_t)4 * 8 + 3;
    for (size_t i = 1; i + 1 < v.size(); i++) if (v[i].px[c].r > v[i - 1].px[c].r && v[i].px[c].r >= v[i + 1].px[c].r && v[i].px[c].r > 60) peaks.push_back(v[i].t);
    bool ok = peaks.size() >= 12;
    for (size_t i = 1; i < peaks.size(); i++) { const uint32_t d = peaks[i] - peaks[i - 1]; if (!((d >= 230 && d <= 270) || (d >= 590 && d <= 630))) ok = false; }
    CHECK(ok, "heartbeat: %zu thumps, 250 then 610 ms apart", peaks.size());
  }
  {   // breathe: one breath every 4.5 s; speed 1 faster, speed 9 slower
    std::vector<Shot> v = run(BREATHE, F, 18000, 0, 0, 0, 7, 10);
    const int nb = breaths(v);
    CHECK(nb == 4, "breathe: 4 breaths in 18 s, one every 4.5 s (%d)", nb);
    const int lf = breaths(run(BREATHE, F, 18000, 0, 1, 0, 7, 10)), ls = breaths(run(BREATHE, F, 18000, 0, 9, 0, 7, 10));
    CHECK(lf >= 9 && ls <= 2, "breathe: speed 1 breathes faster (%d), speed 9 slower (%d)", lf, ls);
  }
  for (const Size& z : { F, R }) {
    const bool wide = z.w >= 2 * z.h;
    {   // rain: a drop in every lane (the front's columns, the rear's rows)
      std::vector<Shot> v = run(RAIN, z, 10000);
      std::vector<bool> hit(wide ? z.h : z.w, false);
      for (const Shot& s : v) for (int i = 0; i < z.w * z.h; i++) if (s.px[i].r + s.px[i].g + s.px[i].b > 300) hit[wide ? i / z.w : i % z.w] = true;
      int lanes = 0; for (bool b : hit) lanes += b;
      CHECK(lanes == (int)hit.size(), "rain on %s: drops in %d of %zu lanes", z.name, lanes, hit.size());
    }
    {   // scanner: the beam reaches both ends of the display's length, and blips light
      std::vector<Shot> v = run(SCANNER, z, 6000, 0, 0, 0, 7, 10);
      const int along = wide ? z.w : z.h;
      bool lo = false, hi = false; int blips = 0;
      for (const Shot& s : v) for (int i = 0; i < z.w * z.h; i++) {
        const int a = wide ? i % z.w : i / z.w;
        if (s.px[i].b > 200 || s.px[i].g > 200) { if (a == 0) lo = true; if (a == along - 1) hi = true; }
      }
      for (const Shot& s : v) { int sec = 0; for (const Px& c : s.px) if (wide ? c.r > 120 : (c.r > 120 && c.g > 120)) sec++; if (sec) blips++; }
      CHECK(lo && hi, "scanner on %s: the beam reaches both ends", z.name);
      CHECK(blips > 20, "scanner on %s: blips light (%d frames)", z.name, blips);
    }
    {   // ripple: rings keep coming
      std::vector<Shot> v = run(RIPPLE, z, 20000, 0, 0, 0, 7, 10);
      int lit = 0; for (size_t i = 0; i < v.size(); i += 100) if (level(v[i]) > 6) lit++;
      CHECK(lit > (int)(v.size() / 100) * 2 / 3, "ripple on %s: rings most of the time (%d of %zu)", z.name, lit, v.size() / 100);
    }
    {   // stars: a shooting star (a run of white LEDs together) within 15 s
      std::vector<Shot> v = run(STARS, z, 15000, 0, 0, 0, 7, 10);
      int frames = 0;
      for (const Shot& s : v) { int white = 0; for (const Px& c : s.px) if (c.r > 200 && c.g > 200 && c.b > 200) white++; if (white >= 2) frames++; }
      CHECK(frames > 5, "stars on %s: a shooting star seen (%d frames)", z.name, frames);
    }
  }

  // 5. Left running for weeks: still smooth, and the schedules still fire across the clock's wrap.
  for (uint8_t id : { HEARTBEAT, BREATHE, RIPPLE, SCANNER, STARS, RAIN }) {
    std::vector<Shot> v = run(id, R, 15000, 0, 0, 0, 7, 10, 4294967296u - 6000u);   // starts 6 s before the wrap
    int changes = 0, lit = 0;
    for (size_t i = 1; i < v.size(); i++) { if (!same(v[i], v[i - 1])) changes++; if (level(v[i]) > 3) lit++; }
    CHECK(changes > (int)v.size() / 2 && lit > (int)v.size() / 2, "look %d across the clock's wrap: still moving (%d) and lit (%d of %zu)", id, changes, lit, v.size());
  }
  // ... at every pace: the paced clock must not jump at the wrap, or ripple's and the stars' schedules stall.
  for (uint8_t speed : { 1, 8, 9 }) for (uint8_t id : { RIPPLE, STARS, SCANNER, HEARTBEAT, BREATHE }) {
    std::vector<Shot> v = run(id, R, 20000, 0, speed, 0, 7, 10, 4294967296u - 6000u);
    int changes = 0, lit = 0, n = 0;
    for (size_t i = 1; i < v.size(); i++) {
      if (v[i].t < 8000) continue;   // well after the wrap
      n++; if (!same(v[i], v[i - 1])) changes++; if (level(v[i]) > 3) lit++;
    }
    CHECK(n > 0 && changes > n / 2 && lit > n / 2, "look %d speed %d after the clock's wrap: still moving (%d) and lit (%d of %d)", id, speed, changes, lit, n);
  }
  {   // ripple at speed 9 after the wrap still starts new rings (each ring lights LEDs that were dark)
    // as many new rings after the wrap as the same look started at 0 has (a rise: the level up on the frame before)
    std::vector<Shot> v = run(RIPPLE, F, 20000, 0, 9, 0, 7, 10, 4294967296u - 6000u), w = run(RIPPLE, F, 20000, 0, 9, 0, 7, 10);
    int rises = 0, base = 0;
    for (size_t i = 1; i < v.size(); i++) if (v[i].t >= 8000 && level(v[i]) > level(v[i - 1])) rises++;
    for (size_t i = 1; i < w.size(); i++) if (w[i].t >= 8000 && level(w[i]) > level(w[i - 1])) base++;
    CHECK(base > 20 && rises * 10 >= base * 9, "ripple speed 9 after the wrap: new rings (%d rises, %d from 0)", rises, base);
  }
  for (uint8_t id : { RIPPLE, STARS }) {   // the paced clock's schedules (taken modulo 2^32) cross 2^32 too
    static State st; static Frame f;
    Params p; p.id = id; p.w = 28; p.h = 4; p.rear = true; p.speed = 1; p.seed = 7;
    begin(st, p);
    draw(st, 0, f);
    st.paced = 4294967296ull - 3000;   // as if it had run that long
    if (id == RIPPLE) st.u.ripple.nextAt = (uint32_t)st.paced; else st.u.stars.shootAt = (uint32_t)st.paced + 1000;
    int shots = 0, rings = 0; bool wasShooting = false;
    for (uint32_t t = 10; t < 30000; t += 10) {
      draw(st, t, f);
      if (id == STARS) { if (st.u.stars.shooting && !wasShooting) shots++; wasShooting = st.u.stars.shooting; }
      else for (const Ring& r : st.u.ripple.r) if (r.on && r.born == (uint32_t)(st.paced % 4294967296ull)) rings++;
    }
    CHECK(id == STARS ? shots >= 4 : rings >= 20, "look %d: its schedule crosses the paced clock's 2^32 (%d)", id, id == STARS ? shots : rings);
  }
  for (uint8_t id : { BREATHE, SCANNER, HEARTBEAT }) {   // after 3 weeks the motion is as smooth as at the start
    std::vector<Shot> a = run(id, F, 2000, 0, 0, 0, 7, 10), b = run(id, F, 2000, 0, 0, 0, 7, 10, 21u * 86400000u);
    int ja = 0, jb = 0;
    for (size_t i = 2; i < a.size(); i++) { ja += abs(level(a[i]) - level(a[i - 1])); jb += abs(level(b[i]) - level(b[i - 1])); }
    CHECK(jb < ja * 2 + 50, "look %d after 3 weeks: as smooth as at the start (%d vs %d)", id, jb, ja);
  }

  // 6. The same seed draws the same look; another seed, another (looks with dice only).
  for (uint8_t id : { RAIN, GLITCH, RIPPLE, STARS, WARP }) {
    std::vector<Shot> a = run(id, R, 3000, 0, 0, 0, 5, 10), b = run(id, R, 3000, 0, 0, 0, 5, 10), c = run(id, R, 3000, 0, 0, 0, 6, 10);
    bool eq = a.size() == b.size(), diff = false;
    for (size_t i = 0; eq && i < a.size(); i++) eq = same(a[i], b[i]);
    for (size_t i = 0; i < a.size() && i < c.size(); i++) if (!same(a[i], c[i])) diff = true;
    CHECK(eq && diff, "look %d: replays from its seed", id);
  }

  // 7. Ids: only these ten, 130 (the PSI's round segments) is not one.
  int looks = 0; for (unsigned id = 0; id < 256; id++) if (isLook(id)) looks++;
  CHECK(looks == 10 && !isLook(130) && !isLook(124) && !isLook(136) && !isLook(106), "ids: ten looks, 125-135 but 130");

  {   // 8. The web page's list ends with the ten looks, each name on its own id, and the rest keep their places.
    static const char* const kNames[] = { "Heartbeat", "Breathe", "Rain", "Glitch (4 s)", "Ripple", "Scanner",
                                          "Warp (5.5 s)", "Stars", "Brownout (5 s)", "Boot (4.6 s)" };
    static const char* const kVals[] = { "logiclooks::HEARTBEAT", "logiclooks::BREATHE", "logiclooks::RAIN",
                                         "logiclooks::GLITCH", "logiclooks::RIPPLE", "logiclooks::SCANNER",
                                         "logiclooks::WARP", "logiclooks::STARS", "logiclooks::BROWNOUT",
                                         "logiclooks::BOOT" };
    const size_t n = sizeof(kWebList) / sizeof(kWebList[0]);
    CHECK(n > 10, "web list: read %zu entries", n);
    int looks = 0;
    for (size_t i = 0; i < n; i++) if (!strncmp(kWebList[i].val, "logiclooks::", 12)) looks++;
    CHECK(looks == 10, "web list: the ten looks, once each (%d)", looks);
    for (int k = 0; k < 10 && n > 10; k++) {
      const SeqEntry& e = kWebList[n - 10 + k];
      CHECK(!strcmp(e.name, kNames[k]) && !strcmp(e.val, kVals[k]), "web list end %d: %s = %s", k, e.name, e.val);
    }
    CHECK(n > 13 && !strcmp(kWebList[n - 13].val, "COLORWHEEL"), "web list: upstream's entries keep their places");
    CHECK(n > 13 && !strcmp(kWebList[n - 12].val, "PSICOLORWIPE") && !strcmp(kWebList[n - 11].val, "PULSE"),
          "web list: upstream's 23 and 24 follow them");
  }
  testAdapter();

  if (const char* dir = getenv("LOGIC_LOOKS_DUMP")) {
    for (uint8_t id : kLooks) for (const Size* z : { &F, &R }) {
      const uint32_t ms = isEvent(id) ? naturalMs(id) : 6000;
      dump(dir, id, *z, ms, isEvent(id) ? 100 : 150);
    }
  }
  printf("logic looks: %d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
