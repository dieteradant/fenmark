#include "game.h"

#include <cstdio>
#include <ctime>

namespace fen {

static const Color kPaper = Color::hex(0xEFE3C6);
static const Color kWarn = Color::hex(0xF08A5D);
static const Color kNight = Color::hex(0x16181A);

// ------------------------------------------------------------ setup

static Color groundColor(const Tile& t) {
    float n = float(t.variant & 63) / 63.0f - 0.5f;
    switch (t.terrain) {
        case Terrain::Meadow: return mix(Color::hex(0x8E9A55), Color::hex(0xA3A35A), 0.5f + n * 0.7f);
        case Terrain::Heath: return mix(Color::hex(0xA8965A), Color::hex(0xB79A62), 0.5f + n * 0.7f);
        case Terrain::Fen: return mix(Color::hex(0x6E7A4B), Color::hex(0x7D7B4E), 0.5f + n);
        case Terrain::Water: return Color::hex(0x35626B).lit(1 + n * 0.05f);
    }
    return {};
}

void Game::start(int rivals, Skill skill, uint64_t seed) {
    world_ = std::make_unique<World>(WorldConfig{seed, rivals + 1, 0});
    mission_.reset();
    me_ = 0;
    names_.clear();
    ais_.clear();
    for (int p = 1; p <= rivals; p++) ais_.emplace_back(p, skill);
    resetView();
    seed_ = seed;
    centerOn(world_->player(0).start);
    say("Send your Fenners to the bilberries and the trees.", kPaper);
}

// Clears everything that belonged to the previous match.
void Game::resetView() {
    screen_ = Screen::Playing;
    mode_ = Mode::Normal;
    sheet_ = Sheet::None;
    confirm_.clear();
    quickLoadAt_ = -9;
    lastAuto_ = world_->now();
    dragging_ = leftHeld_ = panning_ = miniHeld_ = false;
    lastClicked_ = 0;
    sel_.clear();
    for (auto& g : groups_) g.clear();
    fx_.clear();
    notices_.clear();
    steps_ = {};
    focus_ = Field::None;
    chat_.clear();
    paused_ = reveal_ = help_ = briefing_ = hasAlert_ = wallDrag_ = false;
    speed_ = 1;
    acc_ = 0;
    zoom_ = 1.25f;
    tint_.clear();
    for (int i = 0; i < world_->size() * world_->size(); i++) tint_.push_back(groundColor(world_->tile(i)));
    for (int y = 0; y < world_->size(); y++)  // thin, dry turf shows where the slopes are
        for (int x = 0; x < world_->size(); x++)
            if (Color& c = tint_[size_t(y * world_->size() + x)]; world_->steep(x, y)) c = mix(c, Color::hex(0x8C7446), 0.42f);
    shadeHills();
}

// Light on the corners of the tiles, from a sun standing to the left. Taken from a softened
// copy of the ground, so hills look like earth and not like cut stone.
void Game::shadeHills() {
    const int n = world_->size(), m = n + 1;
    shade_.assign(size_t(m * m), 1.0f);
    if (!world_->hilly()) return;
    std::vector<float> soft(size_t(m * m)), next(size_t(m * m));
    for (int y = 0; y < m; y++)
        for (int x = 0; x < m; x++) soft[size_t(y * m + x)] = float(world_->cornerLevel(x, y));
    auto at = [&](int x, int y) { return soft[size_t(std::clamp(y, 0, n) * m + std::clamp(x, 0, n))]; };
    for (int pass = 0; pass < 1; pass++) {
        for (int y = 0; y < m; y++)
            for (int x = 0; x < m; x++)
                next[size_t(y * m + x)] = at(x, y) * 0.25f + (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1)) * 0.125f +
                                          (at(x - 1, y - 1) + at(x + 1, y - 1) + at(x - 1, y + 1) + at(x + 1, y + 1)) * 0.0625f;
        std::swap(soft, next);
    }
    for (int y = 0; y < m; y++)
        for (int x = 0; x < m; x++) {
            float gx = (at(x + 1, y) - at(x - 1, y)) * 0.5f, gy = (at(x, y + 1) - at(x, y - 1)) * 0.5f;
            // Turned to the left is bright, to the right or to us is darker, and height catches light.
            shade_[size_t(y * m + x)] = std::clamp(1 + 0.36f * (gx - gy) + 0.20f * (gx + gy) + 0.035f * at(x, y), 0.55f, 1.28f);
        }
}

// ------------------------------------------------------------ saved games

bool Game::save(const std::string& slot) {
    if (!saveable()) return false;
    SaveInfo info;
    info.savedAt = int64_t(std::time(nullptr));
    info.ticks = world_->now();
    info.era = world_->player(me_).era();
    info.pop = world_->player(me_).pop;
    info.rivals = world_->playerCount() - 1;
    info.skill = mission_ ? int(mission_->skill()) : ais_.empty() ? 1 : int(ais_[0].skill());
    if (mission_) info.chapter = mission_->index();
    info.hilly = world_->hilly();
    // The player's own view first, then the chapter if there is one, then the match.
    Writer ar;
    io(ar, cam_); io(ar, zoom_); io(ar, speed_); io(ar, guide_); io(ar, steps_); io(ar, sel_); io(ar, groups_);
    if (mission_) io(ar, *mission_);
    auto match = packMatch(*world_, ais_);
    ar.out.insert(ar.out.end(), match.begin(), match.end());
    return saves_.write(slot, info, ar.out);
}

bool Game::load(const std::string& slot) {
    SaveInfo info;
    std::vector<uint8_t> body;
    const char* why = saves_.read(slot, info, body);
    Vec2 cam;
    float zoom = 1.25f;
    int speed = 1;
    bool guide = true;
    std::array<bool, 7> steps{};
    std::vector<EntityId> sel;
    std::array<std::vector<EntityId>, 10> groups;
    std::unique_ptr<World> world;
    std::vector<Ai> ais;
    std::unique_ptr<Mission> mission;
    if (!why) {
        Reader ar(body.data(), body.size());
        io(ar, cam); io(ar, zoom); io(ar, speed); io(ar, guide); io(ar, steps); io(ar, sel); io(ar, groups);
        if (info.chapter >= 0) io(ar, *(mission = std::make_unique<Mission>()));
        if (!ar.ok || !unpackMatch({ar.at, ar.end}, world, ais) || (mission && !mission->resume(*world))) why = "This save is damaged";
    }
    if (why) {  // the current match is untouched
        say(why, kWarn);
        audio_.play(Sfx::Deny, 0.6f);
        return false;
    }
    leaveNet();
    world_ = std::move(world);
    ais_ = std::move(ais);
    mission_ = std::move(mission);
    me_ = 0;
    names_.clear();
    resetView();
    zoom_ = std::clamp(zoom, 0.6f, 2.6f);
    speed_ = std::clamp(speed, 1, 4);
    guide_ = guide;
    steps_ = steps;
    sel_ = std::move(sel);
    groups_ = std::move(groups);
    pruneSelection();
    centerOn(cam);
    paused_ = true;  // give the player a moment to find their feet
    say("Match loaded. Press P to carry on.", kPaper);
    return true;
}

void Game::autosave() {
    if (!saveable() || matchOver()) return;
    lastAuto_ = world_->now();
    if (!save("auto")) say("Could not write the autosave", kWarn);
}

void Game::openSheet(Sheet s) {
    slots_ = saves_.list();
    confirm_.clear();
    sheet_ = s;
}

void Game::toMenu() {
    leaveNet();
    page_ = Page::Main;
    backdrop();
}

