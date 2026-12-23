// The simulation. Deterministic at a fixed tick rate, knows nothing of graphics.
// Everything a player or the computer does goes through World::issue().
#pragma once
#include <functional>
#include <vector>

#include "defs.h"

namespace fen {

using EntityId = uint32_t;  // low 16 bits: slot, high 16 bits: generation; 0 = none

struct Rng {
    uint64_t s = 1;
    explicit Rng(uint64_t seed = 1) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567) {}
    uint32_t next() {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        return uint32_t(s >> 32);
    }
    float unit() { return float(next() >> 8) / float(1 << 24); }
    int range(int lo, int hi) { return lo + int(next() % uint32_t(hi - lo + 1)); }
};

// Hills rise in whole levels, never more than one between neighbouring tiles, so all of them
// can be walked. A tile is flat at its own level unless a neighbour stands higher; then it is
// the slope up to that neighbour. Wet ground is always at level 0.
constexpr int kMaxLevel = 3;
constexpr float kClimb = 0.70f;      // walking speed uphill
constexpr float kDownhill = 1.25f, kUphill = 0.75f;  // damage from above and from below

enum class Terrain : uint8_t { Meadow, Heath, Fen, Water };

struct Tile {
    Terrain terrain = Terrain::Meadow;
    Res res = Res::None;
    int16_t amount = 0;
    uint8_t variant = 0;
    uint8_t block = 0;   // bit p set = player p cannot walk here
    EntityId occ = 0;    // building standing on the tile
};

struct TileRect {
    int x = 0, y = 0, w = 1, h = 1;
    bool has(int tx, int ty) const { return tx >= x && ty >= y && tx < x + w && ty < y + h; }
    Vec2 center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    float distTo(Vec2 p) const {
        float dx = std::max({float(x) - p.x, 0.0f, p.x - float(x + w)});
        float dy = std::max({float(y) - p.y, 0.0f, p.y - float(y + h)});
        return std::sqrt(dx * dx + dy * dy);
    }
};

enum class Order : uint8_t { Idle, Move, AttackMove, Attack, Gather, Return, Build };
enum class PathState : uint8_t { None, Pending, Following, Arrived };

struct QueueItem { bool tech; int id; float t; };

struct Entity {
    EntityId id = 0;
    bool alive = false;
    Kind kind = Kind::Fenner;
    uint8_t owner = 0;
    Vec2 pos, prev;
    float hp = 0;
    float face = 0;          // radians, tile space

    // --- units
    Order order = Order::Idle;
    std::vector<Vec2> path;
    size_t pathAt = 0;
    PathState ps = PathState::None;
    bool partial = false;    // last path could not reach the goal
    TileRect goal;
    bool goalAdjacent = false;
    Vec2 goalPos;
    EntityId target = 0;
    Vec2 dest, home;
    float cool = 0;
    float swing = 0;         // 1 right after a blow, decays (animation)
    bool working = false;    // gathering or building this tick (animation)
    Res job = Res::None;
    int jobTile = -1;
    int carry = 0;
    Res carryRes = Res::None;
    float work = 0;
    int fails = 0;
    int stuck = 0;

    // --- buildings
    TileRect rect;
    float progress = 1;      // 1 = complete
    std::vector<QueueItem> queue;
    bool hasRally = false;
    Vec2 rally;
    EntityId farmer = 0;
    float stock = 0;         // food left in a plot
    bool rich = false;       // plot beside fen
    int builders = 0, buildersPrev = 0;
    uint8_t seen = 0;        // bit p set = player p has seen this building

    bool done() const { return progress >= 1.0f; }
};

struct Projectile {
    Vec2 from, pos, to;
    EntityId target = 0, source = 0;
    uint8_t owner = 0;
    Kind kind = Kind::Slinger;
    float t = 0, duration = 1;
};

