#include "mission.h"

#include <cstdio>

namespace fen {

static const Chapter kChapter[Mission::kChapters] = {
    {"High Ground",
     "The winter flood took Heron hold in a single night. You and four others dragged what you could to this rise, the only dry ground in sight. "
     "Raise a new hold here. Do it quickly: Madder hold lies across the mere, and their scouts will soon learn how few you are.",
     "Food first, then timber. Keep the Moothall training Fenners, and have a few Spearhands standing by when the scouts come.",
     "There is smoke from your own hearths again. Madder's scouts have carried that news home with them.",
     "The rise is empty, and the water has the last of Heron hold.",
     2, 88, 11, 150, 48, 0b10},
    {"The Wet Road",
     "Some of the old hold's families are alive, camped on islets out in the fen. Take your guard to their fires, gather them up, and lead them "
     "to Sallow Hill on the far shore. Madder pickets watch the fords, and their riders are on your trail.",
     "You have no hold to fall back on here. Cross while the fen is dry, send the guard ahead of the families, and do not linger.",
     "The families sleep dry on Sallow Hill. In the morning they start asking where the grain is kept.",
     "Too few are left to reach Sallow Hill.",
     2, 128, 23, 110, 50, 0b11},
    {"Three Tides",
     "The harvest is in, and Madder hold wants it. Their war parties cross at every low water, each larger than the last. The marsh folk say the "
     "weather breaks after the third tide. Hold out until then, and keep a grain store standing.",
     "Madder comes from the far shore, so the stores stand in their way. Towers and slingers behind a wall of spears will hold them. Rams come later.",
     "The third tide goes out and nobody follows it in. Both sides count what they have left.",
     "The grain burned, and the hold with it.",
     2, 88, 34, 150, 48, 0b10},
    {"The Mere Watch",
     "Madder has raised three watchtowers round the mere, and nothing of yours moves without their knowing. Burn all three. The posts are held by "
     "stout garrisons but have no hold behind them. Do it before Madder's whole host is mustered, for that you cannot stand against.",
     "Towers outrange foot. Bring Log Rams and guard them from Spearhands, or wear a post down with slingers first.",
     "Three fires on the water. For the first time in a year, Madder hold cannot see you coming.",
     "The watchers saw it all, and Madder's host did the rest.",
     2, 100, 45, 150, 48, 0b10},
    {"Iron for the Barges",
     "The barge folk will carry your people's cause upriver, but they are paid in food and iron, and they leave with the sixth tide. Have the whole "
     "price in store before then. Madder hold has guessed what you are about, and will not wait politely.",
     "Goods you spend do not count, so stop buying in good time. From the Oak Era the Moothall barters spare timber for iron.",
     "The barges ride low as they pull away. Upriver, people are saying that Heron hold pays what it owes.",
     "The barges left on the tide without your cargo.",
     2, 88, 56, 150, 48, 0},
    {"The Long Tide",
     "The sea wall has gone, and the tides now stand twice as long as anyone remembers. Madder and Saffron holds are fighting each other for what dry "
     "land is left, and both mean to have yours. There will be one hold on the fen when the water settles. Bring down both their Moothalls.",
     "Low water is short now. Set out as the tide turns, not after, and let your rivals wear each other down.",
     "The water settles at last. Every hearth on the fen burns Heron reed, and the gates stand open.",
     "The long tide closes over the last of Heron hold.",
     3, 0, 67, 120, 96, 0},
};

const Chapter& Mission::chapter(int i) { return kChapter[std::clamp(i, 0, kChapters - 1)]; }

// Rearranges a freshly grown map before a chapter begins.
struct Stage {
    World& w;

