// Headless checks of the simulation. Run with no arguments for every test, with a test name for one, or
// `fentests watch <seed> <players> <minutes>` to print how a computer-only match unfolds.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "sim/ai.h"
#include "sim/save.h"
#include "sim/world.h"

using namespace fen;

static int failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { failures++; std::printf("  FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void run(World& w, float seconds) {
    for (int i = 0; i < int(seconds * kTicksPerSecond); i++) { w.tick(); w.events.clear(); }
}
static std::vector<EntityId> mine(World& w, int p, Kind k) {
    std::vector<EntityId> out;
    for (EntityId id : w.active()) if (const Entity* e = w.get(id); e && e->owner == p && e->kind == k) out.push_back(id);
    return out;
}
// A dry open spot of the given size near a player's hall.
static Vec2 spot(World& w, int p, Kind k) {
    Vec2 s = w.player(p).start;
    for (int r = 4; r < 14; r++)
        for (int y = -r; y <= r; y++)
            for (int x = -r; x <= r; x++)
                if (!w.canPlace(p, k, int(s.x) + x, int(s.y) + y)) return {s.x + x + 0.5f, s.y + y + 0.5f};
    return {-1, -1};
}

static void gathering() {
    World w({3, 2, 0});
    auto men = mine(w, 0, Kind::Fenner);
    CHECK(men.size() == 5);
    for (Res r : {Res::Food, Res::Timber, Res::Clay, Res::Iron}) {
        int before = w.player(0).res[size_t(r)];
        int t = w.nearestRes(w.player(0).start, r, 25, 0);
        CHECK(t >= 0);
        CHECK(!w.issue({Cmd::Gather, 0, men, {}, {}, 0, t}));
        run(w, 60);
        CHECK(w.player(0).res[size_t(r)] >= before + 36);
    }
}

static void buildingAndTraining() {
    World w({4, 2, 0});
    auto men = mine(w, 0, Kind::Fenner);
    w.player(0).res = {2000, 2000, 2000, 2000};
    Vec2 at = spot(w, 0, Kind::MusterYard);
    CHECK(!w.issue({Cmd::Build, 0, men, at, {}, 0, int(Kind::MusterYard)}));
    CHECK(w.player(0).res[1] == 2000 - def(Kind::MusterYard).cost[1]);
    CHECK(w.count(0, Kind::MusterYard) == 0);
    run(w, 40);
    CHECK(w.count(0, Kind::MusterYard) == 1);
    auto yard = mine(w, 0, Kind::MusterYard);
    CHECK(w.issue({Cmd::Train, 0, yard, {}, {}, 0, int(Kind::Warden)}) != nullptr);  // wrong era
    for (int i = 0; i < 5; i++) CHECK(!w.issue({Cmd::Train, 0, yard, {}, {}, 0, int(Kind::Spearhand)}));
    run(w, 100);
    CHECK(w.player(0).pop == 8);  // three fit, then housing stops the queue
    CHECK(w.get(yard[0])->queue.size() == 2);
    int food = w.player(0).res[0];
    CHECK(!w.issue({Cmd::CancelQueue, 0, yard, {}, {}, 0, 1}));
    CHECK(w.player(0).res[0] == food + def(Kind::Spearhand).cost[0]);
    // Eras
    CHECK(w.issue({Cmd::Research, 0, mine(w, 0, Kind::Moothall), {}, {}, 0, int(Tech::BrickEra)}) != nullptr);
    CHECK(!w.issue({Cmd::Research, 0, mine(w, 0, Kind::Moothall), {}, {}, 0, int(Tech::OakEra)}));
    run(w, 47);
    CHECK(w.player(0).era() == 1);
}

static void farming() {
    World w({5, 2, 0});
    auto men = mine(w, 0, Kind::Fenner);
    CHECK(!w.issue({Cmd::Build, 0, {men[0]}, spot(w, 0, Kind::Plot), {}, 0, int(Kind::Plot)}));
    run(w, 140);
    CHECK(w.player(0).gathered[0] >= 24);
    auto plot = mine(w, 0, Kind::Plot);
    CHECK(plot.size() == 1 && w.get(plot[0])->farmer == men[0]);
}

static void wallsAndGates() {
    World w({6, 2, 0});
    w.player(0).res = {9000, 9000, 9000, 9000};
    // Ring of finished walls round a lone spearhand of player 0, with one gate.
    Vec2 s = w.player(0).start;
    int cx = -1, cy = -1;
    for (int y = int(s.y) - 14; y < int(s.y) + 14 && cx < 0; y++)
        for (int x = int(s.x) - 14; x < int(s.x) + 14 && cx < 0; x++) {
            bool ok = true;
            for (int oy = -4; oy <= 4; oy++)
                for (int ox = -4; ox <= 4; ox++) ok &= w.passable(x + ox, y + oy, 0) && w.passable(x + ox, y + oy, 1);
            for (EntityId id : w.active()) if (dist(w.get(id)->pos, {x + .5f, y + .5f}) < 6) ok = false;
            if (ok) { cx = x; cy = y; }
        }
    CHECK(cx >= 0);
    if (cx < 0) return;
    for (int oy = -2; oy <= 2; oy++)
        for (int ox = -2; ox <= 2; ox++)
            if (std::max(std::abs(ox), std::abs(oy)) == 2)
                w.spawnBuilding(0, ox == 2 && oy == 0 ? Kind::Gate : Kind::Wall, cx + ox, cy + oy, true);
    EntityId in0 = w.spawnUnit(0, Kind::Spearhand, {cx + 0.5f, cy + 0.5f});
    Vec2 out{cx + 0.5f, cy + 3.7f};
    w.issue({Cmd::Move, 0, {in0}, out, {}, 0, 0});
    run(w, 15);
    CHECK(w.get(in0) && dist(w.get(in0)->pos, out) < 1.0f);  // own people use the gate
    w.issue({Cmd::Destroy, 0, {in0}, {}, {}, 0, 0});
    EntityId in1 = w.spawnUnit(1, Kind::Fenner, {cx + 0.5f, cy + 0.5f});
    w.issue({Cmd::Move, 1, {in1}, out, {}, 0, 0});
    run(w, 15);
    CHECK(w.get(in1) && std::abs(w.get(in1)->pos.x - cx - 0.5f) < 1.6f && std::abs(w.get(in1)->pos.y - cy - 0.5f) < 1.6f);
}

static int duel(Kind a, int na, Kind b, int nb) {
    World w({9, 2, 0});
    Vec2 s = w.player(0).start;
    Vec2 toMid = Vec2{w.size() / 2.0f, w.size() / 2.0f} - s;
    Vec2 c = s + toMid * (17.0f / toMid.len());
    Vec2 step = toMid * (3.0f / toMid.len());
    std::vector<EntityId> A, B;
    for (int i = 0; i < na; i++) A.push_back(w.spawnUnit(0, a, c - step + Vec2{0.1f * i, -0.1f * i}));
    for (int i = 0; i < nb; i++) B.push_back(w.spawnUnit(1, b, c + step + Vec2{0.1f * i, -0.1f * i}));
    run(w, 0.5f);
    w.issue({Cmd::AttackMove, 0, A, c, {}, 0, 0});
    w.issue({Cmd::AttackMove, 1, B, c, {}, 0, 0});
    run(w, 80);
    int score = 0;
    for (EntityId id : A) score += w.get(id) != nullptr;
    for (EntityId id : B) score -= w.get(id) != nullptr;
    return score;
}

static void counters() {
    CHECK(duel(Kind::Spearhand, 6, Kind::Rider, 5) > 0);
    CHECK(duel(Kind::Rider, 5, Kind::Slinger, 8) > 0);
    CHECK(duel(Kind::Slinger, 9, Kind::Spearhand, 6) > 0);
    CHECK(duel(Kind::Warden, 5, Kind::Spearhand, 7) > 0);
}

static void ramsBreakHalls() {
    World w({10, 2, 0});
    EntityId hall = mine(w, 1, Kind::Moothall)[0];
    std::vector<EntityId> rams;
    for (int i = 0; i < 6; i++) rams.push_back(w.spawnUnit(0, Kind::Ram, w.player(1).start + Vec2{5.0f, float(i) - 3}));
    run(w, 0.5f);
    CHECK(!w.issue({Cmd::Attack, 0, rams, {}, {}, hall, 0}));
    run(w, 60);
    CHECK(!w.get(hall));
    CHECK(w.winner() == 0);
}

static void barter() {
    World w({12, 2, 0});
    int code = int(Res::Food) * 4 + int(Res::Iron);
    CHECK(w.issue({Cmd::Barter, 0, {}, {}, {}, 0, code}) != nullptr);  // Reed Era
    w.player(0).tech[int(Tech::OakEra)] = 1;
    CHECK(!w.issue({Cmd::Barter, 0, {}, {}, {}, 0, code}));
    CHECK(w.player(0).res[0] == 250 - kBarterGive && w.player(0).res[3] == kBarterGain);
    CHECK(w.issue({Cmd::Barter, 0, {}, {}, {}, 0, 0}) != nullptr);
}

static void tide() {
    World w({11, 2, 0});
    CHECK(w.flood() == 0);
    run(w, 170);
    CHECK(w.flood() == 1);
    run(w, 55);
    CHECK(w.flood() == 0);
}

static void everyHoldIsReachable() {
    for (uint64_t seed = 1; seed <= 40; seed++)
        for (int players : {2, 3, 4}) {
            World w({seed, players, 0});
            std::vector<char> seen(size_t(w.size() * w.size()));
            Vec2 s = w.player(0).start + Vec2{0, 3};
            std::vector<std::pair<int, int>> open{{int(s.x), int(s.y)}};
            while (!open.empty()) {
                auto [x, y] = open.back();
                open.pop_back();
                if (!w.passable(x, y, 0) || seen[size_t(y * w.size() + x)]) continue;
                seen[size_t(y * w.size() + x)] = 1;
                for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) open.push_back({x + dx, y + dy});
            }
            for (int p = 0; p < players; p++) {
                Vec2 q = w.player(p).start + Vec2{0, 3};
                bool ok = seen[size_t(int(q.y) * w.size() + int(q.x))];
                if (!ok) std::printf("  seed %d players %d: hold %d cut off\n", int(seed), players, p);
                CHECK(ok);
                for (Res r : {Res::Food, Res::Timber, Res::Clay, Res::Iron}) CHECK(w.nearestRes(w.player(p).start, r, 16, p) >= 0 || r != Res::Food);
            }
        }
}