void Game::backdrop() {
    // The menu plays over a computer-only match.
    Field typing = focus_;
    start(1, Skill::Fierce, 5 + seed_ % 97);
    focus_ = typing;
    ais_.emplace_back(0, Skill::Fierce);
    world_->events.clear();
    notices_.clear();
    reveal_ = true;
    screen_ = Screen::Menu;
    zoom_ = 1.5f;
    seed_ = SDL_GetTicks() * 31 + SDL_GetPerformanceCounter() % 100000;
}

// ------------------------------------------------------------ view

P Game::toScreen(float x, float y, float z) const { return flatScreen(x, y, z + lift({x, y})); }

P Game::flatScreen(float x, float y, float z) const {
    float cx = w_ * 0.5f, cy = screen_ == Screen::Menu ? h_ * 0.5f : kTop + (h_ - kTop - kBottom) * 0.5f;
    return {cx + ((x - cam_.x) - (y - cam_.y)) * 32 * zoom_, cy + ((x - cam_.x) + (y - cam_.y)) * 16 * zoom_ - z * 34 * zoom_};
}

// Raise the ground under the guess until it meets the pointer. Slopes are gentle enough that
// each round at least shrinks the error by a quarter.
Vec2 Game::toTile(P s) const {
    Vec2 t = flatTile(s);
    if (world_->hilly())
        for (int i = 0; i < 24; i++) t = flatTile({s.x, s.y + lift(t) * 34 * zoom_});
    return t;
}

Vec2 Game::flatTile(P s) const {
    P o = flatScreen(0, 0);
    float a = (s.x - o.x) / (32 * zoom_), b = (s.y - o.y) / (16 * zoom_);
    return {(a + b) * 0.5f, (b - a) * 0.5f};
}

void Game::clampCam() {
    if (!world_) return;
    cam_.x = std::clamp(cam_.x, 2.0f, world_->size() - 2.0f);
    cam_.y = std::clamp(cam_.y, 2.0f, world_->size() - 2.0f);
}

bool Game::overHud(P p) const {
    return screen_ == Screen::Playing && (p.y < kTop || p.y > h_ - kBottom);
}

float Game::lightAt(int x, int y) const {
    if (!world_->inMap(x, y)) return 0;
    if (reveal_) return 1;
    uint8_t v = world_->player(me_).vis[size_t(y * world_->size() + x)];
    return v == 2 ? 1.0f : v == 1 ? 0.55f : 0.0f;
}
float Game::lightCorner(int x, int y) const {
    return (lightAt(x, y) + lightAt(x - 1, y) + lightAt(x, y - 1) + lightAt(x - 1, y - 1)) * 0.25f;
}

Vec2 Game::lerped(const Entity& e) const { return e.prev + (e.pos - e.prev) * alpha_; }

// ------------------------------------------------------------ frame

void Game::fastForward(int ticks) {
    for (int i = 0; i < ticks && world_; i++) {
        advance();
        if (mission_ && mission_->outcome()) i = ticks;
        if (screen_ == Screen::Playing) {
            for (const Event& e : world_->events)
                if (e.type == Ev::Researched && e.player == me_) say(std::string(techDef(Tech(e.arg)).name) + " complete", kPaper);
        }
        world_->events.clear();
    }
    pruneSelection();
}

void Game::update(float dt) {
    dt = std::min(dt, 0.1f);
    time_ += dt;
    if (!world_) return;
    updateNet();

    if (screen_ == Screen::Menu) {
        float a = time_ * 0.02f;
        float n = world_->size() * 0.5f;
        cam_ = {n + std::cos(a) * n * 0.55f, n + std::sin(a) * n * 0.55f};
    } else {
        float s = 17.0f * dt / std::sqrt(zoom_);
        P d{};
        if (left_) d.x -= 1;
        if (right_) d.x += 1;
        if (up_) d.y -= 1;
        if (down_) d.y += 1;
        if (focused_ && mouseIn_ && !dragging_ && !panning_) {
            if (mouse_.x < 4) d.x -= 1;
            if (mouse_.x > w_ - 5) d.x += 1;
            if (mouse_.y < 3) d.y -= 1;
            if (mouse_.y > h_ - 4) d.y += 1;
        }
        cam_ = cam_ + Vec2{(d.x + d.y * 1.4f) * s * 0.7f, (d.y * 1.4f - d.x) * s * 0.7f};
        clampCam();
    }

    // An online match goes on behind menus, and after our own hold has fallen.
    const bool online = net_ && net_->state() == Session::State::Playing && screen_ != Screen::Menu;
    bool run = online || screen_ == Screen::Menu || (screen_ == Screen::Playing && !paused_ && !help_ && !briefing_ && sheet_ == Sheet::None);
    if (run) {
        acc_ += dt * (online ? net_->rate() : float(screen_ == Screen::Menu ? 2 : speed_));
        int guard = 0;
        while (acc_ >= kDt && guard++ < 8) {
            acc_ -= kDt;
            if (online) {
                if (!net_->step(world_, ais_)) { acc_ = kDt; break; }
            } else advance();
            if (world_->now() == printAt_) { std::printf("tick %lld hash %016llx resyncs %d\n", static_cast<long long>(printAt_), static_cast<unsigned long long>(world_->hash()), net_ ? net_->resyncs() : 0); std::fflush(stdout); }
            drainEvents();
        }
        if (guard >= 8) acc_ = 0;
        alpha_ = std::clamp(acc_ / kDt, 0.0f, 1.0f);
        if (screen_ == Screen::Menu && (world_->winner() >= 0 || world_->now() > 40 * 60 * kTicksPerSecond)) backdrop();
    }
    for (Fx& f : fx_) f.t += run ? dt * float(speed_) : 0;
    std::erase_if(fx_, [](const Fx& f) { return f.t >= f.life; });
    for (Notice& n : notices_) n.t += dt;
    std::erase_if(notices_, [](const Notice& n) { return n.t > 7; });
    pruneSelection();

    if (screen_ == Screen::Playing) {
        const Player& p = world_->player(me_);
        int food = 0, wood = 0;
        for (EntityId id : world_->active())
            if (const Entity* e = world_->get(id); e && e->owner == me_) { food += e->job == Res::Food; wood += e->job == Res::Timber; }
        steps_[0] |= food >= 3;
        steps_[1] |= wood >= 2;
        steps_[2] |= world_->count(me_, Kind::Cottage) > 0;
        steps_[3] |= p.pop >= 12;
        steps_[4] |= world_->count(me_, Kind::MusterYard) + world_->count(me_, Kind::SlingGreen) > 0;
        steps_[5] |= p.era() >= 1;
        steps_[6] |= p.razed > 0;
        if (world_->now() - lastAuto_ >= 180 * kTicksPerSecond) autosave();
        if (matchOver()) {
            screen_ = Screen::Over;
            reveal_ = true;
            cancelMode();
            sheet_ = Sheet::None;
            focus_ = Field::None;
            audio_.play(matchWon() ? Sfx::Win : Sfx::Lose, 1);
            if (mission_) chapterEnded();
        }
    }
}

float Game::hear(Vec2 p, float& pan) const {
    P s = toScreen(p.x, p.y);
    float dx = (s.x - w_ * 0.5f) / (w_ * 0.5f), dy = (s.y - h_ * 0.4f) / (h_ * 0.5f);
    pan = dx * 0.6f;
    float d = std::sqrt(dx * dx + dy * dy);
    return std::clamp(1.35f - d * 0.75f, 0.0f, 1.0f);
}
void Game::playAt(Sfx s, Vec2 p, float vol) {
    if (screen_ != Screen::Playing || !world_->visible(me_, p)) return;
    float pan = 0;
    float k = hear(p, pan);
    audio_.play(s, vol * k, pan);
}

