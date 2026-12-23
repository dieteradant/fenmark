#include "world.h"

#include <cstring>

#include "mapgen.h"

namespace fen {

static constexpr float kTurn = 12;  // seconds the tide takes to come in or go out
static constexpr float kCarry = 12;
static constexpr float kPlotFood = 320;
static constexpr int kReseedTimber = 30;
static constexpr size_t kMaxEntities = 4096;

World::World(const WorldConfig& cfg) : cfg_(cfg), rng_(cfg.seed) {
    cfg_.players = std::clamp(cfg.players, 2, kMaxPlayers);
    n_ = cfg.size > 0 ? cfg.size : 64 + cfg_.players * 12;
    size_t total = size_t(n_ * n_);
    tiles_.resize(total);
    tileWorkers_.resize(total);
    level_.resize(total);
    corner_.resize(size_t((n_ + 1) * (n_ + 1)));
    g_.resize(total);
    from_.resize(total);
    stamp_.resize(total);
    closed_.resize(total);
    ents_.resize(kMaxEntities);
    gens_.resize(kMaxEntities);
    for (size_t i = kMaxEntities; i-- > 0;) free_.push_back(uint16_t(i));
    cn_ = n_ / 2 + 1;
    cells_.resize(size_t(cn_ * cn_));

    for (int p = 0; p < cfg_.players; p++) {
        Player& pl = players_[size_t(p)];
        pl.inGame = pl.alive = true;
        pl.res = {250, 250, 100, 0};
        pl.vis.assign(total, 0);
    }
    MapGen(*this, cfg_.seed * 7919 + 13).run();
    for (int p = 0; p < cfg_.players; p++) {
        Vec2 s = players_[size_t(p)].start;
        spawnBuilding(p, Kind::Moothall, int(s.x) - 2, int(s.y) - 2, true);
        for (int i = 0; i < 5; i++) {
            float a = 1.2f * i;
            spawnUnit(p, Kind::Fenner, s + Vec2{std::cos(a), std::sin(a)} * 3.2f);
        }
    }
    rebuildIndex();
    recount();
    updateVision();
}

// ---------------------------------------------------------------- queries

Entity* World::get(EntityId id) {
    size_t slot = id & 0xFFFF;
    if (!id || slot >= ents_.size()) return nullptr;
    Entity& e = ents_[slot];
    return e.alive && e.id == id ? &e : nullptr;
}

int World::tileOf(Vec2 p) const {
    int x = std::clamp(int(p.x), 0, n_ - 1), y = std::clamp(int(p.y), 0, n_ - 1);
    return idx(x, y);
}

float World::flood() const {
    const float kDry = rules_.dry, kWet = rules_.wet;
    float t = std::fmod(float(tick_ % int64_t((kDry + kWet + 2 * kTurn) * kTicksPerSecond)) * kDt, kDry + kWet + 2 * kTurn);
    if (t < kDry) return 0;
    if (t < kDry + kTurn) return (t - kDry) / kTurn;
    if (t < kDry + kTurn + kWet) return 1;
    return 1 - (t - kDry - kTurn - kWet) / kTurn;
}

float World::secondsToTurn() const {
    const float kDry = rules_.dry, kWet = rules_.wet;
    float t = float(tick_ % int64_t((kDry + kWet + 2 * kTurn) * kTicksPerSecond)) * kDt;
    if (t < kDry) return kDry - t;
    if (t < kDry + kTurn + kWet) return kDry + kTurn + kWet - t;
    return 0;
}

bool World::steep(int x, int y) const {
    if (!hilly_) return false;
    int a = cornerLevel(x, y);
    return cornerLevel(x + 1, y) != a || cornerLevel(x, y + 1) != a || cornerLevel(x + 1, y + 1) != a;
}

// Each tile is four triangles meeting in its middle, exactly as it is drawn.
float World::height(Vec2 p) const {
    if (!hilly_) return 0;
    int x = std::clamp(int(p.x), 0, n_ - 1), y = std::clamp(int(p.y), 0, n_ - 1);
    float u = std::clamp(p.x - float(x), 0.0f, 1.0f), v = std::clamp(p.y - float(y), 0.0f, 1.0f);
    float a = float(cornerLevel(x, y)), b = float(cornerLevel(x + 1, y)), c = float(cornerLevel(x + 1, y + 1)), d = float(cornerLevel(x, y + 1));
    if (a == b && b == c && c == d) return a;
    float m = (a + b + c + d) * 0.25f;
    // How far out from the middle, and along which edge.
    float du = u - 0.5f, dv = v - 0.5f;
    float out = 2 * std::max(std::abs(du), std::abs(dv));
    if (out < 0.0001f) return m;
    float s, e0, e1;
    if (std::abs(dv) >= std::abs(du)) { s = du / out + 0.5f; e0 = dv < 0 ? a : d; e1 = dv < 0 ? b : c; }
    else { s = dv / out + 0.5f; e0 = du < 0 ? a : b; e1 = du < 0 ? d : c; }
    return m + (e0 + (e1 - e0) * s - m) * out;
}

float World::slant(Vec2 from, Vec2 to) const {
    if (!hilly_) return 1;
    float d = height(from) - height(to);
    return d > 0.6f ? kDownhill : d < -0.6f ? kUphill : 1.0f;
}

float World::sightOf(const Entity& e) const {
    return def(e.kind).sight + (hilly_ ? std::floor(height(e.pos) + 0.5f) : 0.0f);
}

void World::settleHills() {
    // Two sweeps bring every tile to within one level of its neighbours, starting from the wet.
    std::vector<int> cap(level_.begin(), level_.end());
    for (size_t i = 0; i < cap.size(); i++)
        if (tiles_[i].terrain >= Terrain::Fen) cap[i] = -1;
        else cap[i] = std::min(cap[i], kMaxLevel);
    auto lower = [&](int x, int y, int dx, int dy) {
        if (inMap(x + dx, y + dy)) cap[size_t(idx(x, y))] = std::min(cap[size_t(idx(x, y))], cap[size_t(idx(x + dx, y + dy))] + 1);
    };
    for (int y = 0; y < n_; y++)
        for (int x = 0; x < n_; x++) { lower(x, y, -1, 0); lower(x, y, -1, -1); lower(x, y, 0, -1); lower(x, y, 1, -1); }
    for (int y = n_ - 1; y >= 0; y--)
        for (int x = n_ - 1; x >= 0; x--) { lower(x, y, 1, 0); lower(x, y, 1, 1); lower(x, y, 0, 1); lower(x, y, -1, 1); }
    for (size_t i = 0; i < cap.size(); i++) level_[i] = uint8_t(std::max(0, cap[i]));
    shapeCorners();
}

void World::shapeCorners() {
    hilly_ = false;
    for (int y = 0; y <= n_; y++)
        for (int x = 0; x <= n_; x++) {
            int h = 0;
            for (int oy = -1; oy <= 0; oy++)
                for (int ox = -1; ox <= 0; ox++)
                    if (inMap(x + ox, y + oy)) h = std::max(h, level(x + ox, y + oy));
            corner_[size_t(y * (n_ + 1) + x)] = uint8_t(h);
            hilly_ |= h > 0;
        }
}

bool World::visible(int p, Vec2 pos) const {
    return players_[size_t(p)].vis[size_t(tileOf(pos))] == 2;
}

bool World::canSee(int p, const Entity& e) const {
    if (e.owner == p) return true;
    if (!isBuilding(e.kind)) return visible(p, e.pos);
    for (int y = e.rect.y; y < e.rect.y + e.rect.h; y++)
        for (int x = e.rect.x; x < e.rect.x + e.rect.w; x++)
            if (players_[size_t(p)].vis[size_t(idx(x, y))] == 2) return true;
    return false;
}

bool World::canAfford(int p, const Cost& c) const {
    for (size_t i = 0; i < kResCount; i++)
        if (players_[size_t(p)].res[i] < c[i]) return false;
    return true;
}

const char* World::canPlace(int p, Kind k, int x, int y) const {
    const Def& d = def(k);
    for (int ty = y; ty < y + d.size; ty++)
        for (int tx = x; tx < x + d.size; tx++) {
            if (!inMap(tx, ty)) return "Outside the map";
            const Tile& t = tile(tx, ty);
            if (!players_[size_t(p)].vis[size_t(idx(tx, ty))]) return "Unexplored ground";
            if (t.terrain == Terrain::Water) return "Too deep to build";
            if (t.terrain == Terrain::Fen && k != Kind::Wall && k != Kind::Gate) return "Too wet to build";
            if (t.res != Res::None) return "Something is in the way";
            if (k != Kind::Wall && k != Kind::Gate && (steep(tx, ty) || level(tx, ty) != level(x, y))) return "Too steep to build";
            if (t.occ) {
                const Entity* o = get(t.occ);
                bool swap = k == Kind::Gate && o && o->kind == Kind::Wall && o->owner == p;
                if (!swap) return "Something is in the way";
            }
        }
    return nullptr;
}

int World::count(int p, Kind k, bool completeOnly) const {
    int c = 0;
    for (EntityId id : active_) {
        const Entity* e = get(id);
        if (e && e->owner == p && e->kind == k && (!completeOnly || e->done())) c++;
    }
    return c;
}

const char* World::canTrain(int p, Kind k) const {
    if (def(k).era > players_[size_t(p)].era()) return def(k).era == 1 ? "Needs the Oak Era" : "Needs the Brick Era";
    return nullptr;
}

const char* World::canResearch(int p, Tech t) const {
    const Player& pl = players_[size_t(p)];
    const TechDef& d = techDef(t);
    int lv = pl.level(t);
    if (lv >= d.maxLevel) return "Already known";
    if (t == Tech::OakEra && !count(p, Kind::MusterYard) && !count(p, Kind::SlingGreen)) return "Needs a Muster Yard or Sling Green";
    if (t == Tech::BrickEra && !pl.level(Tech::OakEra)) return "Needs the Oak Era";
    if (t == Tech::BrickEra && !count(p, Kind::Smithy)) return "Needs a Smithy";
    if (t != Tech::OakEra && t != Tech::BrickEra && pl.era() < d.era + lv) return d.era + lv == 1 ? "Needs the Oak Era" : "Needs the Brick Era";
    for (EntityId id : buildings_) {
        const Entity* b = get(id);
        if (!b || b->owner != p) continue;
        for (const QueueItem& q : b->queue)
            if (q.tech && q.id == int(t)) return "Already under way";
    }
    return nullptr;
}

Cost World::techCost(int p, Tech t) const {
    Cost c = techDef(t).cost;
    for (int& v : c) v *= players_[size_t(p)].level(t) + 1;
    return c;
}

float World::maxHp(const Entity& e) const {
    float hp = def(e.kind).hp;
    if (!isBuilding(e.kind)) return hp;
    const Player& p = players_[e.owner];
    hp *= 1.0f + 0.25f * p.level(Tech::Masonry);
    if (e.kind == Kind::Wall || e.kind == Kind::Gate) hp *= 1.0f + 0.6f * p.era();
    return hp;
}

float World::attackOf(const Entity& e) const {
    float a = def(e.kind).attack;
    const Player& p = players_[e.owner];
    if (e.kind == Kind::Spearhand || e.kind == Kind::Rider || e.kind == Kind::Warden) a += 2.0f * p.level(Tech::Edges);
    if (e.kind == Kind::Slinger || e.kind == Kind::Tower || e.kind == Kind::Moothall) a += 1.0f * p.level(Tech::Shot);
    return a;
}

float World::rangeOf(const Entity& e) const {
    float r = def(e.kind).range;
    if (e.kind == Kind::Slinger || e.kind == Kind::Tower) r += 1.0f * players_[e.owner].level(Tech::Shot);
    if (r > 0 && hilly_) r += 0.5f * std::floor(height(e.pos) + 0.5f);
    return r;
}

float World::armorOf(const Entity& e, bool shot) const {
    float a = shot ? def(e.kind).shotArmor : def(e.kind).armor;
    if (!isBuilding(e.kind) && e.kind != Kind::Fenner && def(e.kind).cls != Armor::Siege)
        a += float(players_[e.owner].level(Tech::Coats));
    return a;
}

float World::gap(const Entity& a, const Entity& b) const {
    if (isBuilding(b.kind)) return isBuilding(a.kind) ? b.rect.distTo(a.pos) - a.rect.w * 0.5f : std::max(0.0f, b.rect.distTo(a.pos) - 0.25f);
    if (isBuilding(a.kind)) return std::max(0.0f, a.rect.distTo(b.pos) - 0.25f);
    return std::max(0.0f, dist(a.pos, b.pos) - 0.55f);
}

int World::nearestRes(Vec2 from, Res r, float radius, int p, int maxWorkers) const {
    int cx = int(from.x), cy = int(from.y), R = int(radius);
    float best = 1e9f;
    int found = -1;
    for (int y = std::max(0, cy - R); y <= std::min(n_ - 1, cy + R); y++)
        for (int x = std::max(0, cx - R); x <= std::min(n_ - 1, cx + R); x++) {
            const Tile& t = tile(x, y);
            if (t.res != r || !players_[size_t(p)].vis[size_t(idx(x, y))]) continue;
            float d = dist(from, {x + 0.5f, y + 0.5f});
            if (d > radius) continue;
            int w = tileWorkers_[size_t(idx(x, y))];
            if (w >= maxWorkers) continue;
            d += w * 1.2f;
            if (d >= best) continue;
            if (!passable(x + 1, y, p) && !passable(x - 1, y, p) && !passable(x, y + 1, p) && !passable(x, y - 1, p)) continue;
            best = d;
            found = idx(x, y);
        }
    return found;
}

EntityId World::nearestDropsite(int p, Vec2 from) const {
    float best = 1e9f;
    EntityId found = 0;
    for (EntityId id : buildings_) {
        const Entity* b = get(id);
        if (!b || b->owner != p || !b->done() || (b->kind != Kind::Moothall && b->kind != Kind::Storehouse)) continue;
        float d = b->rect.distTo(from);
        if (d < best) { best = d; found = id; }
    }
    return found;
}

uint64_t World::hash() const {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull;
    };
    mix(&tick_, sizeof tick_);
    for (EntityId id : active_) {
        const Entity* e = get(id);
        if (!e) continue;
        mix(&e->id, sizeof e->id);
        mix(&e->pos, sizeof e->pos);
        mix(&e->hp, sizeof e->hp);
    }
    for (int p = 0; p < cfg_.players; p++) mix(players_[size_t(p)].res.data(), sizeof(int) * kResCount);
    return h;
}