struct Player {
    bool inGame = false;
    bool alive = false;
    std::array<int, kResCount> res{};
    std::array<int, kTechCount> tech{};
    int pop = 0, popCap = 0;
    int kills = 0, losses = 0, razed = 0;
    std::array<int, kResCount> gathered{};
    Vec2 start;
    std::vector<uint8_t> vis;  // 0 unexplored, 1 explored, 2 visible
    int era() const { return tech[int(Tech::OakEra)] + tech[int(Tech::BrickEra)]; }
    int level(Tech t) const { return tech[int(t)]; }
};

enum class Cmd : uint8_t {
    Move, AttackMove, Attack, Gather, Build, Assist, Stop, Train, Research,
    CancelQueue, Rally, Destroy, WallLine, Barter
};

// Barter gives 100 of one good for kBarterGain of another. Command::arg = give * 4 + get.
constexpr int kBarterGive = 100, kBarterGain = 45;

struct Command {
    Cmd type = Cmd::Stop;
    int player = 0;
    std::vector<EntityId> units;
    Vec2 pos, pos2;
    EntityId target = 0;
    int arg = 0;  // Kind, Tech, tile index, queue index or barter code
};

enum class Ev : uint8_t {
    Shoot, Hit, Chop, Dig, Hammer, UnitDied, BuildingFell, Built, Trained,
    Researched, UnderAttack, Denied, Defeated, Tide, Fire
};
struct Event { Ev type; Vec2 pos; int player; int arg; };

struct WorldConfig {
    uint64_t seed = 1;
    int players = 2;
    int size = 0;  // 0 = pick from player count
};

// Set by campaign chapters, which judge for themselves who has won. Not part of a saved
// match: the chapter puts its rules back when it is resumed.
struct Rules {
    bool campaign = false;
    uint8_t campers = 0;           // bit p set = player p stays in without a Moothall
    float dry = 150, wet = 48;     // seconds the tide stays out and in
};

class World {
public:
    explicit World(const WorldConfig& cfg);
    void setRules(const Rules& r) { rules_ = r; }
    const Rules& rules() const { return rules_; }

    void tick();
    // Returns nullptr on success, or a short reason the command was refused.
    const char* issue(const Command& c);

    // --- queries
    int size() const { return n_; }
    int64_t now() const { return tick_; }
    bool inMap(int x, int y) const { return x >= 0 && y >= 0 && x < n_ && y < n_; }
    const Tile& tile(int x, int y) const { return tiles_[size_t(y * n_ + x)]; }
    const Tile& tile(int i) const { return tiles_[size_t(i)]; }
    Entity* get(EntityId id);
    const Entity* get(EntityId id) const { return const_cast<World*>(this)->get(id); }
    const std::vector<EntityId>& active() const { return active_; }
    const std::vector<Projectile>& projectiles() const { return shots_; }
    Player& player(int p) { return players_[size_t(p)]; }
    const Player& player(int p) const { return players_[size_t(p)]; }
    int playerCount() const { return cfg_.players; }
    int winner() const { return winner_; }  // -1 while undecided

    float flood() const;             // 0 dry .. 1 flooded
    int level(int x, int y) const { return level_[size_t(y * n_ + x)]; }
    int cornerLevel(int x, int y) const { return corner_[size_t(y * (n_ + 1) + x)]; }  // x, y up to size()
    bool steep(int x, int y) const;
    bool hilly() const { return hilly_; }
    float height(Vec2 p) const;      // in levels, anywhere on the map
    float slant(Vec2 from, Vec2 to) const;  // what the ground does to a blow's damage
    float sightOf(const Entity& e) const;
    float secondsToTurn() const;     // until the tide next starts to change
    bool passable(int x, int y, int p) const { return inMap(x, y) && !(tile(x, y).block >> p & 1); }
    bool visible(int p, Vec2 pos) const;
    bool canSee(int p, const Entity& e) const;
    const char* canPlace(int p, Kind k, int x, int y) const;
    bool canAfford(int p, const Cost& c) const;
    const char* canTrain(int p, Kind k) const;
    const char* canResearch(int p, Tech t) const;
    Cost techCost(int p, Tech t) const;
    float maxHp(const Entity& e) const;
    float attackOf(const Entity& e) const;
    float rangeOf(const Entity& e) const;
    float armorOf(const Entity& e, bool shot) const;
    float gap(const Entity& a, const Entity& b) const;  // edge-to-edge distance
    int nearestRes(Vec2 from, Res r, float radius, int player, int maxWorkers = 3) const;
    EntityId nearestDropsite(int p, Vec2 from) const;
    int count(int p, Kind k, bool completeOnly = true) const;
    static std::vector<std::pair<int, int>> wallTiles(Vec2 a, Vec2 b);
    uint64_t hash() const;