static void deterministic() {
    uint64_t h[2];
    for (uint64_t& out : h) {
        World w({21, 3, 0});
        std::vector<Ai> ais{{0, Skill::Fierce}, {1, Skill::Steady}, {2, Skill::Gentle}};
        for (int i = 0; i < 6 * 60 * kTicksPerSecond; i++) { for (Ai& a : ais) a.think(w); w.tick(); w.events.clear(); }
        out = w.hash();
    }
    CHECK(h[0] == h[1]);
}

static void play(World& w, std::vector<Ai>& ais, int ticks) {
    for (int i = 0; i < ticks; i++) { for (Ai& a : ais) a.think(w); w.tick(); w.events.clear(); }
}

// Save at quiet, busy, mid-battle and flooded moments; the loaded match must stay in
// lockstep with the one that was never interrupted.
static void saving() {
    World w({52, 3, 0});
    std::vector<Ai> ais{{0, Skill::Fierce}, {1, Skill::Steady}, {2, Skill::Fierce}};
    for (int leg = 0; leg < 7; leg++) {
        play(w, ais, 2 * 60 * kTicksPerSecond + 37 * leg);
        auto data = packMatch(w, ais);
        std::unique_ptr<World> copy;
        std::vector<Ai> minds;
        CHECK(unpackMatch(data, copy, minds));
        if (!copy) return;
        CHECK(packMatch(*copy, minds) == data);
        play(*copy, minds, 90 * kTicksPerSecond);
        auto resumed = packMatch(*copy, minds);
        // Run the live match over the same stretch and compare every byte of state.
        play(w, ais, 90 * kTicksPerSecond);
        CHECK(w.hash() == copy->hash());
        CHECK(packMatch(w, ais) == resumed);
    }
    CHECK(w.player(0).kills + w.player(1).kills + w.player(2).kills > 0);  // fighting was covered
}

