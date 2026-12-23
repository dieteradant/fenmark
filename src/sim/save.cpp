#include "save.h"

namespace fen {

// When a field is added to any of these types, add it here and raise kSaveVersion in
// app/saves.h. The "saving" test compares a resumed match with the original and will
// catch most omissions.

template <class Ar> void io(Ar& ar, TileRect& r) { io(ar, r.x); io(ar, r.y); io(ar, r.w); io(ar, r.h); }
template <class Ar> void io(Ar& ar, QueueItem& q) { io(ar, q.tech); io(ar, q.id); io(ar, q.t); }
template <class Ar> void io(Ar& ar, Rng& r) { io(ar, r.s); }

template <class Ar> void io(Ar& ar, Tile& t) {
    io(ar, t.terrain); io(ar, t.res); io(ar, t.amount); io(ar, t.variant); io(ar, t.block); io(ar, t.occ);
}

template <class Ar> void io(Ar& ar, Entity& e) {
    io(ar, e.id); io(ar, e.alive); io(ar, e.kind); io(ar, e.owner); io(ar, e.pos); io(ar, e.prev); io(ar, e.hp); io(ar, e.face);
    io(ar, e.order); io(ar, e.path);
    uint32_t at = uint32_t(e.pathAt);
    io(ar, at);
    e.pathAt = at;
    io(ar, e.ps); io(ar, e.partial); io(ar, e.goal); io(ar, e.goalAdjacent); io(ar, e.goalPos);
    io(ar, e.target); io(ar, e.dest); io(ar, e.home); io(ar, e.cool); io(ar, e.swing); io(ar, e.working);
    io(ar, e.job); io(ar, e.jobTile); io(ar, e.carry); io(ar, e.carryRes); io(ar, e.work); io(ar, e.fails); io(ar, e.stuck);
    io(ar, e.rect); io(ar, e.progress); io(ar, e.queue); io(ar, e.hasRally); io(ar, e.rally); io(ar, e.farmer);
    io(ar, e.stock); io(ar, e.rich); io(ar, e.builders); io(ar, e.buildersPrev); io(ar, e.seen);
}

template <class Ar> void io(Ar& ar, Projectile& s) {
    io(ar, s.from); io(ar, s.pos); io(ar, s.to); io(ar, s.target); io(ar, s.source);
    io(ar, s.owner); io(ar, s.kind); io(ar, s.t); io(ar, s.duration);
}

template <class Ar> void io(Ar& ar, Player& p) {
    io(ar, p.inGame); io(ar, p.alive); io(ar, p.res); io(ar, p.tech); io(ar, p.pop); io(ar, p.popCap);
    io(ar, p.kills); io(ar, p.losses); io(ar, p.razed); io(ar, p.gathered); io(ar, p.start); io(ar, p.vis);
}

struct SaveIO {
    template <class Ar>
    static void config(Ar& ar, WorldConfig& c) { io(ar, c.seed); io(ar, c.players); io(ar, c.size); }

    template <class Ar>
    static void world(Ar& ar, World& w) {
        io(ar, w.tick_); io(ar, w.winner_); io(ar, w.rng_); io(ar, w.tiles_); io(ar, w.tileWorkers_);
        io(ar, w.gens_); io(ar, w.free_);
        // Whatever fell in the last moment of a tick is still listed until the next one.
        // Leave it out, as loading does, so that a reloaded match saves identically.
        std::vector<EntityId> active = w.active_, buildings = w.buildings_;
        if constexpr (!Ar::loading)
            for (auto* list : {&active, &buildings}) std::erase_if(*list, [&](EntityId id) { return !w.get(id); });
        io(ar, active); io(ar, buildings);
        if constexpr (Ar::loading) { w.active_ = std::move(active); w.buildings_ = std::move(buildings); }
        io(ar, w.pathQueue_); io(ar, w.shots_); io(ar, w.players_); io(ar, w.lastAlert_);
        // Only living entities are stored; each knows its slot from its id.
        std::vector<Entity> living;
        if constexpr (!Ar::loading)
            for (const Entity& e : w.ents_) if (e.alive) living.push_back(e);
        io(ar, living);
        if constexpr (Ar::loading) {
            for (Entity& e : w.ents_) e = Entity{};
            for (Entity& e : living) {
                size_t slot = e.id & 0xFFFF;
                if (slot >= w.ents_.size() || !e.alive) { ar.ok = false; return; }
                w.ents_[slot] = std::move(e);
            }
        }
    }