// ---------------------------------------------------------------- bookkeeping

void World::emit(Ev t, Vec2 p, int player, int arg) {
    if (events.size() < 2048) events.push_back({t, p, player, arg});
}

void World::refreshBlock(int x, int y) {
    Tile& t = tiles_[size_t(idx(x, y))];
    uint8_t b = 0;
    if (t.terrain == Terrain::Water || t.res != Res::None) b = 0xFF;
    else if (const Entity* o = get(t.occ)) {
        if (o->kind == Kind::Plot) b = 0;
        else if (o->kind == Kind::Gate) b = uint8_t(0xFF & ~(1u << o->owner));
        else b = 0xFF;
    }
    t.block = b;
}

void World::markRect(const Entity& b) {
    for (int y = b.rect.y; y < b.rect.y + b.rect.h; y++)
        for (int x = b.rect.x; x < b.rect.x + b.rect.w; x++) refreshBlock(x, y);
}

EntityId World::spawnUnit(int p, Kind k, Vec2 pos) {
    if (free_.empty()) return 0;
    uint16_t slot = free_.back();
    free_.pop_back();
    Entity& e = ents_[slot];
    e = Entity{};
    e.id = (uint32_t(++gens_[slot]) << 16) | slot;
    e.alive = true;
    e.kind = k;
    e.owner = uint8_t(p);
    e.pos = freeSpotNear(pos, p);
    e.prev = e.home = e.pos;
    e.hp = def(k).hp;
    active_.push_back(e.id);
    return e.id;
}