static void damagedSaves() {
    World w({53, 2, 0});
    std::vector<Ai> ais{{1, Skill::Steady}};
    play(w, ais, 3 * 60 * kTicksPerSecond);
    const auto good = packMatch(w, ais);
    std::unique_ptr<World> out;
    std::vector<Ai> minds;
    for (size_t n : {size_t(0), size_t(3), good.size() / 3, good.size() - 1}) {
        CHECK(!unpackMatch({good.begin(), good.begin() + long(n)}, out, minds));
        CHECK(!out);
    }
    // Scrambled bytes may or may not be noticed here (the file checksum is what rejects
    // them), but must never crash the loader.
    Rng rng(9);
    for (int i = 0; i < 300; i++) {
        auto bad = good;
        for (int k = 0; k < 4; k++) bad[size_t(rng.next()) % (i % 2 ? bad.size() : 400)] = uint8_t(rng.next());
        std::unique_ptr<World> o;
        unpackMatch(bad, o, minds);
    }
}

// The stronger skill should win, and within a sensible time. About one match in fifty turns on
// a lucky fight, so each test plays four maps from both sides and allows one upset in the eight.
static void matches(uint64_t first) {
    int upsets = 0;
    for (uint64_t seed = first; seed < first + 4; seed++)
        for (int strong : {0, 1}) {
            World w({seed, 2, 0});
            std::vector<Ai> ais{{0, strong ? Skill::Gentle : Skill::Fierce}, {1, strong ? Skill::Fierce : Skill::Gentle}};
            int limit = 45 * 60 * kTicksPerSecond;
            while (w.winner() < 0 && w.now() < limit) { for (Ai& a : ais) a.think(w); w.tick(); w.events.clear(); }
            std::printf("  seed %d: %s after %.1f min\n", int(seed), w.winner() == strong ? "stronger won" : w.winner() < 0 ? "NOBODY WON" : "UPSET", w.now() / 1200.0);
            CHECK(w.winner() >= 0);
            upsets += w.winner() != strong;
        }
    CHECK(upsets <= 1);
}