    template <class Ar>
    static void ai(Ar& ar, Ai& a) {
        io(ar, a.p_); io(ar, a.skill_); io(ar, a.wave_); io(ar, a.nextWaveAt_); io(ar, a.sent_); io(ar, a.strike_); io(ar, a.rng_);
    }

    // Everything the game later uses as an index must be in range.
    static bool sound(const World& w) {
        const size_t total = size_t(w.n_ * w.n_), slots = w.ents_.size();
        const int tiles = int(total);
        if (w.tiles_.size() != total || w.tileWorkers_.size() != total || w.gens_.size() != slots || w.free_.size() > slots) return false;
        if (w.tick_ < 0 || w.winner_ < -1 || w.winner_ >= w.cfg_.players) return false;
        for (uint16_t s : w.free_) if (s >= slots) return false;
        for (int p = 0; p < w.cfg_.players; p++) if (w.players_[size_t(p)].vis.size() != total) return false;
        for (const Tile& t : w.tiles_) if (t.terrain > Terrain::Water || t.res > Res::None) return false;
        auto inside = [&](Vec2 v) { return v.x >= 0 && v.y >= 0 && v.x < float(w.n_) && v.y < float(w.n_); };
        for (const Projectile& s : w.shots_) if (s.kind >= Kind::Count || s.owner >= w.cfg_.players || !inside(s.pos)) return false;
        for (const Entity& e : w.ents_) {
            if (!e.alive) continue;
            if (e.kind >= Kind::Count || e.owner >= w.cfg_.players || !inside(e.pos) || !inside(e.prev)) return false;
            if (e.order > Order::Build || e.ps > PathState::Arrived || e.job > Res::None || e.carryRes > Res::None) return false;
            if (e.jobTile < -1 || e.jobTile >= tiles) return false;
            if (isBuilding(e.kind) && (e.rect.x < 0 || e.rect.y < 0 || e.rect.w != def(e.kind).size || e.rect.h != e.rect.w ||
                                       e.rect.x + e.rect.w > w.n_ || e.rect.y + e.rect.h > w.n_)) return false;
            for (const QueueItem& q : e.queue)
                if (q.id < 0 || q.id >= (q.tech ? kTechCount : int(Kind::Moothall))) return false;
        }
        return true;
    }

    static std::vector<uint8_t> pack(const World& cw, const std::vector<Ai>& ais) {
        // Writer never changes what it visits.
        World& w = const_cast<World&>(cw);
        Writer ar;
        WorldConfig cfg = w.cfg_;
        cfg.size = w.n_;
        config(ar, cfg);
        world(ar, w);
        uint32_t n = uint32_t(ais.size());
        io(ar, n);
        for (const Ai& a : ais) ai(ar, const_cast<Ai&>(a));
        if (w.hilly_) io(ar, w.level_);  // flat matches are written as they were before there were hills
        return std::move(ar.out);
    }

    static bool unpack(const std::vector<uint8_t>& data, std::unique_ptr<World>& out, std::vector<Ai>& ais) {
        Reader ar(data.data(), data.size());
        WorldConfig cfg;
        config(ar, cfg);
        if (!ar.ok || cfg.players < 2 || cfg.players > kMaxPlayers || cfg.size < 40 || cfg.size > 256) return false;
        auto w = std::make_unique<World>(cfg);
        world(ar, *w);
        if (!ar.ok || !sound(*w)) return false;
        uint32_t n = 0;
        io(ar, n);
        if (n > uint32_t(kMaxPlayers)) return false;
        std::vector<Ai> minds(n, Ai(0, Skill::Steady));
        for (Ai& a : minds) {
            ai(ar, a);
            if (a.p_ < 0 || a.p_ >= cfg.players || a.skill_ < Skill::Gentle || a.skill_ > Skill::Fierce) return false;
        }
        std::fill(w->level_.begin(), w->level_.end(), uint8_t(0));
        if (ar.ok && ar.left()) {
            io(ar, w->level_);
            if (w->level_.size() != w->tiles_.size()) return false;
            for (uint8_t l : w->level_) if (l > kMaxLevel) return false;
        }
        if (!ar.ok || ar.left()) return false;
        w->shapeCorners();
        w->events.clear();
        w->rebuildIndex();
        out = std::move(w);
        ais = std::move(minds);
        return true;
    }
};

std::vector<uint8_t> packMatch(const World& w, const std::vector<Ai>& ais) { return SaveIO::pack(w, ais); }
bool unpackMatch(const std::vector<uint8_t>& d, std::unique_ptr<World>& w, std::vector<Ai>& ais) { return SaveIO::unpack(d, w, ais); }

}  // namespace fen