EntityId World::spawnBuilding(int p, Kind k, int x, int y, bool complete) {
    if (free_.empty()) return 0;
    uint16_t slot = free_.back();
    free_.pop_back();
    Entity& e = ents_[slot];
    e = Entity{};
    e.id = (uint32_t(++gens_[slot]) << 16) | slot;
    e.alive = true;
    e.kind = k;
    e.owner = uint8_t(p);
    int s = def(k).size;
    e.rect = {x, y, s, s};
    e.pos = e.prev = e.rect.center();
    e.progress = complete ? 1.0f : 0.0f;
    e.hp = maxHp(e) * (complete ? 1.0f : 0.08f);
    e.seen = uint8_t(1u << p);
    e.stock = k == Kind::Plot ? kPlotFood : 0;
    for (int ty = y - 1; ty <= y + s && k == Kind::Plot; ty++)
        for (int tx = x - 1; tx <= x + s; tx++)
            if (inMap(tx, ty) && tile(tx, ty).terrain == Terrain::Fen) e.rich = true;
    for (int ty = y; ty < y + s; ty++)
        for (int tx = x; tx < x + s; tx++) tiles_[size_t(idx(tx, ty))].occ = e.id;
    active_.push_back(e.id);
    buildings_.push_back(e.id);
    markRect(e);
    if (k != Kind::Plot) ejectUnits(e.rect, e.id);
    return e.id;
}

void World::ejectUnits(const TileRect& r, EntityId) {
    for (EntityId id : active_) {
        Entity* u = get(id);
        if (!u || isBuilding(u->kind) || !r.has(int(u->pos.x), int(u->pos.y))) continue;
        if (passable(int(u->pos.x), int(u->pos.y), u->owner)) continue;
        u->pos = freeSpotNear(u->pos, u->owner);
    }
}

Vec2 World::freeSpotNear(Vec2 p, int player) const {
    int cx = int(p.x), cy = int(p.y);
    if (passable(cx, cy, player)) return p;
    for (int r = 1; r < 14; r++) {
        float best = 1e9f;
        Vec2 at = p;
        for (int y = cy - r; y <= cy + r; y++)
            for (int x = cx - r; x <= cx + r; x++) {
                if (std::max(std::abs(x - cx), std::abs(y - cy)) != r || !passable(x, y, player)) continue;
                float d = dist(p, {x + 0.5f, y + 0.5f});
                if (d < best) { best = d; at = {x + 0.5f, y + 0.5f}; }
            }
        if (best < 1e8f) return at;
    }
    return p;
}

Vec2 World::exitSpot(const Entity& b) const {
    Vec2 toward = b.hasRally ? b.rally : b.pos + Vec2{0, 5};
    float best = 1e9f;
    Vec2 at = b.pos;
    for (int y = b.rect.y - 1; y <= b.rect.y + b.rect.h; y++)
        for (int x = b.rect.x - 1; x <= b.rect.x + b.rect.w; x++) {
            if (b.rect.has(x, y) || !passable(x, y, b.owner)) continue;
            float d = dist(toward, {x + 0.5f, y + 0.5f});
            if (d < best) { best = d; at = {x + 0.5f, y + 0.5f}; }
        }
    return at;
}

void World::kill(Entity& e, int byPlayer) {
    if (!e.alive) return;
    bool b = isBuilding(e.kind);
    emit(b ? Ev::BuildingFell : Ev::UnitDied, e.pos, e.owner, int(e.kind));
    if (byPlayer >= 0 && byPlayer != e.owner) {
        if (b) players_[size_t(byPlayer)].razed++;
        else players_[size_t(byPlayer)].kills++;
        players_[e.owner].losses++;
    }
    e.alive = false;
    if (b)
        for (int y = e.rect.y; y < e.rect.y + e.rect.h; y++)
            for (int x = e.rect.x; x < e.rect.x + e.rect.w; x++) {
                Tile& t = tiles_[size_t(idx(x, y))];
                if (t.occ == e.id) t.occ = 0;
                refreshBlock(x, y);
            }
    free_.insert(free_.begin(), uint16_t(e.id & 0xFFFF));
}

void World::rebuildIndex() {
    auto dead = [&](EntityId id) { return !get(id); };
    active_.erase(std::remove_if(active_.begin(), active_.end(), dead), active_.end());
    buildings_.erase(std::remove_if(buildings_.begin(), buildings_.end(), dead), buildings_.end());
    for (auto& c : cells_) c.clear();
    for (EntityId id : active_) {
        Entity* e = get(id);
        if (!isBuilding(e->kind)) cells_[size_t(int(e->pos.y) / 2 * cn_ + int(e->pos.x) / 2)].push_back(id);
    }
}

void World::forNear(Vec2 p, float r, const std::function<void(Entity&)>& fn) const {
    int x0 = std::max(0, int(p.x - r) / 2), x1 = std::min(cn_ - 1, int(p.x + r) / 2);
    int y0 = std::max(0, int(p.y - r) / 2), y1 = std::min(cn_ - 1, int(p.y + r) / 2);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            for (EntityId id : cells_[size_t(y * cn_ + x)]) {
                Entity& e = ents_[id & 0xFFFF];
                if (e.alive && e.id == id) fn(e);
            }
}