void Game::drainEvents() {
    auto add = [&](int type, Vec2 pos, float life, Kind k, int pl) {
        if (fx_.size() < 400) fx_.push_back({type, {}, pos, 0, life, k, pl, float(fx_.size() * 37 % 100) / 100});
    };
    for (const Event& e : world_->events) {
        bool seen = reveal_ || (e.type != Ev::Tide && world_->visible(me_, e.pos));
        switch (e.type) {
            case Ev::Shoot: playAt(Sfx::Sling, e.pos, 0.4f); break;
            case Ev::Hit: if (seen) add(0, e.pos, 0.22f, Kind(e.arg), e.player); playAt(Sfx::Hit, e.pos, 0.35f); break;
            case Ev::Chop: if (seen) add(3, e.pos, 0.4f, Kind::Fenner, e.player); playAt(Sfx::Chop, e.pos, 0.28f); break;
            case Ev::Dig: playAt(Sfx::Dig, e.pos, 0.25f); break;
            case Ev::Hammer: playAt(Sfx::Hammer, e.pos, 0.3f); break;
            case Ev::Fire: if (seen && e.arg == 1) add(4, e.pos, 0.8f, Kind::Firepot, e.player); playAt(Sfx::Fire, e.pos, 0.7f); break;
            case Ev::UnitDied: if (seen) add(1, e.pos, 3.0f, Kind(e.arg), e.player); playAt(Sfx::Death, e.pos, 0.5f); break;
            case Ev::BuildingFell: if (seen) add(2, e.pos, 1.8f, Kind(e.arg), e.player); playAt(Sfx::Boom, e.pos, 0.9f); break;
            case Ev::Built:
                if (e.player == me_ && screen_ == Screen::Playing) {
                    if (Kind(e.arg) != Kind::Wall) playAt(Sfx::Built, e.pos, 0.6f);
                }
                break;
            case Ev::Trained: if (e.player == me_) playAt(Sfx::Trained, e.pos, 0.5f); break;
            case Ev::Researched:
                if (e.player == me_) {
                    say(std::string(techDef(Tech(e.arg)).name) + (e.arg < 2 ? " begins" : " complete"), Color::hex(0xF0C66A));
                    if (screen_ == Screen::Playing) audio_.play(Sfx::Built, 0.8f);
                }
                break;
            case Ev::UnderAttack:
                if (e.player == me_ && screen_ == Screen::Playing) {
                    lastAlert_ = e.pos;
                    hasAlert_ = true;
                    say(std::string(isBuilding(Kind(e.arg)) ? "Your hold is under attack" : "Your people are under attack") + "  (Space to look)", kWarn, e.pos, true);
                    audio_.play(Sfx::Alert, 0.7f);
                }
                break;
            case Ev::Defeated:
                if (e.player != me_) say(names_.empty() ? std::string(art::teamName(e.player)) + " hold has fallen" : holdName(e.player) + " has lost their hold", Color::hex(0xF0C66A));
                break;
            case Ev::Tide:
                say(e.arg ? "The tide is rising. The fen will slow every crossing." : "The tide is going out. The fords are opening.", Color::hex(0x9FD0CC));
                if (screen_ == Screen::Playing) audio_.play(Sfx::Tide, 0.5f);
                break;
            case Ev::Denied: break;
        }
    }
    world_->events.clear();
}

void Game::draw() {
    c_.begin(kNight);
    if (!world_) return;
    drawWorld();
    if (screen_ == Screen::Menu) drawMenu();
    else {
        drawHud();
        if (screen_ == Screen::Over) drawOver();
        else if (help_) drawHelp();
        else if (briefing_) drawBriefing();
    }
    if (sheet_ != Sheet::None) drawSheet();
    c_.flush();
}

// ------------------------------------------------------------ world drawing

void Game::drawWorld() {
    // Tile bounds of the visible diamond.
    const float below = h_ + kMaxLevel * kRise * 34 * zoom_;  // hills reach up into view
    Vec2 a = flatTile({0, 0}), b = flatTile({w_, 0}), c = flatTile({0, below}), d = flatTile({w_, below});
    int n = world_->size();
    int x0 = std::clamp(int(std::min({a.x, b.x, c.x, d.x})) - 1, 0, n - 1), x1 = std::clamp(int(std::max({a.x, b.x, c.x, d.x})) + 3, 0, n - 1);
    int y0 = std::clamp(int(std::min({a.y, b.y, c.y, d.y})) - 1, 0, n - 1), y1 = std::clamp(int(std::max({a.y, b.y, c.y, d.y})) + 3, 0, n - 1);
    drawGround(x0, y0, x1, y1);
    drawObjects(x0, y0, x1, y1);
    drawShots();
    drawFx();
    if (mission_ && screen_ == Screen::Playing) drawMarkers();
    drawGhost();
}

