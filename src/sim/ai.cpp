#include "ai.h"

namespace fen {

namespace {
struct Tuning { int pace, workers, firstWave, waveGap, waveSize, waveGrowth; };
Tuning tuning(Skill s) {
    switch (s) {
        case Skill::Gentle: return {50, 20, 600, 260, 7, 3};
        case Skill::Steady: return {24, 32, 420, 190, 10, 5};
        default: return {12, 46, 320, 140, 13, 8};
    }
}
bool within(const std::array<int, kResCount>& budget, const Cost& c) {
    for (size_t i = 0; i < kResCount; i++)
        if (c[i] > 0 && budget[i] < c[i]) return false;
    return true;
}
}  // namespace

Ai::View Ai::look(World& w) const {
    View v;
    for (EntityId id : w.active()) {
        Entity* e = w.get(id);
        if (!e || e->owner != p_) continue;
        if (isBuilding(e->kind)) {
            v.buildings.push_back(e);
            v.all[size_t(e->kind)]++;
            if (e->done()) v.have[size_t(e->kind)]++;
            else v.sites.push_back(e);
            if (e->kind == Kind::Moothall && e->done() && !v.hall) v.hall = e;
        } else if (e->kind == Kind::Fenner) v.workers.push_back(e);
        else v.army.push_back(e);
    }
    return v;
}

void Ai::think(World& w) {
    if (!w.player(p_).alive || (w.now() + p_ * 5) % tuning(skill_).pace) return;
    if (w.now() < 2) rng_ = Rng(uint64_t(p_) * 31 + 7);
    View v = look(w);
    if (v.hall) {
        assign(w, v);
        economy(w, v);
    }
    war(w, v);
}

bool Ai::place(World& w, View& v, Kind k, Vec2 near, int minR, int maxR) {
    const int s = def(k).size;
    for (int attempt = 0; attempt < 70; attempt++) {
        float r = minR + (maxR - minR) * std::min(1.0f, attempt / 45.0f) * rng_.unit() + rng_.unit();
        float a = rng_.unit() * 6.2831f;
        int x = int(near.x + std::cos(a) * r - s * 0.5f), y = int(near.y + std::sin(a) * r - s * 0.5f);
        if (w.canPlace(p_, k, x, y)) continue;
        // Leave a lane round everything so nobody gets walled in.
        bool clear = true;
        for (int ty = y - 1; ty <= y + s && clear; ty++)
            for (int tx = x - 1; tx <= x + s && clear; tx++) {
                if (!w.inMap(tx, ty)) { clear = false; break; }
                const Entity* o = w.get(w.tile(tx, ty).occ);
                if (o && !(k == Kind::Plot && o->kind == Kind::Plot)) clear = false;
                if (k != Kind::Storehouse && w.tile(tx, ty).res != Res::None && w.tile(tx, ty).res != Res::Timber) clear = false;
            }
        if (!clear) continue;
        Entity* who = nullptr;
        float best = 1e9f;
        for (Entity* e : v.workers) {
            if (e->order == Order::Build) continue;
            float d = dist(e->pos, {x + s * 0.5f, y + s * 0.5f}) + (e->job == Res::Timber || e->order == Order::Idle ? 0 : 4) + e->carry * 0.3f;
            if (d < best) { best = d; who = e; }
        }
        if (!who) return false;
        Command c{Cmd::Build, p_, {who->id}, {x + 0.5f, y + 0.5f}, {}, 0, int(k)};
        if (def(k).time >= 28)  // large works get a second pair of hands
            for (Entity* e : v.workers)
                if (e != who && e->order != Order::Build && e->job == Res::Timber && dist(e->pos, who->pos) < 10) { c.units.push_back(e->id); break; }
        return !w.issue(c);
    }
    return false;
}

int Ai::foodTile(World& w, const View& v) const {
    for (const Entity* b : v.buildings) {
        if (!b->done() || (b->kind != Kind::Moothall && b->kind != Kind::Storehouse)) continue;
        int t = w.nearestRes(b->pos, Res::Food, 9, p_);
        if (t >= 0) return t;
    }
    return -1;
}

void Ai::assign(World& w, View& v) {
    std::array<int, kResCount> on{};
    std::vector<Entity*> idle;
    for (Entity* e : v.workers) {
        if (e->order == Order::Idle) idle.push_back(e);
        else if (e->job != Res::None) on[size_t(e->job)]++;
    }

    // Unattended building sites come first.
    for (Entity* s : v.sites) {
        bool busy = false;
        for (Entity* e : v.workers) busy |= e->order == Order::Build && e->target == s->id;
        if (busy) continue;
        Entity* who = nullptr;
        float best = 1e9f;
        for (Entity* e : v.workers) {
            if (e->order == Order::Build) continue;
            float d = dist(e->pos, s->pos) - (e->order == Order::Idle ? 6 : 0);
            if (d < best) { best = d; who = e; }
        }
        if (who) w.issue({Cmd::Assist, p_, {who->id}, {}, {}, s->id, 0});
        std::erase(idle, who);
    }

    static const float kWant[3][kResCount] = {{.52f, .38f, .10f, .0f}, {.42f, .27f, .10f, .21f}, {.40f, .20f, .14f, .26f}};
    const float* want = kWant[w.player(p_).era()];
    const auto& bank = w.player(p_).res;

    // Shift one gatherer from a glut to a shortage.
    if (idle.empty() && v.workers.size() > 8) {
        int rich = -1, poor = -1;
        for (int r = 0; r < kResCount; r++) {
            if (want[r] <= 0) continue;
            if (bank[size_t(r)] > 700 && on[size_t(r)] > 2 && (rich < 0 || bank[size_t(r)] > bank[size_t(rich)])) rich = r;
            if (bank[size_t(r)] < 120 && (poor < 0 || bank[size_t(r)] < bank[size_t(poor)])) poor = r;
        }
        float n = float(v.workers.size());
        for (int r = 0; r < kResCount && rich < 0; r++)
            if (on[size_t(r)] > want[r] * n + 3) rich = r;
        if (rich >= 0 && poor >= 0 && rich != poor)
            for (Entity* e : v.workers)
                if (e->order == Order::Gather && int(e->job) == rich && e->carry < 3) { idle.push_back(e); on[size_t(rich)]--; break; }
    }

    for (Entity* e : idle) {
        float total = float(v.workers.size());
        std::array<std::pair<float, int>, kResCount> need;
        for (int r = 0; r < kResCount; r++) need[size_t(r)] = {want[r] * total - on[size_t(r)] + (bank[size_t(r)] < 60 && want[r] > 0 ? 1.0f : 0.0f), r};
        std::sort(need.begin(), need.end(), [](auto a, auto b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        for (auto [score, r] : need) {
            if (want[r] <= 0) continue;
            Command c{Cmd::Gather, p_, {e->id}, {}, {}, 0, -1};
            if (r == int(Res::Food)) {
                c.arg = foodTile(w, v);
                if (c.arg < 0)
                    for (Entity* b : v.buildings)
                        if (b->kind == Kind::Plot && b->done() && !b->farmer) { c.target = b->id; break; }
                if (c.arg < 0 && !c.target) continue;
            } else {
                float best = 1e9f;
                for (const Entity* b : v.buildings) {
                    if (!b->done() || (b->kind != Kind::Moothall && b->kind != Kind::Storehouse)) continue;
                    int t = w.nearestRes(b->pos, Res(r), 16, p_);
                    if (t < 0) continue;
                    float d = dist(b->pos, {t % w.size() + 0.5f, t / w.size() + 0.5f});
                    if (d < best) { best = d; c.arg = t; }
                }
                if (c.arg < 0) continue;
            }
            if (!w.issue(c)) { on[size_t(r)]++; break; }
        }
    }
}

void Ai::economy(World& w, View& v) {
    const Tuning tn = tuning(skill_);
    const Player& me = w.player(p_);
    const int era = me.era();
    const int workers = int(v.workers.size());
    const int army = int(v.army.size());
    auto budget = me.res;
    auto have = [&](Kind k) { return v.have[size_t(k)]; };
    auto all = [&](Kind k) { return v.all[size_t(k)]; };

    const Vec2 home = v.hall->pos;

    // Goals are visited in order of importance. A goal that cannot be paid for yet still
    // reserves its cost, so lesser wants never starve it.
    auto reserve = [&](const Cost& c) {
        bool ok = within(budget, c);
        for (size_t i = 0; i < kResCount; i++) budget[i] -= c[i];
        return ok;
    };
    auto build = [&](Kind k, Vec2 near, int minR, int maxR) {
        if (!reserve(def(k).cost)) return;
        // Cramped ground: fall back to anywhere round the hall, then further out.
        if (!place(w, v, k, near, minR, maxR) && k != Kind::Storehouse && !place(w, v, k, home, 5, 14)) place(w, v, k, home, 10, 22);
    };
    auto train = [&](Kind k, int maxQueue) {
        if (w.canTrain(p_, k)) return;
        Command c{Cmd::Train, p_, {}, {}, {}, 0, int(k)};
        int shortest = 99;
        for (Entity* b : v.buildings)
            if (b->kind == def(k).trainedAt && b->done()) { c.units.push_back(b->id); shortest = std::min(shortest, int(b->queue.size())); }
        if (c.units.empty() || shortest >= maxQueue) return;
        if (reserve(def(k).cost)) w.issue(c);
    };
    auto research = [&](Tech t) {
        if (w.canResearch(p_, t)) return;
        Command c{Cmd::Research, p_, {}, {}, {}, 0, int(t)};
        for (Entity* b : v.buildings)
            if (b->kind == techDef(t).at && b->done()) c.units.push_back(b->id);
        if (c.units.empty()) return;
        if (reserve(w.techCost(p_, t))) w.issue(c);
    };

    Vec2 mid{w.size() * 0.5f, w.size() * 0.5f};
    Vec2 front = home + (mid - home) * (9.0f / std::max(1.0f, dist(mid, home)));

    // Soldiers gather on the side facing the mere.
    for (Entity* b : v.buildings)
        if (!b->hasRally && (b->kind == Kind::MusterYard || b->kind == Kind::SlingGreen || b->kind == Kind::Stable || b->kind == Kind::Workshop))
            w.issue({Cmd::Rally, p_, {b->id}, front, {}, 0, 0});

    if (era == 0 && workers >= 16 && army >= 2) research(Tech::OakEra);
    if (workers < tn.workers) train(Kind::Fenner, 1);

    int coming = (all(Kind::Cottage) - have(Kind::Cottage)) * 6;
    if (me.popCap + coming < kPopLimit && me.pop + 3 + era * 3 >= me.popCap + coming) build(Kind::Cottage, home, 5, 13);

    if (workers >= 7)
        for (Res r : {Res::Timber, Res::Clay, Res::Iron}) {
            if (r == Res::Iron && era == 0 && workers < 14) continue;
            int t = w.nearestRes(home, r, me.res[size_t(r)] < 200 ? 36 : 22, p_);
            if (t < 0) continue;
            Vec2 at{t % w.size() + 0.5f, t / w.size() + 0.5f};
            float d = 1e9f;
            for (Entity* b : v.buildings)
                if (b->kind == Kind::Moothall || b->kind == Kind::Storehouse) d = std::min(d, b->rect.distTo(at));
            if (d > 4.5f) { build(Kind::Storehouse, at, 1, 4); break; }
        }

    int farmers = int((era == 0 ? 0.5f : 0.42f) * workers);
    int plotsWanted = farmers - (foodTile(w, v) >= 0 ? 6 : 0);
    if (all(Kind::Plot) < plotsWanted && all(Kind::Plot) - have(Kind::Plot) < 2) build(Kind::Plot, home, 4, 9);

    if (workers >= 10 && !all(Kind::MusterYard)) build(Kind::MusterYard, front, 0, 7);
    if (have(Kind::MusterYard) && army < 3 + int(skill_)) train(Kind::Spearhand, 1);

    if (workers >= 13 && !all(Kind::SlingGreen) && have(Kind::MusterYard)) build(Kind::SlingGreen, front, 1, 8);
    if (workers >= 12 && skill_ != Skill::Gentle) { research(Tech::Axes); research(Tech::Flails); }

    if (era >= 1) {
        if (!all(Kind::Smithy)) build(Kind::Smithy, home, 6, 13);
        if (!all(Kind::Stable)) build(Kind::Stable, front, 1, 9);
        if (era == 1 && workers >= 22 - (skill_ == Skill::Gentle ? 6 : 0) && have(Kind::Smithy)) research(Tech::BrickEra);
        if (!all(Kind::Workshop) && have(Kind::Smithy)) build(Kind::Workshop, front, 2, 9);
        if (all(Kind::Tower) < 1 + era) build(Kind::Tower, front, 1, 8);
        research(Tech::Edges);
        research(Tech::Coats);
        research(Tech::Picks);
        research(Tech::Shot);
        bool flush = me.res[0] > 900 && me.res[1] > 900;
        if (all(Kind::MusterYard) < (era >= 2 ? 2 : 1) + flush * 2) build(Kind::MusterYard, front, 1, 10);
        if (flush && all(Kind::SlingGreen) < 2) build(Kind::SlingGreen, front, 1, 10);
    }

    // Swap a glut for whatever the army is short of.
    if (era >= 1)
        for (Res get : {Res::Iron, Res::Clay})
            for (Res give : {Res::Timber, Res::Food})
                if (me.res[size_t(get)] < 150 && me.res[size_t(give)] > 650) {
                    w.issue({Cmd::Barter, p_, {}, {}, {}, 0, int(give) * 4 + int(get)});
                    break;
                }

    // Army mix. Siege is capped, the rest alternates by what is scarcest.
    std::array<int, kKindCount> n{};
    for (Entity* e : v.army) n[size_t(e->kind)]++;
    if (n[size_t(Kind::Ram)] < 1 + wave_) train(Kind::Ram, 1);
    if (n[size_t(Kind::Firepot)] < wave_) train(Kind::Firepot, 1);
    int depth = skill_ == Skill::Fierce ? 3 : 2;
    if (era >= 2) train(Kind::Warden, depth);
    train(Kind::Rider, 1);
    if (n[size_t(Kind::Slinger)] <= army / 2) train(Kind::Slinger, depth);
    if (n[size_t(Kind::Spearhand)] <= army / 2 || (me.res[0] > 800 && me.res[1] > 500)) train(Kind::Spearhand, depth);
}

void Ai::war(World& w, View& v) {
    const Tuning tn = tuning(skill_);
    const int now = int(w.now() / kTicksPerSecond);
    if (!nextWaveAt_) nextWaveAt_ = tn.firstWave;

    std::erase_if(strike_, [&](EntityId id) { return !w.get(id); });
    auto away = [&](const Entity* e) { return std::find(strike_.begin(), strike_.end(), e->id) != strike_.end(); };

    // Defend: answer any enemy near our buildings with everyone at home.
    const Entity* threat = nullptr;
    int foes = 0;
    for (EntityId id : w.active()) {
        const Entity* e = w.get(id);
        if (!e || e->owner == p_ || isBuilding(e->kind) || !w.canSee(p_, *e)) continue;
        for (const Entity* b : v.buildings)
            if (dist(b->pos, e->pos) < 11) { foes++; if (!threat) threat = e; break; }
    }
    if (threat) {
        Command c{Cmd::AttackMove, p_, {}, threat->pos, {}, 0, 0};
        for (Entity* e : v.army)
            if (e->order == Order::Idle && !e->target && e->kind != Kind::Ram && (!away(e) || foes > 5)) c.units.push_back(e->id);
        if (!c.units.empty()) w.issue(c);
    }

    // Nearest rival building of the closest surviving rival; halls matter most.
    auto objective = [&](Vec2 from) -> const Entity* {
        const Entity* best = nullptr;
        float score = 1e9f;
        for (EntityId id : w.active()) {
            const Entity* e = w.get(id);
            if (!e || e->owner == p_ || !isBuilding(e->kind)) continue;
            if (e->kind == Kind::Wall || e->kind == Kind::Gate || e->kind == Kind::Plot) continue;
            float d = dist(from, e->pos) - (e->kind == Kind::Moothall ? 12 : 0);
            if (d < score) { score = d; best = e; }
        }
        return best;
    };

    if (!strike_.empty()) {
        if (int(strike_.size()) * 5 < sent_) {
            // Broken: whoever is left goes home.
            if (v.hall) w.issue({Cmd::Move, p_, strike_, v.hall->pos + Vec2{0, 4}, {}, 0, 0});
            strike_.clear();
            nextWaveAt_ = now + tn.waveGap;
            return;
        }
        Command c{Cmd::AttackMove, p_, {}, {}, {}, 0, 0};
        Vec2 at{};
        for (EntityId id : strike_)
            if (Entity* e = w.get(id); e->order == Order::Idle && !e->target) { c.units.push_back(id); at = e->pos; }
        if (!c.units.empty())
            if (const Entity* o = objective(at)) { c.pos = o->pos; w.issue(c); }
    }

    int home = 0;
    for (Entity* e : v.army) home += !away(e);
    int needed = tn.waveSize + wave_ * tn.waveGrowth;
    bool full = w.player(p_).pop >= kPopLimit - 4;
    if (now >= nextWaveAt_ && (home >= needed || (full && home > 12)) && !threat) {
        for (Entity* e : v.army)
            if (!away(e)) strike_.push_back(e->id);
        sent_ = int(strike_.size());
        wave_++;
        nextWaveAt_ = now + tn.waveGap;
        if (const Entity* o = objective(v.army[0]->pos)) w.issue({Cmd::AttackMove, p_, strike_, o->pos, {}, 0, 0});
    }
}

}  // namespace fen