void World::recount() {
    std::fill(tileWorkers_.begin(), tileWorkers_.end(), uint8_t(0));
    for (Player& p : players_) p.pop = p.popCap = 0;
    for (EntityId id : active_) {
        Entity* e = get(id);
        if (!e) continue;
        Player& p = players_[e->owner];
        if (isBuilding(e->kind)) {
            if (e->done()) p.popCap += def(e->kind).popGive;
            Entity* f = get(e->farmer);
            if (e->farmer && (!f || f->target != e->id || f->job != Res::Food)) e->farmer = 0;
        } else {
            p.pop++;
            if ((e->order == Order::Gather || e->order == Order::Return) && e->jobTile >= 0) tileWorkers_[size_t(e->jobTile)]++;
        }
    }
    for (Player& p : players_) p.popCap = std::min(p.popCap, kPopLimit);
}

void World::updateVision() {
    for (int p = 0; p < cfg_.players; p++)
        for (uint8_t& v : players_[size_t(p)].vis)
            if (v == 2) v = 1;
    for (EntityId id : active_) {
        const Entity* e = get(id);
        if (!e) continue;
        float s = e->done() ? sightOf(*e) : 2.0f;
        auto& vis = players_[e->owner].vis;
        int R = int(s) + 1, cx = int(e->pos.x), cy = int(e->pos.y);
        for (int y = std::max(0, cy - R); y <= std::min(n_ - 1, cy + R); y++)
            for (int x = std::max(0, cx - R); x <= std::min(n_ - 1, cx + R); x++) {
                float dx = x + 0.5f - e->pos.x, dy = y + 0.5f - e->pos.y;
                if (dx * dx + dy * dy <= s * s) vis[size_t(idx(x, y))] = 2;
            }
    }
    for (EntityId id : buildings_) {
        Entity* b = get(id);
        for (int p = 0; b && p < cfg_.players; p++)
            if (canSee(p, *b)) b->seen |= uint8_t(1u << p);
    }
}

void World::pay(int p, const Cost& c, int sign) {
    for (size_t i = 0; i < kResCount; i++) players_[size_t(p)].res[i] += sign * c[i];
}

// ---------------------------------------------------------------- commands

std::vector<std::pair<int, int>> World::wallTiles(Vec2 a, Vec2 b) {
    std::vector<std::pair<int, int>> out;
    int x0 = int(a.x), y0 = int(a.y), x1 = int(b.x), y1 = int(b.y);
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int guard = 0; guard < 80; guard++) {
        out.push_back({x0, y0});
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    return out;
}

void World::clearOrder(Entity& e) {
    e.order = Order::Idle;
    e.target = 0;
    e.path.clear();
    e.pathAt = 0;
    e.ps = PathState::None;
    e.job = Res::None;
    e.jobTile = -1;
    e.fails = e.stuck = 0;
    e.home = e.pos;
}

void World::setGather(Entity& e, Res r, int t, EntityId plot) {
    clearOrder(e);
    if (e.carryRes != r) { e.carry = 0; e.work = 0; }
    e.order = Order::Gather;
    e.job = r;
    e.jobTile = t;
    e.target = plot;
    if (Entity* b = get(plot)) {
        b->farmer = e.id;
        goTo(e, b->pos + Vec2{-0.2f, 0.15f});
    } else {
        tileWorkers_[size_t(t)]++;
        setGoal(e, {t % n_, t / n_, 1, 1}, true, {});
    }
}

