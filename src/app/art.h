// Procedural art. Every unit, building and plant is drawn from flat shapes with
// woodcut-style hatching; the same routines draw the world and the HUD icons.
#pragma once
#include "canvas.h"
#include "sim/world.h"

namespace fen {

// Maps tile-space offsets (x right-down, y left-down, z up) to the screen.
struct Iso {
    float ox, oy, s, zs = 1;
    P operator()(float x, float y, float z = 0) const { return {ox + (x - y) * 32 * s, oy + (x + y) * 16 * s - z * 34 * s * zs}; }
};

struct UnitPose {
    Kind kind = Kind::Fenner;
    float face = 0;       // tile-space heading
    float walk = 0;       // walk cycle phase
    bool moving = false;
    float swing = 0;      // 1 just struck .. 0
    bool working = false;
    Res job = Res::None;
    Res load = Res::None; // carried goods
    bool building = false;
    uint32_t seed = 0;
};

namespace art {

Color team(int player);
const char* teamName(int player);
Color resColor(Res r);

void unit(Canvas& c, P feet, float s, const UnitPose& pose, Color team, float light = 1);
// iso origin is the north corner of the footprint.
void building(Canvas& c, Iso iso, Kind k, int era, Color team, float progress, float time, float light = 1, float stock = 1, bool rich = false);
void plotGround(Canvas& c, Iso iso, float progress, float stock, bool rich, float light);
void tree(Canvas& c, P base, float s, uint8_t variant, float amount, float sway, float light);
void deposit(Canvas& c, P base, float s, Res r, uint8_t variant, float amount, float light);
void reeds(Canvas& c, P base, float s, uint8_t variant, float flood, float sway, float light);
void resIcon(Canvas& c, P center, float s, Res r);
void techIcon(Canvas& c, P center, float s, Tech t);
void kindIcon(Canvas& c, Box b, Kind k, int era, Color team);

}  // namespace art
}  // namespace fen