// ---------------------------------------------------------------- hills

static void hillsObeyTheRules() {
    for (uint64_t seed = 1; seed <= 40; seed++)
        for (int players : {2, 3, 4}) {
            World w({seed, players, 0});
            const int n = w.size();
            int broken = 0;
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++) {
                    if (w.tile(x, y).terrain >= Terrain::Fen) broken += w.level(x, y) != 0;
                    for (auto [dx, dy] : {std::pair{1, 0}, {0, 1}, {1, 1}, {-1, 1}})
                        if (w.inMap(x + dx, y + dy)) broken += std::abs(w.level(x, y) - w.level(x + dx, y + dy)) > 1;
                }
            CHECK(broken == 0);
            for (int p = 0; p < players; p++) {
                Vec2 s = w.player(p).start;
                int near = 0, high = 0;
                for (int y = 0; y < n; y++)
                    for (int x = 0; x < n; x++) {
                        float d = dist({x + 0.5f, y + 0.5f}, s);
                        if (d < 11) near += w.steep(x, y) || w.level(x, y);  // room to build on
                        if (d < 26) high += w.level(x, y) >= 2;              // and a hill to hold
                    }
                CHECK(near == 0);
                CHECK(high > 0);
            }
        }
    // The ground has no gaps: a small step never changes the height much.
    World w({7, 2, 0});
    float jump = 0;
    for (float y = 0.03f; y < float(w.size()) - 0.1f; y += 0.31f)
        for (float x = 0.03f; x < float(w.size()) - 0.1f; x += 0.05f) jump = std::max(jump, std::abs(w.height({x + 0.05f, y}) - w.height({x, y})));
    CHECK(jump < 0.11f);
}

// A hilltop and open low ground near it, clear of everything, on a map.
static bool slope(World& w, Vec2& top, Vec2& foot) {
    auto open = [&](int x, int y, int r) {
        for (int oy = -r; oy <= r; oy++)
            for (int ox = -r; ox <= r; ox++)
                if (!w.passable(x + ox, y + oy, 0) || w.tile(x + ox, y + oy).terrain >= Terrain::Fen) return false;
        return true;
    };
    for (int y = 8; y < w.size() - 8; y++)
        for (int x = 8; x < w.size() - 8; x++) {
            if (w.level(x, y) < 2 || w.steep(x, y) || !open(x, y, 1)) continue;
            for (auto [dx, dy] : {std::pair{6, 0}, {0, 6}, {-6, 0}, {0, -6}}) {
                int fx = x + dx, fy = y + dy;
                if (w.level(fx, fy) != 0 || w.steep(fx, fy) || !open(fx, fy, 1)) continue;
                bool clear = true;
                for (int i = 1; i < 6; i++) clear &= open(x + dx * i / 6, y + dy * i / 6, 0);
                for (int p = 0; p < w.playerCount(); p++) clear &= dist(w.player(p).start, {x + 0.5f, y + 0.5f}) > 12;
                if (!clear) continue;
                top = {x + 0.5f, y + 0.5f};
                foot = {fx + 0.5f, fy + 0.5f};
                return true;
            }
        }
    return false;
}