    void remove(int p, bool hallToo) {
        for (EntityId id : std::vector<EntityId>(w.active_))
            if (Entity* e = w.get(id); e && e->owner == p && (hallToo || !isBuilding(e->kind))) w.kill(*e, -1);
        w.rebuildIndex();
    }
    void dryOut(int x, int y) {
        if (!w.inMap(x, y)) return;
        Tile& t = w.tiles_[size_t(w.idx(x, y))];
        if (t.occ) return;
        if (t.terrain >= Terrain::Fen) t.terrain = Terrain::Meadow;
        t.res = Res::None;
        t.amount = 0;
        w.refreshBlock(x, y);
    }
    // An island of dry open ground.
    void island(Vec2 at, int r) {
        for (int y = -r; y <= r; y++)
            for (int x = -r; x <= r; x++)
                if (x * x + y * y <= r * r + 1) { dryOut(int(at.x) + x, int(at.y) + y); level(int(at.x) + x, int(at.y) + y, 0); }
        w.settleHills();
    }
    void level(int x, int y, int to) { if (w.inMap(x, y)) w.level_[size_t(w.idx(x, y))] = uint8_t(to); }
    // A flat-topped rise, sloping away outside the radius.
    void rise(Vec2 at, float r, int to) {
        for (int y = -20; y <= 20; y++)
            for (int x = -20; x <= 20; x++) {
                int l = to - std::max(0, int(std::ceil(Vec2{float(x), float(y)}.len() - r)));
                int tx = int(at.x) + x, ty = int(at.y) + y;
                if (l > 0 && w.inMap(tx, ty) && l > w.level(tx, ty)) level(tx, ty, l);
            }
        w.settleHills();
    }
    // A ford, as the map generator makes them.
    void ford(Vec2 a, Vec2 b) {
        int steps = int(dist(a, b) * 2) + 1;
        for (int i = 0; i <= steps; i++) {
            Vec2 c = a + (b - a) * (float(i) / float(steps));
            for (int oy = -2; oy <= 2; oy++)
                for (int ox = -2; ox <= 2; ox++) {
                    int x = int(c.x) + ox, y = int(c.y) + oy;
                    if (!w.inMap(x, y) || ox * ox + oy * oy > 5) continue;
                    Tile& t = w.tiles_[size_t(w.idx(x, y))];
                    if (t.occ) continue;
                    if (t.terrain == Terrain::Water) t.terrain = Terrain::Fen;
                    t.res = Res::None;
                    t.amount = 0;
                    w.refreshBlock(x, y);
                }
        }
    }
    // Raises a finished building as near to a point as fits, with a lane left round it.
    EntityId put(int p, Kind k, Vec2 near) {
        const int s = def(k).size;
        for (int r = 0; r < 16; r++)
            for (int oy = -r; oy <= r; oy++)
                for (int ox = -r; ox <= r; ox++) {
                    if (std::max(std::abs(ox), std::abs(oy)) != r) continue;
                    int x = int(near.x) + ox - s / 2, y = int(near.y) + oy - s / 2;
                    bool ok = true;
                    for (int ty = y - 1; ty <= y + s && ok; ty++)
                        for (int tx = x - 1; tx <= x + s && ok; tx++) {
                            if (!w.inMap(tx, ty)) { ok = false; break; }
                            const Tile& t = w.tile(tx, ty);
                            ok = !t.occ && t.terrain < Terrain::Fen && (t.res == Res::None || t.res == Res::Timber) &&
                                 (tx < x || ty < y || tx >= x + s || ty >= y + s || (!w.steep(tx, ty) && w.level(tx, ty) == w.level(x, y)));
                        }
                    if (!ok) continue;
                    for (int ty = y; ty < y + s; ty++)
                        for (int tx = x; tx < x + s; tx++) dryOut(tx, ty);
                    return w.spawnBuilding(p, k, x, y, true);
                }
        return 0;
    }
    void men(int p, Kind k, int n, Vec2 at) {
        for (int i = 0; i < n; i++) w.spawnUnit(p, k, at + Vec2{float(i % 4) * 0.8f - 1.2f, float(i / 4) * 0.8f - 0.8f});
    }
    void finish() {
        w.settleHills();  // fords may have cut into them
        w.rebuildIndex();
        w.recount();
        w.updateVision();
        w.events.clear();
    }
};

static Vec2 turned(Vec2 v, float a) { return {v.x * std::cos(a) - v.y * std::sin(a), v.x * std::sin(a) + v.y * std::cos(a)}; }

int Mission::some(int n) const {
    int tenths = skill_ == Skill::Gentle ? 6 : skill_ == Skill::Steady ? 10 : 13;
    return std::max(1, (n * tenths + 5) / 10);
}

static constexpr int kFamilies = 3, kFamily = 4, kNeeded = 12;
static constexpr float kHill = 5.5f;

Mission::Mission(int chapter, Skill skill, std::unique_ptr<World>& out, std::vector<Ai>& ais)
    : chapter_(std::clamp(chapter, 0, kChapters - 1)), skill_(skill) {
    const Chapter& c = about();
    out = std::make_unique<World>(WorldConfig{c.seed, c.players, c.size});
    World& w = *out;
    w.setRules({true, c.campers, c.dry, c.wet});
    ais.clear();
    Stage st{w};
    const float n = float(w.size());
    const Vec2 mid{n * 0.5f, n * 0.5f}, home = w.player(0).start, far = w.player(1).start;
    const Vec2 ahead = (mid - home) * (1.0f / dist(mid, home)), side = turned(ahead, 1.5708f);
    for (int p = 0; p < c.players; p++)
        if (c.campers >> p & 1) st.remove(p, true);

    auto hold = [&](std::initializer_list<Kind> yards, int cottages, int fenners) {
        for (Kind k : yards) st.put(0, k, home + ahead * 8);
        for (int i = 0; i < cottages; i++) st.put(0, Kind::Cottage, home - ahead * 7);
        st.men(0, Kind::Fenner, fenners, home - ahead * 4 + side * 2);
    };

    switch (chapter_) {
        case 0: st.rise(home, 9.5f, 1); break;  // the high ground itself
        case 1: {
            places_ = {far, mid + side * (n * 0.30f), mid - side * (n * 0.20f) - ahead * (n * 0.05f), mid - side * (n * 0.27f) + ahead * (n * 0.20f)};
            for (int i = 1; i <= kFamilies; i++) {
                st.island(places_[size_t(i)], 4);
                st.ford(places_[size_t(i)], mid);
            }
            st.ford(places_[3], far);
            st.men(0, Kind::Fenner, 5, home);
            st.men(0, Kind::Spearhand, 8, home + ahead * 3);
            st.men(0, Kind::Slinger, 6, home + ahead * 1.5f);
            st.men(1, Kind::Spearhand, some(4), places_[1] - (places_[1] - mid) * 0.35f);
            st.men(1, Kind::Slinger, some(3), places_[2] - (places_[2] - mid) * 0.45f);
            st.men(1, Kind::Spearhand, some(3), places_[3] + (far - places_[3]) * 0.45f);
            st.men(1, Kind::Spearhand, some(3), mid + ahead * 12);
            st.men(1, Kind::Slinger, some(2), mid + ahead * 14);
            w.player(0).res = w.player(1).res = {0, 0, 0, 0};
            break;
        }
        case 2:
            w.player(0).tech[int(Tech::OakEra)] = 1;
            hold({Kind::MusterYard, Kind::SlingGreen}, 4, 9);
            marks_ = {st.put(0, Kind::Storehouse, home + ahead * 12 + side * 5), st.put(0, Kind::Storehouse, home + ahead * 12 - side * 5)};
            st.put(0, Kind::Tower, home + ahead * 13);
            st.men(0, Kind::Spearhand, 8, home + ahead * 6);
            st.men(0, Kind::Slinger, 6, home + ahead * 4);
            w.player(0).res = {450, 450, 400, 100};
            w.player(1).tech[int(Tech::OakEra)] = 1;
            break;
        case 3:
            w.player(0).tech[int(Tech::OakEra)] = 1;
            hold({Kind::MusterYard, Kind::SlingGreen, Kind::Workshop}, 4, 11);
            st.men(0, Kind::Spearhand, 5, home + ahead * 6);
            w.player(0).res = {450, 500, 250, 150};
            w.player(1).tech[int(Tech::OakEra)] = 1;
            for (float a : {1.45f, 3.1416f, -1.45f}) {
                Vec2 at = mid + turned(ahead * -1.0f, a) * (n * 0.30f);
                st.island(at, 6);
                st.rise(at, 3.5f, 2);
                st.ford(at, mid);
                places_.push_back(at);
                marks_.push_back(st.put(1, Kind::Tower, at));
                st.put(1, Kind::Cottage, at + Vec2{3, 3});
                st.men(1, Kind::Spearhand, some(5), at - Vec2{3, 1});
                st.men(1, Kind::Slinger, some(4), at + Vec2{-1, 3});
            }
            break;
        case 4:
            hold({}, 1, 3);
            ais.emplace_back(1, skill);
            break;
        case 5:
            w.player(0).tech[int(Tech::OakEra)] = 1;
            hold({Kind::MusterYard, Kind::SlingGreen, Kind::Smithy, Kind::Storehouse}, 4, 11);
            st.men(0, Kind::Spearhand, 6, home + ahead * 6);
            st.men(0, Kind::Slinger, 4, home + ahead * 4);
            w.player(0).res = {500, 500, 300, 200};
            ais.emplace_back(1, skill);
            ais.emplace_back(2, skill);
            break;
        default: break;
    }
    st.finish();
    judge(w);
    words.clear();
}

bool Mission::resume(World& w) {
    if (chapter_ < 0 || chapter_ >= kChapters || skill_ < Skill::Gentle || skill_ > Skill::Fierce || outcome_ < -1 || outcome_ > 1) return false;
    const Chapter& c = about();
    const size_t marks = chapter_ == 2 ? 2 : chapter_ == 3 ? 3 : 0, places = chapter_ == 1 ? 4 : chapter_ == 3 ? 3 : 0;
    if (w.playerCount() != c.players || marks_.size() != marks || places_.size() != places) return false;
    for (Vec2 p : places_) if (!(p.x >= 0 && p.y >= 0 && p.x < float(w.size()) && p.y < float(w.size()))) return false;
    w.setRules({true, c.campers, c.dry, c.wet});
    judge(w);
    words.clear();
    return true;
}

void Mission::goal(int i, const std::string& text, bool now) {
    if (now && !(met_ >> i & 1)) met_ |= 1u << i;
    goals_.push_back({text, bool(met_ >> i & 1)});
}

bool Mission::all() const {
    for (const Goal& g : goals_) if (!g.done) return false;
    return true;
}

void Mission::raid(World& w, Vec2 from, const Party& who, const char* news) {
    int i = 0;
    for (auto [k, n] : who)
        for (int j = 0; j < n; j++, i++)
            if (EntityId id = w.spawnUnit(1, k, from + Vec2{float(i % 5) * 0.8f - 1.6f, float(i / 5) * 0.8f - 1.6f})) raiders_.push_back(id);
    if (news) say(news, from, true);
}

// Raiders with nothing in front of them make for whatever of ours is nearest.
void Mission::drive(World& w) {
    std::erase_if(raiders_, [&](EntityId id) { return !w.get(id); });
    Command c{Cmd::AttackMove, 1, {}, {}, {}, 0, 0};
    Vec2 from{};
    for (EntityId id : raiders_)
        if (const Entity* e = w.get(id); e->order == Order::Idle && !e->target) { c.units.push_back(id); from = e->pos; }
    if (c.units.empty()) return;
    const Entity* best = nullptr;
    float score = 1e9f;
    for (EntityId id : w.active()) {
        const Entity* e = w.get(id);
        if (!e || e->owner != 0 || e->kind == Kind::Wall || e->kind == Kind::Gate || e->kind == Kind::Plot) continue;
        float d = dist(from, e->pos) + (isBuilding(e->kind) ? 0 : 30);  // buildings first, if there are any
        if (d < score) { score = d; best = e; }
    }
    if (!best) return;
    c.pos = best->pos;
    w.issue(c);
}

static std::string clock(int64_t ticks) {
    int s = int(std::max<int64_t>(0, (ticks + kTicksPerSecond - 1) / kTicksPerSecond));
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}
static std::string tally(const char* what, int have, int need) { return std::string(what) + "  " + std::to_string(std::min(have, need)) + "/" + std::to_string(need); }

void Mission::tick(World& w) {
    if (outcome_) return;
    if (w.now() % 40 == 0) drive(w);
    if (w.now() % 10 == 0) judge(w);
}

void Mission::judge(World& w) {
    const int64_t t = w.now();
    const int sec = int(t / kTicksPerSecond);
    const Player& me = w.player(0);
    const Vec2 far = w.player(1).start;
    const int64_t cycle = int64_t((about().dry + about().wet + 24) * kTicksPerSecond);
    using K = Kind;
    goals_.clear();
    markers_.clear();
    bool won = false, lost = !me.alive;

    switch (chapter_) {
        case 0: {
            int homes = w.count(0, K::Cottage);
            goal(0, tally("Build Cottages", homes, 3), homes >= 3);
            goal(1, tally("Grow to 20 people", me.pop, 20), me.pop >= 20);
            goal(2, "Build a Muster Yard", w.count(0, K::MusterYard) > 0);
            goal(3, "Enter the Oak Era", me.era() >= 1);
            if (stage_ == 0 && sec >= 270) { stage_++; raid(w, far, {{K::Spearhand, some(3)}}, "Madder scouts have found the rise. They are coming to take a closer look."); }
            if (stage_ == 1 && sec >= 430) { stage_++; raid(w, far, {{K::Spearhand, some(4)}, {K::Slinger, some(2)}}, "More Madder folk are crossing, and these ones are armed for it."); }
            if (stage_ >= 2 && sec >= 430 + (stage_ - 1) * 170) { stage_++; raid(w, far, {{K::Spearhand, some(3 + stage_)}, {K::Slinger, some(stage_)}}, "Another party from Madder hold is on its way."); }
            won = all();
            break;
        }
        case 1: {
            int men = 0, safe = 0, ours = 0;
            for (EntityId id : w.active()) {
                const Entity* e = w.get(id);
                if (!e || e->owner != 0) continue;
                ours++;
                if (e->kind == K::Fenner) { men++; safe += dist(e->pos, places_[0]) < kHill; }
                for (int i = 0; i < kFamilies; i++) {
                    Vec2 at = places_[size_t(i + 1)];
                    if ((stage_ >> i & 1) || dist(e->pos, at) > 6) continue;
                    stage_ |= 1 << i;
                    // Spawning would upset the list being walked, so it waits until after the loop.
                }
            }
            for (int i = 0; i < kFamilies; i++) {
                if (!(stage_ >> i & 1) || (stage_ >> (i + 8) & 1)) continue;
                stage_ |= 1 << (i + 8);
                for (int j = 0; j < kFamily; j++) w.spawnUnit(0, K::Fenner, places_[size_t(i + 1)] + Vec2{float(j % 2) * 0.9f - 0.5f, float(j / 2) * 0.9f - 0.5f});
                men += kFamily;
                say("A family is found. They will go where you lead them.", places_[size_t(i + 1)], false);
            }
            int found = 0;
            for (int i = 0; i < kFamilies; i++) {
                if (stage_ >> i & 1) found++;
                else markers_.push_back({places_[size_t(i + 1)], 3});
            }
            markers_.push_back({places_[0], kHill});
            goal(0, tally("Find the families", found, kFamilies), found >= kFamilies);
            goal(1, tally("Fenners on Sallow Hill", safe, kNeeded), safe >= kNeeded);
            int trail = stage_ >> 16;
            if (sec >= 130 + trail * 110) {
                stage_ += 1 << 16;
                raid(w, w.player(0).start, {{K::Rider, some(2 + trail)}, {K::Spearhand, some(1 + trail)}}, trail ? "More Madder riders are on your trail." : "Madder riders have picked up your trail. Keep moving.");
            }
            won = all();
            lost |= !ours || men + (kFamilies - found) * kFamily < kNeeded;
            break;
        }
        case 2: {
            int64_t end = 3 * cycle;
            int stores = 0;
            for (EntityId id : marks_) if (const Entity* b = w.get(id)) { stores++; markers_.push_back({b->pos, 1.8f}); }
            goal(0, "Hold until the third ebb  " + clock(end - t), t >= end);
            goals_.push_back({"Keep a grain store  " + std::to_string(stores) + " left", t >= end && stores > 0});
            static const int at[7] = {100, 200, 290, 380, 460, 530, 590};
            if (stage_ < 7 && sec >= at[stage_]) {
                const int s = ++stage_;
                Party p{{K::Spearhand, some(3 + s)}, {K::Slinger, some(s)}};
                if (s >= 3) p.push_back({K::Rider, some(s - 2)});
                if (stage_ == 5 || stage_ == 7) p.push_back({K::Ram, stage_ == 7 ? 2 : 1});
                raid(w, far, p, stage_ == 7 ? "Madder is sending everyone it has left. Hold on." : stage_ == 5 ? "This war party has brought a ram." : "A Madder war party is crossing the fen.");
            }
            lost |= !stores;
            won = !lost && t >= end;
            break;
        }
        case 3: {
            int left = 0;
            for (size_t i = 0; i < marks_.size(); i++)
                if (w.get(marks_[i])) { left++; markers_.push_back({places_[i], 3}); }
            goal(0, tally("Burn the watchtowers", 3 - left, 3), !left);
            const int host = 24 * 60;
            if (stage_ < 100) goals_.push_back({"Madder's host musters in  " + clock(int64_t(host) * kTicksPerSecond - t), !left});
            if (stage_ < 100 && left && sec >= 240 + stage_ * 200) {
                stage_++;
                raid(w, far, {{K::Spearhand, some(2 + stage_)}, {K::Slinger, some(1 + stage_)}, {K::Rider, some(1 + stage_ / 2)}}, "Raiders have set out from the watch posts.");
            }
            if (stage_ < 100 && left && sec >= host) {
                stage_ = 100;
                raid(w, far, {{K::Spearhand, some(26)}, {K::Slinger, some(18)}, {K::Rider, some(14)}, {K::Ram, 6}}, "The whole Madder host is on the march.");
            }
            won = !left;
            break;
        }
        case 4: {
            const int food = 2500, iron = 1200;
            const int64_t end = 5 * cycle + int64_t(about().dry) * kTicksPerSecond;
            goals_.push_back({tally("Food in store", me.res[0], food), me.res[0] >= food});
            goals_.push_back({tally("Iron in store", me.res[3], iron), me.res[3] >= iron});
            won = all();
            goals_.push_back({"The barges leave in  " + clock(end - t), won});
            if (!stage_ && t > end - 180 * kTicksPerSecond) { stage_ = 1; say("The barges leave in three minutes.", true); }
            lost |= !won && t >= end;
            break;
        }
        case 5:
            goal(0, "Bring down Madder's Moothall", !w.player(1).alive);
            goal(1, "Bring down Saffron's Moothall", !w.player(2).alive);
            won = all();
            break;
        default: break;
    }
    if (lost) outcome_ = -1;
    else if (won) outcome_ = 1;
}

}  // namespace fen