void Game::drawGround(int x0, int y0, int x1, int y1) {
    const int n = world_->size();
    const float flood = world_->flood();
    auto color = [&](int x, int y) {
        x = std::clamp(x, 0, n - 1);
        y = std::clamp(y, 0, n - 1);
        const Tile& t = world_->tile(x, y);
        Color c = tint_[size_t(y * n + x)];
        if (t.terrain == Terrain::Fen) c = mix(c, Color::hex(0x4F7F80), 0.18f + 0.62f * flood);
        if (t.terrain == Terrain::Water) c = c.lit(1 + 0.05f * std::sin(time_ * 1.3f + x * 0.9f + y * 0.6f));
        return c;
    };
    auto corner = [&](int x, int y) {
        Color a = color(x, y), b = color(x - 1, y), c = color(x, y - 1), d = color(x - 1, y - 1);
        return Color{(a.r + b.r + c.r + d.r) / 4, (a.g + b.g + c.g + d.g) / 4, (a.b + b.b + c.b + d.b) / 4, 1};
    };
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            P m = toScreen(x + 0.5f, y + 0.5f);
            if (m.x < -70 * zoom_ || m.x > w_ + 70 * zoom_ || m.y < -40 * zoom_ || m.y > h_ + 40 * zoom_) continue;
            float l0 = lightCorner(x, y), l1 = lightCorner(x + 1, y), l2 = lightCorner(x + 1, y + 1), l3 = lightCorner(x, y + 1);
            float lm = (l0 + l1 + l2 + l3) * 0.25f;  // even slopes keep the fog edge smooth
            if (l0 + l1 + l2 + l3 + lm <= 0) continue;
            P a = toScreen(float(x), float(y)), b = toScreen(x + 1.0f, float(y)), c = toScreen(x + 1.0f, y + 1.0f), d = toScreen(float(x), y + 1.0f);
            Color ca = mix(kNight, corner(x, y), l0), cb = mix(kNight, corner(x + 1, y), l1), cc = mix(kNight, corner(x + 1, y + 1), l2), cd = mix(kNight, corner(x, y + 1), l3);
            Color cm = mix(kNight, color(x, y), lm);
            const size_t k = size_t(y * (n + 1) + x);
            const float sa = shade_[k], sb = shade_[k + 1], sd = shade_[k + size_t(n) + 1], sc = shade_[k + size_t(n) + 2], sm = (sa + sb + sc + sd) / 4;
            c_.tri(a, b, m, ca.lit(sa), cb.lit(sb), cm.lit(sm));
            c_.tri(b, c, m, cb.lit(sb), cc.lit(sc), cm.lit(sm));
            c_.tri(c, d, m, cc.lit(sc), cd.lit(sd), cm.lit(sm));
            c_.tri(d, a, m, cd.lit(sd), ca.lit(sa), cm.lit(sm));

            const Tile& t = world_->tile(x, y);
            if (lm <= 0) continue;
            uint8_t v = t.variant;
            float s = zoom_;
            if (t.terrain == Terrain::Water || (t.terrain == Terrain::Fen && flood > 0.3f)) {
                if (v % 3 == 0) {  // ripples
                    float ph = std::fmod(time_ * 0.35f + v * 0.13f, 1.0f);
                    float w = (6 + ph * 8) * s;
                    P r{m.x + ((v % 30) - 15) * s, m.y + ((v % 11) - 5) * s};
                    Color rc = Color::hex(0xA9CFCB, 0.35f * std::sin(ph * 3.14f) * lm * (t.terrain == Terrain::Fen ? flood : 1));
                    c_.line({r.x - w, r.y}, {r.x + w, r.y - 0.6f * s}, 1.2f * s, rc);
                }
            } else if (t.res == Res::None && !t.occ && t.terrain != Terrain::Fen) {
                Color blade = tint_[size_t(y * n + x)].lit(0.74f * lm * sm);
                if (v % 3 == 0)
                    for (int i = 0; i < 3; i++) {
                        P g{m.x + ((v * (i + 2)) % 44 - 22) * s, m.y + ((v * (i + 5)) % 17 - 8) * s};
                        c_.line(g, {g.x + (i - 1) * 1.2f * s, g.y - 4.5f * s}, 1.1f * s, blade);
                    }
                else if (v % 29 == 1)
                    c_.ellipse({m.x + 6 * s, m.y}, 4 * s, 2.6f * s, Color::hex(0xB6AD97).lit(lm), Color::hex(0x7F7868).lit(lm), 8);
                else if (v % 23 == 2)
                    for (int i = 0; i < 3; i++) c_.ellipse({m.x + (i * 9 - 8) * s, m.y + (i % 2 * 5 - 3) * s}, 1.5f * s, 1.3f * s, Color::hex(i ? 0xE9DDB4 : 0xC56B4E).lit(lm), 6);
            }
        }

    // Plots lie flat beneath everything that walks.
    for (EntityId id : world_->active()) {
        const Entity* e = world_->get(id);
        if (!e || e->kind != Kind::Plot || !(reveal_ || (e->seen >> me_ & 1))) continue;
        P o = flatScreen(float(e->rect.x), float(e->rect.y), lift(e->pos));
        if (o.x < -120 * zoom_ || o.x > w_ + 120 * zoom_ || o.y < -90 * zoom_ || o.y > h_ + 20) continue;
        float l = reveal_ || world_->canSee(me_, *e) ? 1.0f : 0.55f;
        art::plotGround(c_, {o.x, o.y, zoom_}, e->progress, e->stock / 320.0f, e->rich, l);
    }

    // Selection marks and rally flags.
    for (EntityId id : sel_) {
        const Entity* e = world_->get(id);
        if (!e) continue;
        Color col = e->owner == me_ ? kPaper : art::team(e->owner).lit(1.3f);
        if (isBuilding(e->kind)) {
            const TileRect& r = e->rect;
            float g = 0.12f;
            const float z = lift(e->pos);
            P q[4] = {flatScreen(r.x - g, r.y - g, z), flatScreen(r.x + r.w + g, r.y - g, z), flatScreen(r.x + r.w + g, r.y + r.h + g, z), flatScreen(r.x - g, r.y + r.h + g, z)};
            for (int i = 0; i < 4; i++) c_.line(q[i], q[(i + 1) & 3], 2.2f, col);
            if (e->hasRally && e->owner == me_) {
                P f = toScreen(e->rally.x, e->rally.y), o = toScreen(e->pos.x, e->pos.y);
                c_.line(o, f, 1.4f, col.fade(0.45f));
                c_.ring(f, 9 * zoom_, 4.5f * zoom_, 1.6f, col, 18);
                c_.line(f, {f.x, f.y - 22 * zoom_}, 1.8f, col);
                c_.tri({f.x, f.y - 22 * zoom_}, {f.x + 11 * zoom_, f.y - 18 * zoom_}, {f.x, f.y - 14 * zoom_}, art::team(me_).lit(1.2f));
            }
        } else {
            Vec2 at = lerped(*e);
            float k = e->kind == Kind::Ram || e->kind == Kind::Firepot ? 24.0f : e->kind == Kind::Rider ? 17.0f : 10.5f;
            c_.ring(toScreen(at.x, at.y), k * zoom_, k * 0.48f * zoom_, 1.8f, col, 22);
        }
    }
}

void Game::drawHealth(const Entity& e, P top, float width) {
    float k = std::clamp(e.hp / world_->maxHp(e), 0.0f, 1.0f);
    Box b{top.x - width / 2, top.y, width, 4};
    c_.rect({b.x - 1, b.y - 1, b.w + 2, b.h + 2}, Color::hex(0x14110E, 0.8f));
    Color good = Color::hex(0x8FB65A), bad = Color::hex(0xD0523A);
    c_.rect({b.x, b.y, b.w * k, b.h}, mix(bad, good, std::clamp(k * 1.4f - 0.3f, 0.0f, 1.0f)));
}