static void highGround() {
    int tried = 0, held = 0, slower = 0;
    for (uint64_t seed = 1; seed <= 24; seed++) {
        Vec2 top, foot;
        World w({seed, 2, 0});
        if (!slope(w, top, foot)) continue;
        tried++;
        // Climbing takes longer than coming down.
        auto walk = [&](Vec2 from, Vec2 to) {
            EntityId id = w.spawnUnit(0, Kind::Spearhand, from);
            w.issue({Cmd::Move, 0, {id}, to, {}, 0, 0});
            int t = 0;
            for (; t < 600 && dist(w.get(id)->pos, to) > 0.5f; t++) { w.tick(); w.events.clear(); }
            w.issue({Cmd::Destroy, 0, {id}, {}, {}, 0, 0});
            run(w, 0.2f);
            return t;
        };
        int up = walk(foot, top), down = walk(top, foot);
        CHECK(up < 600 && down < 600);
        slower += up > down;
        // Equal numbers: whoever holds the hill keeps it, whichever player that is.
        int p = int(seed & 1);
        std::vector<EntityId> hold, storm;
        for (int i = 0; i < 5; i++) {
            Vec2 off{(i % 3 - 1) * 0.6f, (i / 3) * 0.6f - 0.3f};
            hold.push_back(w.spawnUnit(p, Kind::Spearhand, top + off));
            storm.push_back(w.spawnUnit(1 - p, Kind::Spearhand, foot + off));
        }
        CHECK(w.sightOf(*w.get(hold[0])) > w.sightOf(*w.get(storm[0])));
        CHECK(w.slant(top, foot) == kDownhill && w.slant(foot, top) == kUphill && w.slant(top, top) == 1);
        w.issue({Cmd::AttackMove, 1 - p, storm, top, {}, 0, 0});
        run(w, 60);
        int a = 0, b = 0;
        for (EntityId id : hold) a += w.get(id) != nullptr;
        for (EntityId id : storm) b += w.get(id) != nullptr;
        held += a > b;
    }
    std::printf("  %d hills: climbing slower on %d, defenders held %d\n", tried, slower, held);
    CHECK(tried >= 12);
    CHECK(slower == tried);
    CHECK(held * 10 >= tried * 8);
}

static void buildingOnHills() {
    int slopes = 0, tops = 0;
    for (uint64_t seed = 1; seed <= 12; seed++) {
        World w({seed, 2, 0});
        w.player(0).res = {9000, 9000, 9000, 9000};
        for (int y = 1; y < w.size() - 2; y++)
            for (int x = 1; x < w.size() - 2; x++) {
                bool uneven = false;
                for (int oy = 0; oy < 2; oy++)
                    for (int ox = 0; ox < 2; ox++) uneven |= w.steep(x + ox, y + oy) || w.level(x + ox, y + oy) != w.level(x, y);
                const char* why = w.canPlace(0, Kind::Cottage, x, y);
                if (uneven) { slopes++; CHECK(why != nullptr); }
            }
    }
    // With someone there to see it, the top of a hill can be built on.
    for (uint64_t seed = 1; seed <= 12; seed++) {
        World w({seed, 2, 0});
        w.player(0).res = {9000, 9000, 9000, 9000};
        Vec2 top, foot;
        if (!slope(w, top, foot)) continue;
        EntityId man = w.spawnUnit(0, Kind::Fenner, foot);
        w.spawnUnit(0, Kind::Spearhand, top);
        run(w, 1);
        bool raised = false;
        for (int y = int(top.y) - 3; y <= int(top.y) + 3 && !raised; y++)
            for (int x = int(top.x) - 3; x <= int(top.x) + 3 && !raised; x++)
                if (w.inMap(x, y) && w.level(x, y) && !w.canPlace(0, Kind::Cottage, x, y)) {
                    CHECK(!w.issue({Cmd::Build, 0, {man}, {x + 0.5f, y + 0.5f}, {}, 0, int(Kind::Cottage)}));
                    run(w, 60);
                    raised = true;
                    CHECK(w.count(0, Kind::Cottage) == 1);
                }
        tops += raised;
    }
    std::printf("  %d uneven spots refused, cottages raised on %d hilltops\n", slopes, tops);
    CHECK(slopes > 0);
    CHECK(tops >= 6);
}