const char* World::issue(const Command& c) {
    if (c.player < 0 || c.player >= cfg_.players || !players_[size_t(c.player)].alive) return "Out of the game";
    std::vector<Entity*> us;
    for (EntityId id : c.units)
        if (Entity* e = get(id); e && e->owner == c.player) us.push_back(e);

    switch (c.type) {
        case Cmd::Move:
        case Cmd::AttackMove: {
            // Fan out into rings of slots around the clicked point.
            std::vector<Vec2> slots;
            for (int r = 0; int(slots.size()) < int(us.size()) && r < 14; r++)
                for (int y = -r; y <= r; y++)
                    for (int x = -r; x <= r; x++) {
                        if (std::max(std::abs(x), std::abs(y)) != r) continue;
                        Vec2 q = c.pos + Vec2{x * 0.78f, y * 0.78f};
                        if (r == 0 || passable(int(std::floor(q.x)), int(std::floor(q.y)), c.player)) slots.push_back(q);
                    }
            // Front units take the far slots, which keeps lines from crossing.
            Vec2 mid{};
            int m = 0;
            for (Entity* e : us) if (!isBuilding(e->kind)) { mid = mid + e->pos; m++; }
            if (!m) return "No units";
            mid = mid * (1.0f / m);
            if (slots.size() > size_t(m)) slots.resize(size_t(m));
            Vec2 dir = c.pos - mid;
            auto along = [&](Vec2 v) { return v.x * dir.x + v.y * dir.y; };
            std::sort(slots.begin(), slots.end(), [&](Vec2 a, Vec2 b) { return along(a) > along(b); });
            std::vector<Entity*> order;
            for (Entity* e : us) if (!isBuilding(e->kind)) order.push_back(e);
            std::sort(order.begin(), order.end(), [&](Entity* a, Entity* b) {
                float x = along(a->pos), y = along(b->pos);
                return x != y ? x > y : a->id < b->id;
            });
            for (size_t i = 0; i < order.size(); i++) {
                Entity& e = *order[i];
                clearOrder(e);
                e.order = c.type == Cmd::Move ? Order::Move : Order::AttackMove;
                e.dest = slots.empty() ? c.pos : slots[std::min(i, slots.size() - 1)];
                goTo(e, e.dest);
            }
            return nullptr;
        }
        case Cmd::Attack: {
            Entity* t = get(c.target);
            if (!t || t->owner == c.player) return "Nothing to attack";
            for (Entity* e : us) {
                if (isBuilding(e->kind)) { e->target = t->id; continue; }
                clearOrder(*e);
                e->order = Order::Attack;
                e->target = t->id;
            }
            return nullptr;
        }
        case Cmd::Gather: {
            if (Entity* plot = get(c.target)) {
                if (plot->kind != Kind::Plot || plot->owner != c.player || !plot->done()) return "Not a working plot";
                size_t next = 0;
                for (Entity* e : us) {
                    if (e->kind != Kind::Fenner) continue;
                    if (next == 0) { setGather(*e, Res::Food, -1, plot->id); next = 1; continue; }
                    // Others spread to free plots close by.
                    for (EntityId id : buildings_) {
                        Entity* b = get(id);
                        if (!b || b->kind != Kind::Plot || b->owner != c.player || !b->done() || b->farmer || dist(b->pos, plot->pos) > 9) continue;
                        setGather(*e, Res::Food, -1, b->id);
                        break;
                    }
                }
                return nullptr;
            }
            if (c.arg < 0 || c.arg >= n_ * n_ || tile(c.arg).res == Res::None) return "Nothing to gather";
            Res r = tile(c.arg).res;
            Vec2 at{c.arg % n_ + 0.5f, c.arg / n_ + 0.5f};
            for (Entity* e : us) {
                if (e->kind != Kind::Fenner) continue;
                int t = tileWorkers_[size_t(c.arg)] < 3 ? c.arg : nearestRes(at, r, 7, c.player);
                setGather(*e, r, t < 0 ? c.arg : t, 0);
            }
            return nullptr;
        }
        case Cmd::Build: {
            if (c.arg < 0 || c.arg >= kKindCount) return "Unknown building";
            Kind k = Kind(c.arg);
            if (!isBuilding(k)) return "Not a building";
            if (def(k).era > players_[size_t(c.player)].era()) return def(k).era == 1 ? "Needs the Oak Era" : "Needs the Brick Era";
            int x = int(c.pos.x), y = int(c.pos.y);
            if (const char* why = canPlace(c.player, k, x, y)) return why;
            if (!canAfford(c.player, def(k).cost)) return "Not enough resources";
            bool any = false;
            for (Entity* e : us) any |= e->kind == Kind::Fenner;
            if (!any) return "Needs a Fenner";
            if (Entity* old = get(tile(x, y).occ)) kill(*old, -1);
            pay(c.player, def(k).cost, -1);
            EntityId id = spawnBuilding(c.player, k, x, y, false);
            for (Entity* e : us) {
                if (e->kind != Kind::Fenner) continue;
                clearOrder(*e);
                e->order = Order::Build;
                e->target = id;
            }
            return nullptr;
        }
        case Cmd::WallLine: {
            EntityId first = 0;
            const char* why = "Cannot build there";
            bool any = false;
            for (Entity* e : us) any |= e->kind == Kind::Fenner;
            if (!any) return "Needs a Fenner";
            for (auto [x, y] : wallTiles(c.pos, c.pos2)) {
                if (canPlace(c.player, Kind::Wall, x, y)) continue;
                if (!canAfford(c.player, def(Kind::Wall).cost)) { why = "Not enough resources"; break; }
                pay(c.player, def(Kind::Wall).cost, -1);
                EntityId id = spawnBuilding(c.player, Kind::Wall, x, y, false);
                if (!first) first = id;
            }
            if (!first) return why;
            for (Entity* e : us) {
                if (e->kind != Kind::Fenner) continue;
                clearOrder(*e);
                e->order = Order::Build;
                e->target = first;
            }
            return nullptr;
        }
        case Cmd::Assist: {
            Entity* b = get(c.target);
            if (!b || !isBuilding(b->kind) || b->owner != c.player) return "Nothing to work on";
            for (Entity* e : us) {
                if (e->kind != Kind::Fenner) continue;
                clearOrder(*e);
                e->order = Order::Build;
                e->target = b->id;
            }
            return nullptr;
        }
        case Cmd::Stop:
            for (Entity* e : us) clearOrder(*e);
            return nullptr;
        case Cmd::Train: {
            if (c.arg < 0 || c.arg >= int(Kind::Moothall)) return "Unknown unit";
            Kind k = Kind(c.arg);
            Entity* best = nullptr;  // shortest queue among the selected buildings
            for (Entity* e : us)
                if (e->kind == def(k).trainedAt && e->done() && (!best || e->queue.size() < best->queue.size())) best = e;
            if (!best) return "Nowhere to train";
            if (const char* why = canTrain(c.player, k)) return why;
            if (best->queue.size() >= 8) return "Queue is full";
            if (!canAfford(c.player, def(k).cost)) return "Not enough resources";
            pay(c.player, def(k).cost, -1);
            best->queue.push_back({false, c.arg, 0});
            return nullptr;
        }
        case Cmd::Research: {
            if (c.arg < 0 || c.arg >= kTechCount) return "Unknown craft";
            Tech t = Tech(c.arg);
            Entity* at = nullptr;
            for (Entity* e : us)
                if (e->kind == techDef(t).at && e->done() && (!at || e->queue.size() < at->queue.size())) at = e;
            if (!at) return "Nowhere to research";
            if (const char* why = canResearch(c.player, t)) return why;
            if (at->queue.size() >= 8) return "Queue is full";
            Cost cost = techCost(c.player, t);
            if (!canAfford(c.player, cost)) return "Not enough resources";
            pay(c.player, cost, -1);
            at->queue.push_back({true, c.arg, 0});
            return nullptr;
        }
        case Cmd::Barter: {
            int give = c.arg / 4, get4 = c.arg % 4;
            if (c.arg < 0 || give >= kResCount || give == get4) return "Nothing to barter";
            if (players_[size_t(c.player)].era() < 1) return "Needs the Oak Era";
            if (!count(c.player, Kind::Moothall)) return "Needs a Moothall";
            auto& bank = players_[size_t(c.player)].res;
            if (bank[size_t(give)] < kBarterGive) return "Not enough resources";
            bank[size_t(give)] -= kBarterGive;
            bank[size_t(get4)] += kBarterGain;
            return nullptr;
        }
        case Cmd::CancelQueue: {
            if (us.empty() || c.arg < 0 || size_t(c.arg) >= us[0]->queue.size()) return "Nothing to cancel";
            QueueItem q = us[0]->queue[size_t(c.arg)];
            pay(c.player, q.tech ? techCost(c.player, Tech(q.id)) : def(Kind(q.id)).cost, 1);
            us[0]->queue.erase(us[0]->queue.begin() + c.arg);
            return nullptr;
        }
        case Cmd::Rally:
            for (Entity* e : us)
                if (isBuilding(e->kind)) { e->hasRally = true; e->rally = c.pos; }
            return nullptr;
        case Cmd::Destroy:
            for (Entity* e : us) {
                if (isBuilding(e->kind) && !e->done()) {
                    Cost back = def(e->kind).cost;
                    for (int& v : back) v = int(v * (1.0f - e->progress));
                    pay(c.player, back, 1);
                }
                for (const QueueItem& q : e->queue) pay(c.player, q.tech ? techCost(c.player, Tech(q.id)) : def(Kind(q.id)).cost, 1);
                kill(*e, -1);
            }
            return nullptr;
    }
    return "Unknown command";
}

// ---------------------------------------------------------------- combat

void World::damage(EntityId id, float amount, int byPlayer, EntityId source) {
    Entity* t = get(id);
    if (!t) return;
    t->hp -= amount;
    emit(Ev::Hit, t->pos, t->owner, int(t->kind));
    if (byPlayer >= 0 && byPlayer != t->owner && tick_ - lastAlert_[t->owner] > 12 * kTicksPerSecond) {
        lastAlert_[t->owner] = tick_;
        emit(Ev::UnderAttack, t->pos, t->owner, int(t->kind));
    }
    if (t->hp <= 0) { kill(*t, byPlayer); return; }
    Entity* s = get(source);
    if (!s || s->owner == t->owner || isBuilding(t->kind)) return;
    // Soldiers standing about answer an attack, and call on neighbours.
    auto answer = [&](Entity& e) {
        if (e.kind == Kind::Fenner || e.kind == Kind::Ram || e.order != Order::Idle || e.target) return;
        e.home = e.pos;
        e.target = s->id;
    };
    answer(*t);
    forNear(t->pos, 4, [&](Entity& e) { if (e.owner == t->owner) answer(e); });
}

