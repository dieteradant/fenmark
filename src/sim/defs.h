// Static game data: every unit, building and technology is described here.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace fen {

constexpr int kTicksPerSecond = 20;
constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr int kMaxPlayers = 4;
constexpr int kPopLimit = 150;

struct Vec2 {
    float x = 0, y = 0;
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    float len() const { return std::sqrt(x * x + y * y); }
};
inline float dist(Vec2 a, Vec2 b) { return (a - b).len(); }

enum class Res : uint8_t { Food, Timber, Clay, Iron, None };
constexpr int kResCount = 4;
using Cost = std::array<int, kResCount>;
const char* resName(Res r);

enum class Kind : uint8_t {
    // units
    Fenner, Spearhand, Slinger, Rider, Warden, Ram, Firepot,
    // buildings
    Moothall, Cottage, Storehouse, Plot, MusterYard, SlingGreen, Stable,
    Workshop, Smithy, Tower, Wall, Gate,
    Count
};
constexpr int kKindCount = int(Kind::Count);
constexpr bool isBuilding(Kind k) { return k >= Kind::Moothall; }

enum class Armor : uint8_t { Light, Foot, Mounted, Siege, Building };

struct Def {
    const char* name;
    const char* blurb;
    Cost cost;
    float time;       // seconds to train or build
    int era;          // first era in which it is available
    float hp;
    float speed;      // tiles per second
    float attack;
    float range;      // 0 = melee
    float cooldown;   // seconds
    float armor;      // versus melee
    float shotArmor;  // versus missiles
    float sight;
    Armor cls;
    Armor bonusVs;
    float bonus;
    int size;         // footprint in tiles (buildings)
    int popGive;
    Kind trainedAt;   // units only
};
const Def& def(Kind k);

enum class Tech : uint8_t {
    OakEra, BrickEra, Edges, Shot, Coats, Axes, Flails, Picks, Masonry, Count
};
constexpr int kTechCount = int(Tech::Count);

struct TechDef {
    const char* name;
    const char* blurb;
    Cost cost;        // multiplied by the level being researched
    float time;
    int era;          // era required for the first level; each level adds one
    int maxLevel;
    Kind at;
};
const TechDef& techDef(Tech t);
const char* eraName(int era);

}  // namespace fen