// Matches saved before there were hills have none, and must stay that way.
static void flatSaves() {
    World w({52, 2, 0});
    CHECK(w.hilly());
    std::vector<Ai> ais{{0, Skill::Fierce}, {1, Skill::Steady}};
    auto hilly = packMatch(w, ais);
    std::vector<uint8_t> flat(hilly.begin(), hilly.end() - long(4 + w.size() * w.size()));  // as 1.3 wrote it
    std::unique_ptr<World> old;
    std::vector<Ai> minds;
    CHECK(unpackMatch(flat, old, minds));
    if (!old) return;
    CHECK(!old->hilly() && old->height({40, 40}) == 0);
    CHECK(packMatch(*old, minds) == flat);
    play(*old, minds, 60 * kTicksPerSecond);
    CHECK(!old->hilly());
    auto steepened = hilly;
    steepened.back() = 200;
    CHECK(!unpackMatch(steepened, old, minds));
}

// ---------------------------------------------------------------- campaign

// Stands in for a sensible person. Leads the convoy of chapter two; elsewhere the computer
// player keeps our hold, and saves up when the chapter is about saving up.
struct Captain {
    Ai mind;
    int leg = 0;
    explicit Captain(Skill s) : mind(0, s) {}

    void think(World& w, const Mission& m) {
        if (m.index() == 1) { if (w.now() % 20 == 0) lead(w, m); return; }
        if (m.index() == 4 && w.now() > 13 * 60 * kTicksPerSecond) { if (w.now() % 20 == 0) hoard(w); return; }
        mind.think(w);
        if (m.index() == 2 && w.now() % 20 == 0) defend(w, m);
    }
    // Told to hold, so nobody marches off, and spare iron buys timber for more spears.
    void defend(World& w, const Mission& m) {
        if (m.markers().empty()) return;
        Vec2 post = m.markers()[0].pos;
        if (m.markers().size() > 1) post = (post + m.markers()[1].pos) * 0.5f;
        std::vector<EntityId> back;
        for (EntityId id : w.active())
            if (const Entity* e = w.get(id); e && e->owner == 0 && !isBuilding(e->kind) && e->kind != Kind::Fenner && !e->target && dist(e->pos, post) > 6 && dist(e->dest, post) > 6) back.push_back(id);
        if (!back.empty()) w.issue({Cmd::AttackMove, 0, back, post, {}, 0, 0});
        if (w.player(0).res[3] > 200 && w.player(0).res[1] < 150) w.issue({Cmd::Barter, 0, {}, {}, {}, 0, 3 * 4 + 1});
    }
    void lead(World& w, const Mission& m) {
        std::vector<EntityId> guard, folk;
        for (EntityId id : w.active())
            if (const Entity* e = w.get(id); e && e->owner == 0) (e->kind == Kind::Fenner ? folk : guard).push_back(id);
        // Markers are the fires not yet reached, then Sallow Hill.
        const auto& at = m.markers();
        const bool enough = m.markers().size() == 1;
        Vec2 to = enough ? at.back().pos : at.front().pos;
        auto far = [&](const std::vector<EntityId>& g, Vec2 p) { float d = 0; for (EntityId id : g) d = std::max(d, dist(w.get(id)->pos, p)); return d; };
        bool fighting = false;
        for (EntityId id : guard) fighting |= w.get(id)->target != 0;
        if (!guard.empty() && !fighting && far(guard, to) > 5) w.issue({Cmd::AttackMove, 0, guard, to, {}, 0, 0});
        // The families follow once the way is clear.
        if (guard.empty() || (!fighting && far(guard, to) < 7)) w.issue({Cmd::Move, 0, folk, to, {}, 0, 0});
    }
    void hoard(World& w) {
        for (EntityId id : mine(w, 0, Kind::Fenner)) {
            const Entity* e = w.get(id);
            if (e->order != Order::Idle && e->job != Res::Clay) continue;
            Res want = w.player(0).res[3] < 1200 ? Res::Iron : Res::Food;
            for (Res r : {want, Res::Food, Res::Timber}) {
                int t = w.nearestRes(e->pos, r, 40, 0);
                if (t >= 0 && !w.issue({Cmd::Gather, 0, {id}, {}, {}, 0, t})) break;
            }
        }
        if (w.player(0).res[1] > 200 && w.player(0).res[3] < 1200) w.issue({Cmd::Barter, 0, {}, {}, {}, 0, 1 * 4 + 3});
        std::vector<EntityId> army;
        for (EntityId id : w.active())
            if (const Entity* e = w.get(id); e && e->owner == 0 && !isBuilding(e->kind) && e->kind != Kind::Fenner && e->order == Order::Idle && !e->target && dist(e->pos, w.player(0).start) > 12) army.push_back(id);
        if (!army.empty()) w.issue({Cmd::AttackMove, 0, army, w.player(0).start + Vec2{0, 6}, {}, 0, 0});
    }
};