EntityId World::acquire(const Entity& e, float radius, bool structures) const {
    float best = radius;
    EntityId found = 0;
    if (e.kind != Kind::Ram)
        forNear(e.pos, radius + 1, [&](Entity& o) {
            if (o.owner == e.owner || !visible(e.owner, o.pos)) return;
            float d = gap(e, o);
            if (o.kind == Kind::Fenner) d += 1.5f;  // soldiers first
            if (def(e.kind).bonus > 0 && def(o.kind).cls == def(e.kind).bonusVs) d -= 1.0f;
            if (e.kind == Kind::Firepot && d < 1.5f) return;
            if (d < best) { best = d; found = o.id; }
        });
    if (found || !structures) return found;
    best = radius;
    for (EntityId id : buildings_) {
        const Entity* b = get(id);
        if (!b || b->owner == e.owner || !canSee(e.owner, *b)) continue;
        float d = gap(e, *b);
        if (d > radius) continue;
        if (b->kind == Kind::Tower) d -= 2;
        if (b->kind == Kind::Wall || b->kind == Kind::Gate || b->kind == Kind::Plot) d += 5;
        if (d < best) { best = d; found = id; }
    }
    return found;
}

void World::strike(Entity& e, Entity& t) {
    const Def& d = def(e.kind);
    e.cool = d.cooldown;
    e.swing = 1;
    if (d.range > 0) {
        Projectile s;
        s.from = s.pos = e.pos;
        s.to = isBuilding(t.kind) ? Vec2{std::clamp(e.pos.x, t.rect.x + 0.4f, t.rect.x + t.rect.w - 0.4f),
                                         std::clamp(e.pos.y, t.rect.y + 0.4f, t.rect.y + t.rect.h - 0.4f)} : t.pos;
        s.target = t.id;
        s.source = e.id;
        s.owner = e.owner;
        s.kind = e.kind;
        s.duration = std::max(0.12f, dist(s.from, s.to) / (e.kind == Kind::Firepot ? 6.5f : 11.0f));
        shots_.push_back(s);
        emit(e.kind == Kind::Firepot ? Ev::Fire : Ev::Shoot, e.pos, e.owner, int(e.kind));
        return;
    }
    float amount = attackOf(e) + (def(t.kind).cls == d.bonusVs ? d.bonus : 0) - armorOf(t, false);
    if (isBuilding(t.kind) && e.kind == Kind::Rider) amount *= 0.6f;
    amount *= slant(e.pos, t.pos);
    damage(t.id, std::max(1.0f, amount), e.owner, e.id);
}

void World::land(const Projectile& s) {
    const Def& d = def(s.kind);
    Entity* src = get(s.source);
    float base = src ? attackOf(*src) : d.attack;
    auto hit = [&](Entity& t, float scale) {
        float a = base + (def(t.kind).cls == d.bonusVs ? d.bonus : 0);
        damage(t.id, std::max(1.0f, (a * scale - armorOf(t, true)) * slant(s.from, t.pos)), s.owner, s.source);
    };
    if (s.kind != Kind::Firepot) {
        if (Entity* t = get(s.target)) hit(*t, 1);
        return;
    }
    emit(Ev::Fire, s.to, s.owner, 1);
    std::vector<EntityId> hits;
    forNear(s.to, 1.8f, [&](Entity& t) { if (t.owner != s.owner && dist(t.pos, s.to) < 1.5f) hits.push_back(t.id); });
    for (EntityId id : buildings_)
        if (Entity* b = get(id); b && b->owner != s.owner && b->rect.distTo(s.to) < 0.3f) hits.push_back(id);
    for (EntityId id : hits)
        if (Entity* t = get(id)) hit(*t, isBuilding(t->kind) ? 1.0f : std::max(0.4f, 1.0f - dist(t->pos, s.to) * 0.5f));
}

void World::tickShots() {
    std::vector<Projectile> flying;
    std::swap(flying, shots_);
    for (Projectile& s : flying) {
        s.t += kDt;
        if (s.kind != Kind::Firepot)
            if (const Entity* t = get(s.target); t && !isBuilding(t->kind)) s.to = t->pos;
        float k = std::min(1.0f, s.t / s.duration);
        s.pos = s.from + (s.to - s.from) * k;
        if (k >= 1) land(s);
        else shots_.push_back(s);
    }
}

// Pursue and hit e.target. Returns false once the target is gone or cannot be reached.
bool World::fight(Entity& e) {
    Entity* t = get(e.target);
    if (!t || t->owner == e.owner) return false;
    if (!canSee(e.owner, *t) && !(isBuilding(t->kind) && (t->seen >> e.owner & 1))) return false;
    float d = gap(e, *t);
    float reach = def(e.kind).range > 0 ? rangeOf(e) : 0.32f;
    if (isBuilding(t->kind) && def(e.kind).range <= 0) reach = 0.6f;
    if (e.kind == Kind::Ram && !isBuilding(t->kind)) return false;
    if (d <= reach) {
        e.path.clear();
        e.pathAt = 0;
        e.ps = PathState::None;
        e.fails = 0;
        Vec2 to = t->pos - e.pos;
        e.face = std::atan2(to.y, to.x);
        if (e.cool <= 0) strike(e, *t);
        return true;
    }
    TileRect r = isBuilding(t->kind) ? t->rect : TileRect{int(t->pos.x), int(t->pos.y), 1, 1};
    if (!isBuilding(t->kind) && d < 1.6f && lineClear(e.pos, t->pos, e.owner, false)) {
        // Close quarters: step straight at them.
        e.path = {t->pos};
        e.pathAt = 0;
        e.ps = PathState::Following;
        e.goal = r;
        advance(e);
        return true;
    }
    bool moved = std::abs(r.x - e.goal.x) + std::abs(r.y - e.goal.y) > (d > 6 ? 3 : 1);
    if (e.ps == PathState::None || (moved && (tick_ + e.id) % 8 == 0)) {
        setGoal(e, r, isBuilding(t->kind), t->pos);
        return true;
    }
    if (e.ps == PathState::Arrived) {
        if (++e.fails > 3) {
            e.fails = 0;
            // Walled off. Break whatever enemy structure stands closest.
            if (e.partial && !(isBuilding(t->kind) && gap(e, *t) < 2)) {
                EntityId near = 0;
                float best = 3.5f;
                for (EntityId id : buildings_) {
                    const Entity* b = get(id);
                    if (!b || b->owner == e.owner || b->id == t->id || b->kind == Kind::Plot) continue;
                    float g = gap(e, *b);
                    if (g < best) { best = g; near = id; }
                }
                if (near) { e.target = near; e.ps = PathState::None; return true; }
            }
            return false;
        }
        e.ps = PathState::None;
        return true;
    }
    advance(e);
    return true;
}

// ---------------------------------------------------------------- unit orders

