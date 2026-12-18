// DroidNet: the logics' own looks on the engine (fork-owned). Copyright (c) 2026 Travis Cook.
// SPDX-License-Identifier: LGPL-2.1-only
//
// Puts logic_looks_core.h on Reeltwo's LogicEngineRenderer as custom effects 125 to 135, in the style of upstream's
// effects/ (PlasmaEffect.h): the look's state lives in the renderer's effect object, made when the selection starts,
// and every frame is drawn from the effect's own clock (getEffectDuration()).
//
//   * Colour, speed and seconds come from the selection (the LE command's C, S and NN digits).
//   * Each pixel is scaled by the display's brightness (getBrightness()), as the engine's own palette is, so the
//     owner's brightness (the web page, the trimpot, #LEBRI) holds, and a full-white frame draws no more than the
//     engine's own white at that brightness. They are not in ContractLogics.h's _ownLevel() for the same reason: they
//     follow the engine's brightness. A show never dims them, since a show never picks them.
//   * They are not on the contract's allow-list: a show never picks them. A button pressed during a show is the
//     contract's L6 take-over, as for any native look.
// main.cpp's CustomLogicEffectSelector() hands out logicLookEffect(id); logic-sequences.h lists them for the web page.
#pragma once
#include <new>
#include "logic_looks_core.h"

namespace logiclooks {

// The renderer's effect object: one look's state and its frame. Fresh for every selection.
template <class Base>
struct LookObject : public Base {
  State st;
  Frame frame;
};

// One frame of look ID on renderer r. R is LogicEngineRenderer on the board, the host test's stand-in there.
template <uint8_t ID, class R, class ObjBase>
bool runLook(R& r, uint32_t seed) {
  typedef LookObject<ObjBase> Obj;
  if (r.hasEffectChanged() || r.getEffectObject() == nullptr) {
    Obj* o = new (std::nothrow) Obj();   // about 4 KB; if the heap can't spare it, the engine goes to its default look
    if (o == nullptr) return false;
    Params p;
    p.id = ID;
    p.w = (uint8_t)(r.width() > MAX_W ? MAX_W : r.width());
    p.h = (uint8_t)(r.height() > MAX_H ? MAX_H : r.height());
    p.rear = r.getID() != 1;
    p.colour = (uint8_t)r.getEffectColor();
    p.speed = (uint8_t)r.getEffectSpeed();
    p.seconds = (uint8_t)r.getEffectLength();
    p.seed = seed;
    begin(o->st, p);
    r.setEffectObject(o);
  }
  Obj* o = (Obj*)r.getEffectObject();
  const bool more = draw(o->st, (uint32_t)r.getEffectDuration(), o->frame);
  const unsigned bri = r.getBrightness();
  for (int y = 0; y < o->st.h; y++)
    for (int x = 0; x < o->st.w; x++) {
      const Px& c = o->frame[y][x];
      r.setPixelRGB(x, y, (uint8_t)((c.r * bri + 127) / 255), (uint8_t)((c.g * bri + 127) / 255),
                    (uint8_t)((c.b * bri + 127) / 255));
    }
  return more;
}

}  // namespace logiclooks

#ifndef LOGIC_LOOKS_HOST   // the board: Reeltwo's renderer, and the ESP32's hardware dice for the seed
template <uint8_t ID>
static bool LogicLookEffect(LogicEngineRenderer& r) {
  return logiclooks::runLook<ID, LogicEngineRenderer, LogicEffectObject>(r, esp_random() | 1u);
}
// The effect for a look id, or nullptr if it is not one of these looks.
static LogicEffect logicLookEffect(unsigned id) {
  switch (id) {
    case logiclooks::HEARTBEAT: return LogicLookEffect<logiclooks::HEARTBEAT>;
    case logiclooks::BREATHE:   return LogicLookEffect<logiclooks::BREATHE>;
    case logiclooks::RAIN:      return LogicLookEffect<logiclooks::RAIN>;
    case logiclooks::GLITCH:    return LogicLookEffect<logiclooks::GLITCH>;
    case logiclooks::RIPPLE:    return LogicLookEffect<logiclooks::RIPPLE>;
    case logiclooks::SCANNER:   return LogicLookEffect<logiclooks::SCANNER>;
    case logiclooks::WARP:      return LogicLookEffect<logiclooks::WARP>;
    case logiclooks::STARS:     return LogicLookEffect<logiclooks::STARS>;
    case logiclooks::BROWNOUT:  return LogicLookEffect<logiclooks::BROWNOUT>;
    case logiclooks::BOOT:      return LogicLookEffect<logiclooks::BOOT>;
    default:                    return nullptr;
  }
}
#endif