struct Tale { int outcome; double minutes; };
static Tale playChapter(int chapter, Skill skill, bool well, int limit = 50, bool talk = false) {
    std::unique_ptr<World> w;
    std::vector<Ai> ais;
    Mission m(chapter, skill, w, ais);
    Captain captain(Skill(std::min(2, int(skill) + 1)));
    while (!m.outcome() && w->now() < limit * 60 * kTicksPerSecond) {
        if (well) captain.think(*w, m);
        for (Ai& a : ais) a.think(*w);
        w->tick();
        m.tick(*w);
        w->events.clear();
        if (talk) for (const Word& x : m.words) std::printf("  %5.1f  %s\n", w->now() / 1200.0, x.text.c_str());
        m.words.clear();
        if (talk && w->now() % 2400 == 0) {
            const Player& p = w->player(0);
            std::printf("  %5.1f  pop %d/%d era %d  F%d T%d C%d I%d  kills %d losses %d |", w->now() / 1200.0, p.pop, p.popCap, p.era(), p.res[0], p.res[1], p.res[2], p.res[3], p.kills, p.losses);
            for (const Goal& g : m.goals()) std::printf(" %s%s;", g.done ? "+" : "-", g.text.c_str());
            std::printf("\n");
        }
    }
    return {m.outcome(), w->now() / 1200.0};
}

// Every chapter can be won by playing sensibly, and is lost by leaving our people to it.
static void chapterHolds(int chapter, Skill s) {
    {
        Tale well = playChapter(chapter, s, true), idle = playChapter(chapter, s, false);
        std::printf("  skill %d: played %s after %.1f min, left alone %s after %.1f min\n", int(s), well.outcome > 0 ? "won" : "NOT WON", well.minutes,
                    idle.outcome < 0 ? "lost" : "NOT LOST", idle.minutes);
        CHECK(well.outcome == 1);
        CHECK(idle.outcome == -1);
    }
}

static std::vector<uint8_t> packChapter(const World& w, const std::vector<Ai>& ais, Mission& m) {
    Writer ar;
    io(ar, m);
    auto match = packMatch(w, ais);
    ar.out.insert(ar.out.end(), match.begin(), match.end());
    return ar.out;
}

static void chapterSaves() {
    for (int c = 0; c < Mission::kChapters; c++) {
        std::unique_ptr<World> w, copy;
        std::vector<Ai> ais, minds;
        Mission m(c, Skill::Steady, w, ais), back;
        auto go = [](World& x, std::vector<Ai>& a, Mission& k, int seconds) {
            for (int i = 0; i < seconds * kTicksPerSecond; i++) { for (Ai& b : a) b.think(x); x.tick(); k.tick(x); x.events.clear(); }
        };
        go(*w, ais, m, 283);  // past the first events, and off any round number
        auto data = packChapter(*w, ais, m);
        Reader ar(data.data(), data.size());
        io(ar, back);
        CHECK(ar.ok && unpackMatch({ar.at, ar.end}, copy, minds));
        if (!copy) return;
        CHECK(back.resume(*copy));
        CHECK(back.goals().size() == m.goals().size() && copy->flood() == w->flood());
        CHECK(packChapter(*copy, minds, back) == data);
        go(*w, ais, m, 200);
        go(*copy, minds, back, 200);
        CHECK(packChapter(*copy, minds, back) == packChapter(*w, ais, m));
        // A chapter's state must not be put on a match it does not belong to.
        World other({1, c == 5 ? 2 : 3, 0});
        CHECK(!back.resume(other));
    }
}