void Game::drawObjects(int x0, int y0, int x1, int y1) {
    struct Item { float depth; int type; uint32_t id; };
    static std::vector<Item> items;
    items.clear();
    const int n = world_->size();
    const float flood = world_->flood();
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            const Tile& t = world_->tile(x, y);
            bool reed = t.terrain == Terrain::Fen && t.variant % 5 < 2 && !t.occ;
            if (t.res == Res::None && !reed) continue;
            if (lightAt(x, y) <= 0) continue;
            P s = toScreen(x + 0.5f, y + 0.5f);
            if (s.x < -40 * zoom_ || s.x > w_ + 40 * zoom_ || s.y < -10 || s.y > h_ + 60 * zoom_) continue;
            items.push_back({x + y + 1.0f, 0, uint32_t(y * n + x)});
        }
    for (EntityId id : world_->active()) {
        const Entity* e = world_->get(id);
        if (!e || e->kind == Kind::Plot) continue;
        if (!reveal_ && !(isBuilding(e->kind) ? (e->seen >> me_ & 1) : world_->canSee(me_, *e))) continue;
        Vec2 at = isBuilding(e->kind) ? e->pos : lerped(*e);
        P s = toScreen(at.x, at.y);
        float pad = 150 * zoom_;
        if (s.x < -pad || s.x > w_ + pad || s.y < -pad || s.y > h_ + pad) continue;
        items.push_back({at.x + at.y, 1, id});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.depth != b.depth ? a.depth < b.depth : a.id < b.id; });

    for (const Item& it : items) {
        if (it.type == 0) {
            int x = int(it.id) % n, y = int(it.id) / n;
            const Tile& t = world_->tile(x, y);
            float l = lightAt(x, y);
            P s = toScreen(x + 0.5f + ((t.variant >> 3 & 7) - 3.5f) * 0.05f, y + 0.5f + ((t.variant >> 5 & 7) - 3.5f) * 0.05f);
            float sway = std::sin(time_ * 0.9f + x * 0.4f + y * 0.3f);
            if (t.res == Res::Timber) art::tree(c_, s, zoom_, t.variant, t.amount / 110.0f, sway * 0.5f, l);
            else if (t.res != Res::None) art::deposit(c_, s, zoom_, t.res, t.variant, std::min(1.0f, t.amount / 400.0f + 0.2f), l);
            else art::reeds(c_, s, zoom_, t.variant, flood, sway, l);
            continue;
        }
        const Entity& e = *world_->get(it.id);
        Color tm = art::team(e.owner);
        bool chosen = std::find(sel_.begin(), sel_.end(), e.id) != sel_.end();
        float maxHp = world_->maxHp(e);
        if (isBuilding(e.kind)) {
            P o = flatScreen(float(e.rect.x), float(e.rect.y), lift(e.pos));
            float l = reveal_ || world_->canSee(me_, e) ? 1.0f : 0.55f;
            art::building(c_, {o.x, o.y, zoom_}, e.kind, eraOf(e.owner), tm, e.progress, time_ + float(e.id % 13), l);
            float hurt = e.hp / maxHp;
            if (e.done() && hurt < 0.6f)  // burning
                for (int i = 0; i < int((0.7f - hurt) * 9); i++) {
                    float a = i * 2.1f, fl = std::sin(time_ * 9 + i * 2) * 0.25f + 1;
                    P f = toScreen(e.pos.x + std::cos(a) * e.rect.w * 0.3f, e.pos.y + std::sin(a) * e.rect.w * 0.3f, 0.7f);
                    c_.tri({f.x - 5 * zoom_, f.y}, {f.x + 5 * zoom_, f.y}, {f.x, f.y - 17 * zoom_ * fl}, Color::hex(0xE8762C, 0.9f));
                    c_.tri({f.x - 2.6f * zoom_, f.y}, {f.x + 2.6f * zoom_, f.y}, {f.x, f.y - 9 * zoom_ * fl}, Color::hex(0xF7D060));
                }
            if (chosen || (e.done() && hurt < 0.99f && l >= 1) || !e.done()) {
                P top = toScreen(e.pos.x, e.pos.y, e.rect.w * 0.55f + 0.7f);
                float w = 22 + e.rect.w * 14 * zoom_;
                if (e.done() || chosen) drawHealth(e, top, w);
                if (!e.done()) {
                    c_.rect({top.x - w / 2 - 1, top.y + 6, w + 2, 5}, Color::hex(0x14110E, 0.8f));
                    c_.rect({top.x - w / 2, top.y + 7, w * e.progress, 3}, Color::hex(0xF0C66A));
                }
            }
            continue;
        }
        Vec2 at = lerped(e);
        UnitPose u;
        u.kind = e.kind;
        u.face = e.face;
        u.moving = (e.pos - e.prev).len() > 0.004f;
        u.walk = time_ * (e.kind == Kind::Rider ? 13.0f : 10.0f) * float(std::max(1, speed_)) + float(e.id % 7);
        u.swing = e.working ? 0.5f + 0.5f * std::sin(time_ * 7 + float(e.id % 9)) : e.swing;
        u.working = e.working;
        u.job = e.job;
        u.load = e.carry > 0 ? e.carryRes : Res::None;
        u.building = e.order == Order::Build;
        u.seed = e.id & 0xFFFF;
        P s = toScreen(at.x, at.y);
        bool wading = world_->tile(int(at.x), int(at.y)).terrain == Terrain::Fen && flood > 0.35f;
        art::unit(c_, {s.x, s.y + (wading ? 2.5f * zoom_ : 0)}, zoom_, u, tm);
        if (wading) {
            float r = (9 + 1.5f * std::sin(time_ * 4 + float(e.id % 5))) * zoom_;
            c_.ellipse({s.x, s.y + 2.5f * zoom_}, r, r * 0.42f, Color::hex(0x5E9392, 0.75f), Color::hex(0x8FBDB8, 0.25f), 12);
        }
        if (chosen || e.hp < maxHp * 0.99f) drawHealth(e, {s.x, s.y - (e.kind == Kind::Rider ? 42 : e.kind == Kind::Ram || e.kind == Kind::Firepot ? 40 : 31) * zoom_}, 24);
    }
}

void Game::drawShots() {
    for (const Projectile& s : world_->projectiles()) {
        if (!reveal_ && !world_->visible(me_, s.pos)) continue;
        float k = std::min(1.0f, (s.t + alpha_ * kDt) / s.duration);
        Vec2 at = s.from + (s.to - s.from) * k;
        float start = isBuilding(s.kind) ? 1.6f : 0.4f;
        const float z0 = lift(s.from), z1 = lift(s.to);  // flies straight, whatever the ground does
        bool pot = s.kind == Kind::Firepot;
        float z = z0 + (z1 - z0) * k + start * (1 - k) + 0.2f + std::sin(k * 3.14159f) * (pot ? 2.6f : 0.45f);
        P p = flatScreen(at.x, at.y, std::max(z, lift(at) + 0.1f)), g = toScreen(at.x, at.y);
        c_.ellipse(g, 3 * zoom_, 1.5f * zoom_, Color::hex(0x1A1612, 0.3f), 8);
        if (pot) {
            c_.ellipse(p, 4.6f * zoom_, 4.6f * zoom_, art::resColor(Res::Clay), art::resColor(Res::Clay).lit(0.6f), 10);
            for (int i = 1; i < 5; i++) {
                float kk = std::max(0.0f, k - i * 0.025f);
                Vec2 b = s.from + (s.to - s.from) * kk;
                P t = flatScreen(b.x, b.y, z0 + (z1 - z0) * kk + start * (1 - kk) + 0.2f + std::sin(kk * 3.14159f) * 2.6f);
                c_.ellipse(t, (4.5f - i * 0.7f) * zoom_, (4.5f - i * 0.7f) * zoom_, Color::hex(0xF2A33A, 0.7f - i * 0.13f), 8);
            }
        } else c_.ellipse(p, 2.2f * zoom_, 2.2f * zoom_, Color::hex(0xE8C49A), Color::hex(0x9A5A38), 8);
    }
}

void Game::drawFx() {
    for (const Fx& f : fx_) {
        float k = f.t / f.life;
        P p = toScreen(f.pos.x, f.pos.y);
        float s = zoom_;
        switch (f.type) {
            case 0:
                p.y -= (isBuilding(f.kind) ? 18 : 12) * s;
                for (int i = 0; i < 4; i++) {
                    float a = f.seed * 6 + i * 1.7f;
                    P d{std::cos(a), std::sin(a) * 0.7f};
                    c_.line(p + d * (3 + k * 6) * s, p + d * (5 + k * 10) * s, 1.5f * s, Color::hex(0xF6E3B0, 1 - k));
                }
                break;
            case 1: {
                float fade = k < 0.6f ? 1 : (1 - k) / 0.4f;
                Color t = art::team(f.player);
                c_.ellipse(p, (8 + 4 * std::min(1.0f, k * 6)) * s, 4 * s, Color::hex(0x4A1E16, 0.35f * fade), Color::hex(0x4A1E16, 0), 12);
                c_.line({p.x - 7 * s, p.y - 1 * s}, {p.x + 4 * s, p.y + 1 * s}, 5 * s, t.lit(0.6f).fade(fade));
                c_.ellipse({p.x + 7 * s, p.y + 1 * s}, 2.8f * s, 2.6f * s, Color::hex(0xB48A68, fade), 9);
                break;
            }
            case 2: {
                float size = float(def(f.kind).size);
                for (int i = 0; i < 12; i++) {
                    float a = i * 0.524f + f.seed, r = size * (0.15f + 0.5f * k) * (0.6f + (i * 7 % 5) * 0.12f);
                    P q = toScreen(f.pos.x + std::cos(a) * r, f.pos.y + std::sin(a) * r, 0.2f + k * 0.9f);
                    float w = (8 + 16 * k) * s;
                    c_.ellipse(q, w, w * 0.75f, Color::hex(0xB9A88A, 0.6f * (1 - k)), Color::hex(0xB9A88A, 0), 10);
                }
                break;
            }
            case 3:
                for (int i = 0; i < 3; i++) c_.ellipse({p.x + (i - 1) * (3 + 9 * k) * s, p.y - (12 + 9 * std::sin(k * 3)) * s + k * k * 14 * s}, 1.3f * s, 1.1f * s, Color::hex(0xDDB883, 1 - k), 5);
                break;
            case 4: {
                float w = (14 + 34 * std::sqrt(k)) * s;
                c_.ellipse(p, w, w * 0.5f, Color::hex(0xF7C04A, 0.75f * (1 - k)), Color::hex(0xD9481F, 0.1f * (1 - k)), 18);
                for (int i = 0; i < 6; i++) {
                    float a = i * 1.05f;
                    P q{p.x + std::cos(a) * w * 0.55f, p.y + std::sin(a) * w * 0.28f};
                    c_.tri({q.x - 4 * s, q.y}, {q.x + 4 * s, q.y}, {q.x, q.y - 18 * s * (1 - k)}, Color::hex(0xEE7A2A, 1 - k));
                }
                break;
            }
            case 5: {  // order marker
                float r = (13 - 9 * k) * s;
                c_.ring(p, r, r * 0.5f, 2, (f.player ? Color::hex(0xF08A5D) : Color::hex(0xF0E0B0)).fade(1 - k), 18);
                break;
            }
        }
    }
}