void World::tickUnit(Entity& e) {
    e.working = false;
    if (e.cool > 0) e.cool -= kDt;
    if (e.swing > 0) e.swing = std::max(0.0f, e.swing - kDt * 3.2f);
    bool soldier = e.kind != Kind::Fenner;
    bool scan = soldier && (tick_ + e.id) % 7 == 0;

    switch (e.order) {
        case Order::Idle:
            if (e.target) {
                bool leash = dist(e.pos, e.home) > 9.0f;
                if (leash || !fight(e)) {
                    e.target = leash ? 0 : acquire(e, def(e.kind).sight, false);
                    e.ps = PathState::None;
                    if (!e.target && dist(e.pos, e.home) > 1.0f) goTo(e, e.home);
                }
            } else {
                if (scan) e.target = acquire(e, def(e.kind).sight, false);
                if (e.ps == PathState::Following || e.ps == PathState::Pending) advance(e);
            }
            break;
        case Order::Move:
            advance(e);
            if (e.ps == PathState::Arrived) clearOrder(e);
            break;
        case Order::AttackMove:
            if (e.target) {
                if (scan && isBuilding(get(e.target) ? get(e.target)->kind : Kind::Fenner))
                    if (EntityId u = acquire(e, def(e.kind).sight, false)) { e.target = u; e.ps = PathState::None; }
                if (!fight(e)) {
                    e.target = acquire(e, def(e.kind).sight, true);
                    e.fails = 0;
                    if (e.target) e.ps = PathState::None;
                    else goTo(e, e.dest);
                }
            } else {
                if (soldier && (scan || e.ps == PathState::Arrived)) e.target = acquire(e, def(e.kind).sight, true);
                if (e.target) { e.ps = PathState::None; e.fails = 0; break; }
                advance(e);
                if (e.ps == PathState::Arrived) clearOrder(e);
            }
            break;
        case Order::Attack:
            if (!fight(e)) {
                Vec2 at = e.pos;
                clearOrder(e);
                e.home = at;
                if (soldier) e.target = acquire(e, def(e.kind).sight, true);
                if (e.target) e.order = Order::AttackMove, e.dest = at;
            }
            break;
        case Order::Gather: tickGather(e); break;
        case Order::Return: tickReturn(e); break;
        case Order::Build: tickBuild(e); break;
    }
}

void World::tickGather(Entity& e) {
    Player& p = players_[e.owner];
    auto toDrop = [&] {
        e.order = Order::Return;
        e.ps = PathState::None;
    };
    static const float kRate[kResCount] = {0.78f, 0.68f, 0.58f, 0.54f};
    static const Tech kHelp[kResCount] = {Tech::Flails, Tech::Axes, Tech::Picks, Tech::Picks};
    float rate = kRate[int(e.job)] * (1.0f + 0.2f * p.level(kHelp[int(e.job)]));

    if (e.jobTile < 0) {  // farming a plot
        Entity* b = get(e.target);
        if (!b || !b->done() || (b->farmer && b->farmer != e.id)) {
            // Look for another free plot, else stand idle.
            for (EntityId id : buildings_) {
                Entity* o = get(id);
                if (o && o->kind == Kind::Plot && o->owner == e.owner && o->done() && !o->farmer && dist(o->pos, e.pos) < 12) {
                    setGather(e, Res::Food, -1, id);
                    return;
                }
            }
            if (e.carry > 0) toDrop();
            else clearOrder(e);
            return;
        }
        b->farmer = e.id;
        if (!b->rect.has(int(e.pos.x), int(e.pos.y))) {
            advance(e);
            if (e.ps == PathState::Arrived || e.ps == PathState::None) goTo(e, b->pos + Vec2{-0.2f, 0.15f});
            return;
        }
        if (e.ps == PathState::Following) advance(e);
        if (b->stock <= 0) {
            if (p.res[int(Res::Timber)] < kReseedTimber) return;
            p.res[int(Res::Timber)] -= kReseedTimber;
            b->stock = kPlotFood;
        }
        e.working = true;
        e.work += rate * 0.86f * (b->rich ? 1.35f : 1.0f) * kDt;
        if (e.work >= 1) {
            e.work -= 1;
            b->stock -= 1;
            e.carry++;
            e.carryRes = Res::Food;
            if (e.carry % 4 == 0) emit(Ev::Dig, e.pos, e.owner);
        }
        if (e.carry >= int(kCarry)) toDrop();
        return;
    }

    Tile& t = tiles_[size_t(e.jobTile)];
    TileRect r{e.jobTile % n_, e.jobTile / n_, 1, 1};
    bool lost = t.res != e.job;
    float d = r.distTo(e.pos);
    if (!lost && d > 1.05f) {
        advance(e);
        if (e.ps == PathState::None) setGoal(e, r, true, {});
        if (e.ps != PathState::Arrived) return;
        e.ps = PathState::None;
        if (++e.fails < 4) {
            if (!e.partial) return;
        } else {
            clearOrder(e);
            return;
        }
        lost = true;  // cannot get there, try a neighbour
        tileWorkers_[size_t(e.jobTile)] = 9;
    }
    if (lost) {
        int next = nearestRes(r.center(), e.job, 11, e.owner);
        if (next < 0) {
            if (e.carry > 0) toDrop();
            else clearOrder(e);
            return;
        }
        e.jobTile = next;
        tileWorkers_[size_t(next)]++;
        setGoal(e, {next % n_, next / n_, 1, 1}, true, {});
        return;
    }
    e.ps = PathState::None;
    e.path.clear();
    e.working = true;
    e.fails = 0;
    Vec2 to = r.center() - e.pos;
    e.face = std::atan2(to.y, to.x);
    e.work += rate * kDt;
    if (e.work >= 1) {
        e.work -= 1;
        t.amount--;
        e.carry++;
        e.carryRes = e.job;
        if (e.carry % 2 == 0) emit(e.job == Res::Timber ? Ev::Chop : Ev::Dig, e.pos, e.owner, int(e.job));
        if (t.amount <= 0) {
            t.res = Res::None;
            refreshBlock(r.x, r.y);
        }
    }
    if (e.carry >= int(kCarry)) toDrop();
}

void World::tickReturn(Entity& e) {
    if (e.ps == PathState::None) {
        EntityId id = nearestDropsite(e.owner, e.pos);
        Entity* b = get(id);
        if (!b) { clearOrder(e); return; }
        setGoal(e, b->rect, true, {});
        return;
    }
    if (e.ps == PathState::Pending && e.path.empty()) return;
    // Any drop-off within arm's reach will do.
    EntityId id = nearestDropsite(e.owner, e.pos);
    Entity* b = get(id);
    if (b && b->rect.distTo(e.pos) < 1.0f) {
        Player& p = players_[e.owner];
        p.res[int(e.carryRes)] += e.carry;
        p.gathered[int(e.carryRes)] += e.carry;
        e.carry = 0;
        e.fails = 0;
        if (e.job == Res::None) { clearOrder(e); return; }
        e.order = Order::Gather;
        if (e.jobTile < 0) {
            if (Entity* plot = get(e.target)) goTo(e, plot->pos + Vec2{-0.2f, 0.15f});
        } else {
            if (tile(e.jobTile).res != e.job) {
                int next = nearestRes({e.jobTile % n_ + 0.5f, e.jobTile / n_ + 0.5f}, e.job, 11, e.owner);
                if (next < 0) { clearOrder(e); return; }
                e.jobTile = next;
            }
            setGoal(e, {e.jobTile % n_, e.jobTile / n_, 1, 1}, true, {});
        }
        return;
    }
    advance(e);
    if (e.ps == PathState::Arrived) {
        e.ps = PathState::None;
        if (++e.fails > 6) clearOrder(e);
    }
}