    std::vector<Event> events;  // drained by the front end

    // Direct spawning, used by map setup and tests.
    EntityId spawnUnit(int p, Kind k, Vec2 pos);
    EntityId spawnBuilding(int p, Kind k, int x, int y, bool complete);
    void damage(EntityId id, float amount, int byPlayer, EntityId source);

private:
    friend struct MapGen;
    friend struct SaveIO;
    friend struct Stage;
    int idx(int x, int y) const { return y * n_ + x; }
    int tileOf(Vec2 p) const;
    void emit(Ev t, Vec2 p, int player, int arg = 0);
    void refreshBlock(int x, int y);
    void settleHills();              // smooths level_ until it obeys the rules above
    void shapeCorners();
    void markRect(const Entity& b);
    void kill(Entity& e, int byPlayer);
    void rebuildIndex();
    void recount();
    void updateVision();
    void pay(int p, const Cost& c, int sign);
    void ejectUnits(const TileRect& r, EntityId building);
    Vec2 freeSpotNear(Vec2 p, int player) const;
    Vec2 exitSpot(const Entity& b) const;

    // units
    void setGoal(Entity& e, TileRect r, bool adjacent, Vec2 exact);
    void goTo(Entity& e, Vec2 p);
    void servicePaths();
    bool findPath(const Entity& e, std::vector<Vec2>& out, bool& partial);
    bool lineClear(Vec2 a, Vec2 b, int player, bool minding = true) const;  // minding slopes
    void advance(Entity& e);
    bool shift(Entity& e, Vec2 d);
    void separate();
    void tickUnit(Entity& e);
    bool fight(Entity& e);
    void strike(Entity& e, Entity& t);
    EntityId acquire(const Entity& e, float radius, bool buildings) const;
    void tickGather(Entity& e);
    void tickReturn(Entity& e);
    void tickBuild(Entity& e);
    void nextJob(Entity& e, const Entity& built);
    void setGather(Entity& e, Res r, int tile, EntityId plot);
    void clearOrder(Entity& e);
    void tickBuilding(Entity& e);
    void tickShots();
    void land(const Projectile& s);
    void checkVictory();
    void forNear(Vec2 p, float r, const std::function<void(Entity&)>& fn) const;

    WorldConfig cfg_;
    Rules rules_;
    int n_ = 0;
    int64_t tick_ = 0;
    int winner_ = -1;
    Rng rng_;
    std::vector<Tile> tiles_;
    std::vector<uint8_t> tileWorkers_;
    std::vector<uint8_t> level_, corner_;
    bool hilly_ = false;
    mutable std::vector<Entity> ents_;
    std::vector<uint16_t> gens_;
    std::vector<uint16_t> free_;
    std::vector<EntityId> active_;
    std::vector<EntityId> buildings_;
    std::vector<std::vector<EntityId>> cells_;
    int cn_ = 0;
    std::vector<EntityId> pathQueue_;
    std::vector<Projectile> shots_;
    std::array<Player, kMaxPlayers> players_;
    std::array<int64_t, kMaxPlayers> lastAlert_{};

    // A* scratch
    std::vector<float> g_;
    std::vector<int> from_;
    std::vector<uint32_t> stamp_, closed_;
    uint32_t stampNow_ = 0;
    int expanded_ = 0;
};

}  // namespace fen