void Game::drawGhost() {
    if (screen_ != Screen::Playing) return;
    if (mode_ == Mode::Place && !overHud(mouse_)) {
        Vec2 t = toTile(mouse_);
        int sz = def(placing_).size;
        auto spot = [&](int x, int y) {
            const char* why = world_->canPlace(me_, placing_, x, y);
            Color col = why ? Color::hex(0xD0523A) : Color::hex(0xB9D67A);
            P a = toScreen(float(x), float(y)), b = toScreen(float(x + sz), float(y)), c = toScreen(float(x + sz), float(y + sz)), d = toScreen(float(x), float(y + sz));
            c_.quad(a, b, c, d, col.fade(0.35f));
            c_.line(a, b, 1.6f, col); c_.line(b, c, 1.6f, col); c_.line(c, d, 1.6f, col); c_.line(d, a, 1.6f, col);
            return why;
        };
        if (placing_ == Kind::Wall && wallDrag_) {
            auto line = World::wallTiles(wallFrom_, t);
            int ok = 0;
            for (auto [x, y] : line) ok += spot(x, y) == nullptr;
            Cost c = def(Kind::Wall).cost;
            c_.text(std::to_string(ok) + " lengths: " + std::to_string(ok * c[1]) + " timber, " + std::to_string(ok * c[2]) + " clay", mouse_.x + 16, mouse_.y - 22, Font::Body, kPaper);
            return;
        }
        int x = int(std::floor(t.x - sz * 0.5f + 0.5f)), y = int(std::floor(t.y - sz * 0.5f + 0.5f));
        const char* why = spot(x, y);
        P o = flatScreen(float(x), float(y), lift({x + sz * 0.5f, y + sz * 0.5f}));
        if (!why) art::building(c_, {o.x, o.y, zoom_}, placing_, eraOf(me_), art::team(me_), 1, time_, 1);
        else c_.text(why, mouse_.x + 16, mouse_.y - 22, Font::Body, kWarn);
        if (!why && placing_ == Kind::Plot) {
            bool rich = false;
            for (int ty = y - 1; ty <= y + sz; ty++)
                for (int tx = x - 1; tx <= x + sz; tx++) rich |= world_->inMap(tx, ty) && world_->tile(tx, ty).terrain == Terrain::Fen;
            if (rich) c_.text("Beside the fen: 35% richer", mouse_.x + 16, mouse_.y - 22, Font::Body, Color::hex(0x9FD0CC));
        }
    }
    if (dragging_) {
        Box b{std::min(dragFrom_.x, mouse_.x), std::min(dragFrom_.y, mouse_.y), std::abs(mouse_.x - dragFrom_.x), std::abs(mouse_.y - dragFrom_.y)};
        c_.rect(b, kPaper.fade(0.10f));
        c_.frame(b, 1.5f, kPaper.fade(0.9f));
    }
}

// ------------------------------------------------------------ selection and orders

void Game::say(const std::string& s, Color c, Vec2 at, bool has) {
    if (!notices_.empty() && notices_.back().text == s) { notices_.back().t = 0; return; }
    notices_.push_back({s, 0, c, at, has});
    if (notices_.size() > 5) notices_.erase(notices_.begin());
}

bool Game::order(Command c, bool quietOk) {
    c.player = me_;
    if (net_) {  // takes effect when the host's next turn arrives; refusals come back then
        net_->command(c);
        if (!quietOk) audio_.play(Sfx::Order, 0.6f);
        return true;
    }
    if (const char* why = world_->issue(c)) {
        say(why, kWarn);
        audio_.play(Sfx::Deny, 0.6f);
        return false;
    }
    if (!quietOk) audio_.play(Sfx::Order, 0.6f);
    return true;
}

bool Game::commandable() const {
    if (sel_.empty()) return false;
    const Entity* e = world_->get(sel_[0]);
    return e && e->owner == me_;
}
bool Game::hasUnits() const {
    const Entity* e = sel_.empty() ? nullptr : world_->get(sel_[0]);
    return e && e->owner == me_ && !isBuilding(e->kind);
}
std::vector<EntityId> Game::workersIn() const {
    std::vector<EntityId> out;
    for (EntityId id : sel_)
        if (const Entity* e = world_->get(id); e && e->owner == me_ && e->kind == Kind::Fenner) out.push_back(id);
    return out;
}

void Game::pruneSelection() {
    std::erase_if(sel_, [&](EntityId id) {
        const Entity* e = world_->get(id);
        return !e || (e->owner != me_ && !reveal_ && !world_->canSee(me_, *e) && !isBuilding(e->kind));
    });
    if (mode_ != Mode::Normal && (mode_ == Mode::Place ? workersIn().empty() : !hasUnits())) cancelMode();
}

void Game::select(std::vector<EntityId> ids, bool add) {
    if (add && commandable()) {
        for (EntityId id : ids) {
            auto it = std::find(sel_.begin(), sel_.end(), id);
            const Entity* e = world_->get(id);
            if (!e || e->owner != me_ || isBuilding(e->kind) != isBuilding(world_->get(sel_[0])->kind)) continue;
            if (it == sel_.end()) sel_.push_back(id);
            else if (ids.size() == 1) sel_.erase(it);
        }
    } else sel_ = std::move(ids);
    cancelMode();
    if (!sel_.empty()) audio_.play(Sfx::Click, 0.6f);
}

EntityId Game::pick(P p) const {
    EntityId best = 0;
    float bestD = 1e9f;
    for (EntityId id : world_->active()) {
        const Entity* e = world_->get(id);
        if (!e || isBuilding(e->kind) || !(reveal_ || world_->canSee(me_, *e))) continue;
        Vec2 at = lerped(*e);
        P s = toScreen(at.x, at.y);
        bool big = e->kind == Kind::Rider || e->kind == Kind::Ram || e->kind == Kind::Firepot;
        float dx = (p.x - s.x) / (big ? 19 : 10), dy = (p.y - (s.y - 12 * zoom_)) / (big ? 21 : 16);
        float d = (dx * dx + dy * dy) / (zoom_ * zoom_);
        if (d < 1.0f && d < bestD) { bestD = d; best = id; }
    }
    if (best) return best;
    // Buildings: the tile under the pointer, then a little lower to catch walls and roofs.
    for (float up : {0.0f, 14.0f, 28.0f, 44.0f}) {
        Vec2 t = toTile({p.x, p.y + up * zoom_});
        int x = int(std::floor(t.x)), y = int(std::floor(t.y));
        if (!world_->inMap(x, y)) continue;
        const Entity* b = world_->get(world_->tile(x, y).occ);
        if (!b || !(reveal_ || (b->seen >> me_ & 1))) continue;
        if (up > 0 && (b->kind == Kind::Plot || (up > 20 && def(b->kind).size < 3 && b->kind != Kind::Tower))) continue;
        return b->id;
    }
    return 0;
}