void World::tickBuild(Entity& e) {
    Entity* b = get(e.target);
    if (!b) { clearOrder(e); return; }
    if (b->done() && b->hp >= maxHp(*b)) { nextJob(e, *b); return; }
    float d = b->rect.distTo(e.pos);
    if (d > 1.05f) {
        if (e.ps == PathState::None) setGoal(e, b->rect, true, {});
        else advance(e);
        if (e.ps == PathState::Arrived) {
            e.ps = PathState::None;
            if (++e.fails > 4) clearOrder(e);
        }
        return;
    }
    e.path.clear();
    e.ps = PathState::None;
    e.fails = 0;
    e.working = true;
    Vec2 to = b->pos - e.pos;
    e.face = std::atan2(to.y, to.x);
    b->builders++;
    float helpers = 1.0f / (1.0f + 0.35f * float(std::max(0, b->buildersPrev - 1)));
    float step = kDt / def(b->kind).time * helpers;
    if (!b->done()) {
        b->progress += step;
        b->hp = std::min(maxHp(*b), b->hp + maxHp(*b) * 0.92f * step);
        if (b->progress >= 1) {
            b->progress = 1;
            emit(Ev::Built, b->pos, b->owner, int(b->kind));
        }
    } else {
        // Repairs cost a little timber.
        e.work += kDt;
        if (e.work >= 1) {
            e.work = 0;
            int& timber = players_[e.owner].res[int(Res::Timber)];
            if (timber < 2) { clearOrder(e); return; }
            timber -= 2;
        }
        b->hp = std::min(maxHp(*b), b->hp + maxHp(*b) * 0.7f * step);
    }
    if ((tick_ + e.id) % 14 == 0) { emit(Ev::Hammer, e.pos, e.owner); e.swing = 1; }
}

// After finishing a building a Fenner looks for sensible work nearby.
void World::nextJob(Entity& e, const Entity& built) {
    Vec2 at = built.pos;
    Kind k = built.kind;
    EntityId plot = built.id;
    clearOrder(e);
    e.work = 0;
    EntityId site = 0;
    float best = 14;
    for (EntityId id : buildings_) {
        const Entity* b = get(id);
        if (!b || b->owner != e.owner || b->done()) continue;
        float d = b->rect.distTo(e.pos);
        if (d < best) { best = d; site = id; }
    }
    if (site) { e.order = Order::Build; e.target = site; return; }
    if (k == Kind::Plot) {
        if (!get(plot)->farmer) { setGather(e, Res::Food, -1, plot); return; }
    }
    if (k == Kind::Storehouse || k == Kind::Moothall) {
        int pick = -1;
        float near = 1e9f;
        for (Res r : {Res::Timber, Res::Clay, Res::Iron, Res::Food}) {
            int t = nearestRes(at, r, 8, e.owner);
            if (t < 0) continue;
            float d = dist(at, {t % n_ + 0.5f, t / n_ + 0.5f});
            if (d < near) { near = d; pick = t; }
        }
        if (pick >= 0) setGather(e, tile(pick).res, pick, 0);
    }
}

// ---------------------------------------------------------------- buildings

void World::tickBuilding(Entity& b) {
    b.buildersPrev = b.builders;
    b.builders = 0;
    if (!b.done()) return;
    Player& p = players_[b.owner];
    if (b.cool > 0) b.cool -= kDt;

    if (def(b.kind).range > 0 && b.cool <= 0) {
        Entity* t = get(b.target);
        if (!t || gap(b, *t) > rangeOf(b) || !canSee(b.owner, *t)) {
            b.target = (tick_ + b.id) % 6 == 0 ? acquire(b, rangeOf(b), false) : 0;
            t = get(b.target);
        }
        if (t) strike(b, *t);
    }

    if (b.queue.empty()) return;
    QueueItem& q = b.queue.front();
    float need = q.tech ? techDef(Tech(q.id)).time : def(Kind(q.id)).time;
    if (q.t < need) { q.t += kDt; if (q.t < need) return; }
    if (q.tech) {
        std::vector<std::pair<EntityId, float>> ratio;
        for (EntityId id : buildings_)
            if (Entity* o = get(id); o && o->owner == b.owner) ratio.push_back({id, o->hp / maxHp(*o)});
        p.tech[size_t(q.id)]++;
        for (auto [id, r] : ratio)
            if (Entity* o = get(id)) o->hp = r * maxHp(*o);
        emit(Ev::Researched, b.pos, b.owner, q.id);
        b.queue.erase(b.queue.begin());
        return;
    }
    if (p.pop >= p.popCap) { q.t = need; return; }  // waits for room
    Kind k = Kind(q.id);
    b.queue.erase(b.queue.begin());
    EntityId id = spawnUnit(b.owner, k, exitSpot(b));
    p.pop++;
    emit(Ev::Trained, b.pos, b.owner, int(k));
    Entity* u = get(id);
    if (!u || !b.hasRally) return;
    int rt = tileOf(b.rally);
    const Entity* on = get(tile(rt).occ);
    if (k == Kind::Fenner && tile(rt).res != Res::None) {
        int t = tileWorkers_[size_t(rt)] < 3 ? rt : nearestRes(b.rally, tile(rt).res, 8, b.owner);
        setGather(*u, tile(rt).res, t < 0 ? rt : t, 0);
    } else if (k == Kind::Fenner && on && on->owner == b.owner && on->kind == Kind::Plot && on->done() && !on->farmer) {
        setGather(*u, Res::Food, -1, on->id);
    } else {
        u->order = Order::Move;
        u->dest = b.rally;
        goTo(*u, b.rally);
    }
}

void World::checkVictory() {
    if (winner_ >= 0) return;
    int left = 0, last = -1;
    for (int p = 0; p < cfg_.players; p++) {
        Player& pl = players_[size_t(p)];
        if (!pl.alive) continue;
        if (!(rules_.campers >> p & 1) && !count(p, Kind::Moothall)) {
            pl.alive = false;
            emit(Ev::Defeated, pl.start, p);
            for (EntityId id : active_)
                if (Entity* e = get(id); e && e->owner == p) kill(*e, -1);
            continue;
        }
        left++;
        last = p;
    }
    if (left == 1 && !rules_.campaign) winner_ = last;
}

void World::tick() {
    float before = flood();
    tick_++;
    float after = flood();
    if (before == 0 && after > 0) emit(Ev::Tide, {}, -1, 1);
    if (before == 1 && after < 1) emit(Ev::Tide, {}, -1, 0);

    rebuildIndex();
    if (tick_ % 5 == 0) updateVision();
    if (tick_ % 10 == 0) recount();
    servicePaths();
    // Spawning may append to active_, so walk by index over today's entities.
    size_t n = active_.size();
    for (size_t i = 0; i < n; i++) {
        Entity* e = get(active_[i]);
        if (!e) continue;
        e->prev = e->pos;
        if (isBuilding(e->kind)) tickBuilding(*e);
        else tickUnit(*e);
    }
    tickShots();
    separate();
    if (tick_ % 20 == 0) checkVictory();
}

}  // namespace fen