static void watch(uint64_t seed, int players, int minutes) {
    players = std::clamp(players, 2, kMaxPlayers);
    World w({seed, players, 0});
    std::vector<Ai> ais;
    for (int p = 0; p < players; p++) ais.push_back({p, p == 0 ? Skill::Fierce : Skill::Steady});
    auto t0 = std::chrono::steady_clock::now();
    double worst = 0;
    for (int i = 0; i < minutes * 1200 && w.winner() < 0; i++) {
        auto a = std::chrono::steady_clock::now();
        for (Ai& x : ais) x.think(w);
        w.tick();
        w.events.clear();
        worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count());
        if (i % 1200 == 1199)
            for (int p = 0; p < players; p++) {
                const Player& pl = w.player(p);
                int idle = 0, men = 0;
                for (EntityId id : mine(w, p, Kind::Fenner)) { men++; idle += w.get(id)->order == Order::Idle; }
                std::printf("%2d min  P%d era %d pop %3d/%3d men %2d idle %2d  F%5d T%5d C%5d I%5d  kills %d razed %d\n", i / 1200 + 1, p, pl.era(),
                            pl.pop, pl.popCap, men, idle, pl.res[0], pl.res[1], pl.res[2], pl.res[3], pl.kills, pl.razed);
            }
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("winner %d at %.1f min, average tick %.3f ms, worst %.2f ms\n", w.winner(), w.now() / 1200.0, ms / double(w.now()), worst);
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "watch")) {
        watch(argc > 2 ? strtoull(argv[2], nullptr, 10) : 1, argc > 3 ? atoi(argv[3]) : 2, argc > 4 ? atoi(argv[4]) : 30);
        return 0;
    }
    if (argc > 4 && !std::strcmp(argv[1], "chapter")) {  // chapter <1-6> <skill 0-2> well|idle [talk]
        Tale t = playChapter(atoi(argv[2]) - 1, Skill(std::clamp(atoi(argv[3]), 0, 2)), !std::strcmp(argv[4], "well"), 60, argc > 5);
        std::printf("chapter %s skill %s %-4s: %s after %.1f min\n", argv[2], argv[3], argv[4], t.outcome > 0 ? "WON" : t.outcome < 0 ? "lost" : "undecided", t.minutes);
        return 0;
    }
    struct Test { std::string name; std::function<void()> fn; };
    std::vector<Test> tests = {
        {"gathering", gathering}, {"training", buildingAndTraining}, {"farming", farming}, {"walls", wallsAndGates},
        {"counters", counters}, {"rams", ramsBreakHalls}, {"barter", barter}, {"tide", tide},
        {"reachable", everyHoldIsReachable}, {"deterministic", deterministic}, {"saving", saving}, {"damaged_saves", damagedSaves},
        {"chapter_saves", chapterSaves},
        {"hills", hillsObeyTheRules}, {"high_ground", highGround}, {"building_on_hills", buildingOnHills}, {"flat_saves", flatSaves},
        {"matches31", [] { matches(31); }}, {"matches35", [] { matches(35); }}, {"matches39", [] { matches(39); }}, {"matches43", [] { matches(43); }},
    };
    static const char* skills[] = {"gentle", "steady", "fierce"};
    for (int c = 0; c < Mission::kChapters; c++)
        for (int k = 0; k < 3; k++) tests.push_back({"chapter" + std::to_string(c + 1) + "_" + skills[k], [=] { chapterHolds(c, Skill(k)); }});
    int ran = 0;
    for (auto& t : tests) {
        if (argc > 1 && t.name != argv[1]) continue;
        int before = failures;
        std::printf("%s\n", t.name.c_str());
        t.fn();
        std::printf("  %s\n", failures == before ? "ok" : "FAILED");
        ran++;
    }
    if (!ran) { std::printf("no such test\n"); return 2; }
    if (failures) std::printf("%d checks failed\n", failures);
    else std::printf("all passed\n");
    return failures != 0;
}