int Game::pickResource(P p) const {
    for (float up : {0.0f, 10.0f, 20.0f, 30.0f}) {
        Vec2 t = toTile({p.x, p.y + up * zoom_});
        int x = int(std::floor(t.x)), y = int(std::floor(t.y));
        if (!world_->inMap(x, y) || lightAt(x, y) <= 0) continue;
        const Tile& tl = world_->tile(x, y);
        if (tl.res != Res::None && (up < 15 || tl.res == Res::Timber)) return y * world_->size() + x;
    }
    return -1;
}

void Game::selectSameKind(EntityId id) {
    const Entity* e = world_->get(id);
    if (!e) return;
    std::vector<EntityId> out;
    for (EntityId o : world_->active()) {
        const Entity* x = world_->get(o);
        if (!x || x->owner != e->owner || x->kind != e->kind) continue;
        P s = toScreen(x->pos.x, x->pos.y);
        if (s.x >= 0 && s.x <= w_ && s.y >= kTop && s.y <= h_ - kBottom) out.push_back(o);
    }
    select(out, false);
}

void Game::nextIdle() {
    std::vector<EntityId> idle;
    for (EntityId id : world_->active())
        if (const Entity* e = world_->get(id); e && e->owner == me_ && e->kind == Kind::Fenner && e->order == Order::Idle) idle.push_back(id);
    if (idle.empty()) { say("Every Fenner is busy", kPaper); return; }
    EntityId id = idle[idleAt_++ % idle.size()];
    select({id}, false);
    centerOn(world_->get(id)->pos);
}

void Game::selectAll(Kind k, bool jump) {
    std::vector<EntityId> out;
    for (EntityId id : world_->active())
        if (const Entity* e = world_->get(id); e && e->owner == me_ && e->kind == k && e->done()) out.push_back(id);
    if (out.empty()) return;
    if (jump) centerOn(world_->get(out[0])->pos);
    select(k == Kind::Moothall ? std::vector<EntityId>{out[0]} : out, false);
}

// ------------------------------------------------------------ input

void Game::finishPlacement(P p, bool shift) {
    Vec2 t = toTile(p);
    Command c;
    c.units = workersIn();
    if (placing_ == Kind::Wall) {
        c.type = Cmd::WallLine;
        c.pos = wallFrom_;
        c.pos2 = t;
        wallDrag_ = false;
    } else {
        int sz = def(placing_).size;
        c.type = Cmd::Build;
        c.pos = {std::floor(t.x - sz * 0.5f + 0.5f) + 0.5f, std::floor(t.y - sz * 0.5f + 0.5f) + 0.5f};
        c.arg = int(placing_);
    }
    if (order(c) && !shift) cancelMode();
}

void Game::leftDown(P p, bool shift) {
    for (auto* set : {&misc_, &card_})
        for (size_t i = 0; i < set->size(); i++) {
            Button& b = (*set)[i];
            if (!b.box.has(p) || !b.run) continue;
            if (b.blocked) { say(b.blocked, kWarn); audio_.play(Sfx::Deny, 0.6f); return; }
            audio_.play(Sfx::Click, 0.6f);
            auto run = b.run;  // the list may be rebuilt while running
            run();
            return;
        }
    if (screen_ != Screen::Playing || help_ || briefing_ || sheet_ != Sheet::None) return;
    if (overMini(p)) {
        if (mode_ == Mode::AttackMove) {
            order({Cmd::AttackMove, me_, sel_, miniTile(p), {}, 0, 0});
            cancelMode();
            return;
        }
        miniHeld_ = true;
        centerOn(miniTile(p));
        return;
    }
    if (overHud(p)) return;
    if (mode_ == Mode::Place) {
        if (placing_ == Kind::Wall) { wallDrag_ = true; wallFrom_ = toTile(p); }
        else finishPlacement(p, shift);
        return;
    }
    if (mode_ == Mode::AttackMove) {
        Vec2 t = toTile(p);
        EntityId id = pick(p);
        const Entity* e = world_->get(id);
        if (e && e->owner != me_) order({Cmd::Attack, me_, sel_, {}, {}, id, 0});
        else order({Cmd::AttackMove, me_, sel_, t, {}, 0, 0});
        fx_.push_back({5, {}, t, 0, 0.5f, Kind::Fenner, 1, 0});
        if (!shift) cancelMode();
        return;
    }
    leftHeld_ = true;
    dragFrom_ = p;
}

void Game::leftUp(P p, bool shift) {
    miniHeld_ = false;
    if (wallDrag_) { finishPlacement(p, shift); return; }
    if (!leftHeld_) return;
    leftHeld_ = false;
    if (dragging_) {
        dragging_ = false;
        Box b{std::min(dragFrom_.x, p.x), std::min(dragFrom_.y, p.y), std::abs(p.x - dragFrom_.x), std::abs(p.y - dragFrom_.y)};
        std::vector<EntityId> units, soldiers;
        for (EntityId id : world_->active()) {
            const Entity* e = world_->get(id);
            if (!e || e->owner != me_ || isBuilding(e->kind)) continue;
            Vec2 at = lerped(*e);
            P s = toScreen(at.x, at.y);
            s.y -= 10 * zoom_;
            if (!b.has(s)) continue;
            units.push_back(id);
            if (e->kind != Kind::Fenner) soldiers.push_back(id);
        }
        // A box over a mixed crowd means the soldiers.
        if (!units.empty() || !shift) select(soldiers.empty() ? units : soldiers, shift);
        return;
    }
    EntityId id = pick(p);
    if (id && id == lastClicked_ && time_ - lastClickAt_ < 0.35f) { selectSameKind(id); lastClicked_ = 0; return; }
    lastClicked_ = id;
    lastClickAt_ = time_;
    if (id) select({id}, shift);
    else if (!shift) sel_.clear();
}

void Game::rightClick(P p) {
    if (mode_ != Mode::Normal) { cancelMode(); return; }
    if (screen_ != Screen::Playing || help_ || briefing_ || sheet_ != Sheet::None || !commandable()) return;
    bool mini = overMini(p);
    if (overHud(p) && !mini) return;
    Vec2 t = mini ? miniTile(p) : toTile(p);
    if (!world_->inMap(int(std::floor(t.x)), int(std::floor(t.y)))) return;
    auto mark = [&](bool hostile) { fx_.push_back({5, {}, t, 0, 0.5f, Kind::Fenner, hostile, 0}); };

    if (!hasUnits()) {
        int res = mini ? -1 : pickResource(p);
        if (res >= 0) t = {res % world_->size() + 0.5f, res / world_->size() + 0.5f};
        order({Cmd::Rally, me_, sel_, t, {}, 0, 0});
        mark(false);
        return;
    }
    auto workers = workersIn();
    if (!mini) {
        EntityId id = pick(p);
        const Entity* e = world_->get(id);
        if (e && e->owner != me_) { order({Cmd::Attack, me_, sel_, {}, {}, id, 0}); mark(true); return; }
        if (e && !workers.empty() && isBuilding(e->kind)) {
            if (!e->done() || e->hp < world_->maxHp(*e) - 1) { order({Cmd::Assist, me_, workers, {}, {}, id, 0}); mark(false); return; }
            if (e->kind == Kind::Plot) { order({Cmd::Gather, me_, workers, {}, {}, id, 0}); mark(false); return; }
        }
        int res = e ? -1 : pickResource(p);
        if (res >= 0 && !workers.empty()) {
            order({Cmd::Gather, me_, workers, {}, {}, 0, res});
            mark(false);
            return;
        }
    }
    order({Cmd::Move, me_, sel_, t, {}, 0, 0});
    mark(false);
}

void Game::keyDown(SDL_Keycode k, SDL_Keymod mod) {
    if (focus_ != Field::None) { typeKey(k, mod); return; }
    if (k == SDLK_UP) up_ = true;
    if (k == SDLK_DOWN) down_ = true;
    if (k == SDLK_LEFT) left_ = true;
    if (k == SDLK_RIGHT) right_ = true;
    if (sheet_ != Sheet::None) {
        if (k == SDLK_ESCAPE) sheet_ = Sheet::None;
        return;
    }
    const bool chord = mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL);
    if (k == SDLK_F5 || (chord && k == SDLK_S)) {
        if (screen_ != Screen::Playing) return;
        if (net_ || me_) { say("Online matches cannot be saved", kWarn); return; }
        bool ok = save("quick");
        say(ok ? "Quick save written" : "Could not save the match", ok ? kPaper : kWarn);
        audio_.play(ok ? Sfx::Order : Sfx::Deny, 0.6f);
        return;
    }
    if (k == SDLK_F8 || (chord && k == SDLK_L)) {
        if (net_) { if (screen_ == Screen::Playing) say("Leave the online match before loading", kWarn); return; }
        // Loading throws away the match in progress, so ask for the key twice.
        if (screen_ == Screen::Playing && time_ - quickLoadAt_ > 4) {
            quickLoadAt_ = time_;
            say("Press again to go back to your quick save", kPaper);
        } else load("quick");
        return;
    }
    if (mod & SDL_KMOD_GUI) return;  // leave system shortcuts alone

    if (briefing_ && (k == SDLK_ESCAPE || k == SDLK_SPACE)) { briefing_ = false; return; }
    if (k == SDLK_F1 || (help_ && k == SDLK_ESCAPE)) { if (screen_ == Screen::Playing) help_ = !help_; return; }
    if (k == SDLK_F10) { audio_.music = !audio_.music; return; }
    if (k == SDLK_F9) { audio_.sound = !audio_.sound; return; }
    if (screen_ != Screen::Playing || help_ || briefing_) {
        for (auto& b : misc_)
            if (b.key && b.run && SDL_tolower(b.key) == int(k)) { auto run = b.run; run(); return; }
        return;
    }
    if (k == SDLK_ESCAPE) {
        if (mode_ != Mode::Normal) cancelMode();
        else if (paused_) paused_ = false;
        else if (!sel_.empty()) sel_.clear();
        else paused_ = true;
        return;
    }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && net_) { focus_ = Field::Chat; chat_.clear(); return; }
    if (net_ && (k == SDLK_EQUALS || k == SDLK_KP_PLUS || k == SDLK_MINUS || k == SDLK_KP_MINUS)) { say("Online matches run at normal speed", kPaper); return; }
    if (k == SDLK_P || k == SDLK_PAUSE) { paused_ = !paused_; return; }
    if (k == SDLK_EQUALS || k == SDLK_KP_PLUS) { speed_ = std::min(4, speed_ * 2); say("Speed x" + std::to_string(speed_), kPaper); return; }
    if (k == SDLK_MINUS || k == SDLK_KP_MINUS) { speed_ = std::max(1, speed_ / 2); say("Speed x" + std::to_string(speed_), kPaper); return; }
    if (k == SDLK_PERIOD) { nextIdle(); return; }
    if (k == SDLK_H) { selectAll(Kind::Moothall, true); return; }
    if (k == SDLK_COMMA) {
        std::vector<EntityId> army;
        for (EntityId id : world_->active())
            if (const Entity* e = world_->get(id); e && e->owner == me_ && !isBuilding(e->kind) && e->kind != Kind::Fenner) army.push_back(id);
        select(army, false);
        return;
    }
    if (k == SDLK_SPACE) { if (hasAlert_) centerOn(lastAlert_); return; }
    if (k == SDLK_TAB) { guide_ = !guide_; return; }
    if (k == SDLK_DELETE || k == SDLK_BACKSPACE) {
        if (commandable()) { order({Cmd::Destroy, me_, {sel_[0]}, {}, {}, 0, 0}); }
        return;
    }
    if (k >= SDLK_0 && k <= SDLK_9) {
        auto g = size_t(k - SDLK_0);
        if (mod & SDL_KMOD_CTRL) { groups_[g] = commandable() ? sel_ : std::vector<EntityId>{}; if (commandable()) say("Group " + std::to_string(g) + " set", kPaper); return; }
        std::erase_if(groups_[g], [&](EntityId id) { return !world_->get(id); });
        if (groups_[g].empty()) return;
        select(groups_[g], false);
        if (lastGroup_ == int(g) && time_ - lastGroupAt_ < 0.4f) centerOn(world_->get(groups_[g][0])->pos);
        lastGroup_ = int(g);
        lastGroupAt_ = time_;
        return;
    }
    buildCard();
    for (Button& b : card_) {
        if (!b.key || !b.run || SDL_tolower(b.key) != int(k)) continue;
        if (b.blocked) { say(b.blocked, kWarn); audio_.play(Sfx::Deny, 0.6f); return; }
        audio_.play(Sfx::Click, 0.5f);
        auto run = b.run;
        run();
        return;
    }
}

void Game::event(const SDL_Event& e) {
    bool shift = SDL_GetModState() & SDL_KMOD_SHIFT;
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            mouse_ = {e.motion.x, e.motion.y};
            mouseIn_ = true;
            if (panning_) {
                Vec2 a = flatTile(panFrom_), b = flatTile(mouse_);
                cam_ = cam_ + (a - b);
                clampCam();
                panFrom_ = mouse_;
            }
            if (miniHeld_) centerOn(miniTile(mouse_));
            if (leftHeld_ && !dragging_ && std::abs(mouse_.x - dragFrom_.x) + std::abs(mouse_.y - dragFrom_.y) > 7) dragging_ = true;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouse_ = {e.button.x, e.button.y};
            if (e.button.button == SDL_BUTTON_LEFT) leftDown(mouse_, shift);
            else if (e.button.button == SDL_BUTTON_RIGHT) rightClick(mouse_);
            else if (e.button.button == SDL_BUTTON_MIDDLE) { panning_ = true; panFrom_ = mouse_; }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            mouse_ = {e.button.x, e.button.y};
            if (e.button.button == SDL_BUTTON_LEFT) leftUp(mouse_, shift);
            else if (e.button.button == SDL_BUTTON_MIDDLE) panning_ = false;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (screen_ == Screen::Playing && !overHud(mouse_)) {
                Vec2 before = flatTile(mouse_);
                zoom_ = std::clamp(zoom_ * std::pow(1.1f, e.wheel.y), 0.6f, 2.6f);
                Vec2 after = flatTile(mouse_);
                cam_ = cam_ + (before - after);
                clampCam();
            }
            break;
        case SDL_EVENT_TEXT_INPUT: typeText(e.text.text); break;
        case SDL_EVENT_KEY_DOWN: if (!e.key.repeat || focus_ != Field::None) keyDown(e.key.key, e.key.mod); break;
        case SDL_EVENT_KEY_UP:
            if (e.key.key == SDLK_UP) up_ = false;
            if (e.key.key == SDLK_DOWN) down_ = false;
            if (e.key.key == SDLK_LEFT) left_ = false;
            if (e.key.key == SDLK_RIGHT) right_ = false;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: focused_ = up_ = down_ = left_ = right_ = panning_ = false; break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: focused_ = true; break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: mouseIn_ = false; break;
        default: break;
    }
}

}  // namespace fen
