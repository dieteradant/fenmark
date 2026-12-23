// Everything drawn over the world: bars, minimap, command card, menus.
#include <cstdio>
#include <ctime>

#include "game.h"

namespace fen {

static const Color kPaper = Color::hex(0xEFE3C6), kDim = Color::hex(0xB3A586), kGold = Color::hex(0xF0C66A);
static const Color kPeat = Color::hex(0x2A221C), kPeat2 = Color::hex(0x1D1815), kEdge = Color::hex(0x8A6B3E);
static const Color kWarn = Color::hex(0xF08A5D), kTide = Color::hex(0x7FB9B6);

void Game::panel(Box b) {
    c_.rectV(b, kPeat, kPeat2);
    c_.frame(b, 1.5f, kEdge);
    c_.frame({b.x + 3, b.y + 3, b.w - 6, b.h - 6}, 1, kEdge.fade(0.35f));
}

void Game::costLine(const Cost& cost, float x, float y, bool check) {
    for (int r = 0; r < kResCount; r++) {
        if (!cost[size_t(r)]) continue;
        bool ok = !check || world_->player(me_).res[size_t(r)] >= cost[size_t(r)];
        art::resIcon(c_, {x + 8, y + 9}, 0.85f, Res(r));
        x += 19 + c_.text(std::to_string(cost[size_t(r)]), x + 18, y, Font::Body, ok ? kPaper : kWarn) + 10;
    }
}

void Game::drawHud() {
    misc_.clear();
    drawTopBar();
    c_.rectV({0, h_ - kBottom, w_, kBottom}, kPeat, kPeat2);
    c_.rect({0, h_ - kBottom, w_, 2}, kEdge);
    drawMinimap();
    drawSelection();
    buildCard();
    drawCard();
    drawNotices();
    if (guide_ && screen_ == Screen::Playing) mission_ ? drawGoals() : drawGuide();
    if (!names_.empty() && screen_ == Screen::Playing) drawPeople();
    drawTooltip();
    if (paused_ && screen_ == Screen::Playing) {
        c_.rect({0, kTop, w_, h_ - kTop - kBottom}, Color::hex(0x14110E, 0.45f));
        const bool canSave = saveable();
        float y = kTop + (h_ - kTop - kBottom) * 0.5f - (mission_ ? 184.0f : 140.0f);
        c_.text(net_ ? "Match menu" : "Paused", w_ / 2, y, Font::Title, kPaper, Align::Center);
        y += 84;
        auto row = [&](const char* label, bool on, std::function<void()> f, char key = 0) {
            Box b{w_ / 2 - 105, y, 210, 38};
            menuButton(b, label, on, key);
            misc_.push_back({b, 0, "", "", {}, nullptr, false, 0, 0, std::move(f)});
            y += 44;
        };
        row(net_ ? "Back to the match" : "Resume", true, [this] { paused_ = false; }, net_ ? 0 : 'P');
        if (canSave) {
            row("Save match", false, [this] { openSheet(Sheet::Save); });
            row("Load match", false, [this] { openSheet(Sheet::Load); });
        }
        if (mission_) {
            row("Read the briefing", false, [this] { paused_ = false; briefing_ = true; });
            row("Start chapter again", false, [this] { autosave(); startChapter(mission_->index(), mission_->skill()); });
        }
        y += 10;
        row("Leave match", false, [this] { autosave(); toMenu(); });
        if (net_) c_.text(net_->hosting() ? "The match goes on meanwhile. You are hosting, so leaving ends it for everyone." : "The match goes on meanwhile. If you leave, a computer takes over.", w_ / 2, y + 4, Font::Small, kDim, Align::Center);
        if (canSave) c_.text("Leaving keeps this match in the autosave.", w_ / 2, y + 2, Font::Small, kDim, Align::Center);
    }
}

void Game::drawTopBar() {
    const Player& p = world_->player(me_);
    c_.rectV({0, 0, w_, kTop}, kPeat, kPeat2);
    c_.rect({0, kTop - 2, w_, 2}, kEdge);
    std::array<int, kResCount> on{};
    int idle = 0;
    for (EntityId id : world_->active()) {
        const Entity* e = world_->get(id);
        if (!e || e->owner != me_ || e->kind != Kind::Fenner) continue;
        if (e->job != Res::None) on[size_t(e->job)]++;
        if (e->order == Order::Idle) idle++;
    }
    float x = 14;
    for (int r = 0; r < kResCount; r++) {
        art::resIcon(c_, {x + 9, kTop / 2 - 1}, 1.15f, Res(r));
        c_.text(std::to_string(p.res[size_t(r)]), x + 24, 5, Font::Number, kPaper);
        c_.text(std::to_string(on[size_t(r)]) + " at work", x + 24, 21, Font::Small, kDim);
        x += 88;
    }
    const bool homeless = mission_ && !p.popCap;  // a chapter without a hold of our own
    bool full = !homeless && p.pop >= p.popCap;
    c_.text(homeless ? std::to_string(p.pop) : std::to_string(p.pop) + " / " + std::to_string(p.popCap), x + 6, 5, Font::Number, full ? kWarn : kPaper);
    c_.text(full ? "Build cottages" : "People", x + 6, 21, Font::Small, full ? kWarn : kDim);
    x += 96;
    Box ib{x, 6, 78, 27};
    c_.rect(ib, idle ? Color::hex(0x6B4A24) : Color::hex(0x231C17));
    c_.frame(ib, 1, idle ? kGold : kEdge.fade(0.5f));
    c_.text("Idle: " + std::to_string(idle), ib.x + ib.w / 2, 11, Font::Body, idle ? kPaper : kDim, Align::Center);
    misc_.push_back({ib, 0, "Idle Fenners", "Select the next idle Fenner (.)", {}, nullptr, false, 0, 0, [this] { nextIdle(); }});

    // Tide gauge: the pole fills as the fen floods.
    float f = world_->flood(), sec = world_->secondsToTurn();
    float tx = std::max(x + 100, w_ * 0.5f + 60);
    Box g{tx, 8, 120, 10};
    c_.rect(g, Color::hex(0x5A5233));
    c_.rect({g.x, g.y, g.w * std::max(0.03f, f), g.h}, kTide);
    for (int i = 1; i < 6; i++) c_.rect({g.x + g.w * i / 6, g.y + 5, 1, 5}, kPeat2);
    c_.frame(g, 1, kEdge);
    char buf[64];
    if (f > 0 && f < 1) std::snprintf(buf, sizeof buf, sec > 0 ? "Tide rising" : "Tide falling");
    else std::snprintf(buf, sizeof buf, f >= 1 ? "Fen flooded, ebbs in %d:%02d" : "Fen dry, floods in %d:%02d", int(sec) / 60, int(sec) % 60);
    c_.text(buf, g.x, 20, Font::Small, f > 0 ? kTide : kDim);

    float right = w_ - 12;
    Box mb{right - 62, 6, 62, 27};
    c_.rect(mb, Color::hex(0x231C17));
    c_.frame(mb, 1, kEdge);
    c_.text("Menu", mb.x + mb.w / 2, 11, Font::Body, kPaper, Align::Center);
    misc_.push_back({mb, 0, "Menu", net_ ? "Leave the match (P)" : "Pause, or leave the match (P)", {}, nullptr, false, 0, 0, [this] { paused_ = !paused_; }});
    Box hb{right - 130, 6, 62, 27};
    c_.rect(hb, Color::hex(0x231C17));
    c_.frame(hb, 1, kEdge);
    c_.text("Help", hb.x + hb.w / 2, 11, Font::Body, kPaper, Align::Center);
    misc_.push_back({hb, 0, "Help", "Controls and what beats what (F1)", {}, nullptr, false, 0, 0, [this] { help_ = true; }});
    int t = int(world_->now() / kTicksPerSecond);
    std::snprintf(buf, sizeof buf, "%d:%02d%s", t / 60, t % 60, speed_ > 1 ? (speed_ == 2 ? "  x2" : "  x4") : "");
    c_.text(eraName(p.era()), right - 142, 4, Font::Head, kGold, Align::Right);
    c_.text(buf, right - 142, 22, Font::Small, kDim, Align::Right);
}

// ------------------------------------------------------------ minimap

static constexpr float kMiniW = 300, kMiniH = 150;
P Game::miniPoint(Vec2 t) const {
    float n = float(world_->size());
    return {10 + kMiniW / 2 + (t.x - t.y) / n * kMiniW / 2, h_ - kBottom + 14 + (t.x + t.y) / n * kMiniH / 2};
}
Vec2 Game::miniTile(P p) const {
    float n = float(world_->size());
    float a = (p.x - 10 - kMiniW / 2) / (kMiniW / 2) * n, b = (p.y - (h_ - kBottom + 14)) / (kMiniH / 2) * n;
    return {std::clamp((a + b) / 2, 0.5f, n - 0.5f), std::clamp((b - a) / 2, 0.5f, n - 0.5f)};
}
bool Game::overMini(P p) const {
    if (screen_ != Screen::Playing) return false;
    float dx = std::abs(p.x - 10 - kMiniW / 2) / (kMiniW / 2), dy = std::abs(p.y - (h_ - kBottom + 14 + kMiniH / 2)) / (kMiniH / 2);
    return dx + dy <= 1.0f;
}

void Game::drawMinimap() {
    int n = world_->size();
    float flood = world_->flood(), nf = float(n);
    P c[4] = {miniPoint({0, 0}), miniPoint({nf, 0}), miniPoint({nf, nf}), miniPoint({0, nf})};
    c_.quad(c[0], c[1], c[2], c[3], Color::hex(0x100E0D));
    const int step = 2;
    for (int y = 0; y < n; y += step)
        for (int x = 0; x < n; x += step) {
            float l = lightAt(x, y);
            if (l <= 0) continue;
            const Tile& t = world_->tile(x, y);
            Color col = t.res == Res::Timber ? Color::hex(0x55683A) : t.res != Res::None ? art::resColor(t.res).lit(1.15f) : tint_[size_t(y * n + x)];
            if (t.terrain == Terrain::Fen) col = mix(col, Color::hex(0x4F7F80), 0.2f + 0.6f * flood);
            const float hill = shade_[size_t((y + 1) * (n + 1) + x + 1)];
            float X = float(x), Y = float(y), S = float(step);
            c_.quad(miniPoint({X, Y}), miniPoint({X + S, Y}), miniPoint({X + S, Y + S}), miniPoint({X, Y + S}), col.lit((0.35f + 0.65f * l) * hill));
        }
    for (EntityId id : world_->active()) {
        const Entity* e = world_->get(id);
        if (!e || !(reveal_ || (isBuilding(e->kind) ? (e->seen >> me_ & 1) : world_->canSee(me_, *e)))) continue;
        P p = miniPoint(e->pos);
        float r = isBuilding(e->kind) ? 1.2f + def(e->kind).size * 0.7f : 1.6f;
        c_.rect({p.x - r - 0.7f, p.y - r - 0.7f, 2 * r + 1.4f, 2 * r + 1.4f}, Color::hex(0x100E0D, 0.7f));
        c_.rect({p.x - r, p.y - r, 2 * r, 2 * r}, art::team(e->owner).lit(1.25f));
    }
    for (const Notice& nt : notices_)
        if (nt.hasPos && nt.t < 5) {
            float k = std::fmod(nt.t, 1.0f);
            c_.ring(miniPoint(nt.pos), 4 + 14 * k, 2 + 7 * k, 1.6f, kWarn.fade(1 - k), 16);
        }
    if (mission_ && screen_ == Screen::Playing)
        for (const Marker& m : mission_->markers()) {
            const float r = 3 + m.radius;
            c_.ring(miniPoint(m.pos), r, r * 0.6f, 3.4f, Color::hex(0x100E0D, 0.8f), 18);
            c_.ring(miniPoint(m.pos), r, r * 0.6f, 1.8f, kGold, 18);
        }
    for (int i = 0; i < 4; i++) c_.line(c[i], c[(i + 1) & 3], 2, kEdge);
    // Camera frame, clipped to the bar by clamping the corners to the map.
    Box a = worldArea();
    P q[4] = {{a.x, a.y}, {a.x + a.w, a.y}, {a.x + a.w, a.y + a.h}, {a.x, a.y + a.h}};
    c_.clip({0, h_ - kBottom, kMiniW + 20, kBottom});
    for (int i = 0; i < 4; i++) c_.line(miniPoint(flatTile(q[i])), miniPoint(flatTile(q[(i + 1) & 3])), 1.3f, kPaper);
    c_.unclip();
}

// ------------------------------------------------------------ selection

void Game::drawSelection() {
    const float x = kMiniW + 34, y = h_ - kBottom + 14, cardX = w_ - 5 * 58 - 20;
    const float width = cardX - x - 18;
    if (sel_.empty()) {
        c_.text("Nothing selected", x, y + 6, Font::Head, kDim);
        c_.paragraph("Drag a box round your people, or click one. Right-click to send them somewhere: trees, clay, iron, bilberries, a building site or an enemy.", x, y + 34, std::min(width, 420.0f), Font::Body, kDim);
        return;
    }
    if (sel_.size() > 1) {
        // One tile per unit; click to pick it out.
        int per = std::max(1, int(width / 40));
        int rows = 3;
        for (size_t i = 0; i < sel_.size() && int(i) < per * rows; i++) {
            const Entity* e = world_->get(sel_[i]);
            if (!e) continue;
            Box b{x + float(int(i) % per) * 40, y + 22 + float(int(i) / per) * 44, 36, 36};
            c_.rect(b, Color::hex(0x3A2F26));
            art::kindIcon(c_, {b.x + 2, b.y + 2, 32, 32}, e->kind, eraOf(e->owner), art::team(e->owner));
            c_.frame(b, 1, kEdge.fade(0.7f));
            c_.rect({b.x, b.y + 37, 36 * std::clamp(e->hp / world_->maxHp(*e), 0.0f, 1.0f), 3}, Color::hex(0x8FB65A));
            EntityId id = e->id;
            misc_.push_back({b, 0, def(e->kind).name, "Click to select only this one", {}, nullptr, false, 0, 0, [this, id] { select({id}, false); }});
        }
        c_.text(std::to_string(sel_.size()) + " selected", x, y - 4, Font::Head, kPaper);
        return;
    }
    const Entity& e = *world_->get(sel_[0]);
    const Def& d = def(e.kind);
    Box ic{x, y + 4, 84, 84};
    c_.rect(ic, Color::hex(0x4A4632));
    art::kindIcon(c_, {ic.x + 5, ic.y + 5, 74, 74}, e.kind, eraOf(e.owner), art::team(e.owner));
    c_.frame(ic, 1.5f, kEdge);
    float hp = std::clamp(e.hp / world_->maxHp(e), 0.0f, 1.0f);
    c_.rect({ic.x, ic.y + 90, ic.w, 6}, Color::hex(0x100E0D));
    c_.rect({ic.x, ic.y + 90, ic.w * hp, 6}, mix(Color::hex(0xD0523A), Color::hex(0x8FB65A), hp));
    c_.text(std::to_string(int(std::ceil(e.hp))) + " / " + std::to_string(int(world_->maxHp(e))), ic.x + ic.w / 2, ic.y + 100, Font::Small, kPaper, Align::Center);

    float tx = x + 100;
    float nameW = c_.text(d.name, tx, y, Font::Head, kPaper);
    c_.text(holdName(e.owner), tx + nameW + 10, y + 5, Font::Small, art::team(e.owner).lit(1.35f));
    c_.text(d.blurb, tx, y + 24, Font::Small, kDim);
    float ly = y + 44;
    char buf[96];
    if (d.attack > 0) {
        float r = world_->rangeOf(e);
        if (r > 0) std::snprintf(buf, sizeof buf, "Attack %d   Range %.0f   Armor %d / %d", int(world_->attackOf(e)), double(r), int(world_->armorOf(e, false)), int(world_->armorOf(e, true)));
        else std::snprintf(buf, sizeof buf, "Attack %d   Armor %d / %d", int(world_->attackOf(e)), int(world_->armorOf(e, false)), int(world_->armorOf(e, true)));
        c_.text(buf, tx, ly, Font::Body, kPaper);
        ly += 19;
    }
    if (e.kind == Kind::Fenner && e.carry > 0) {
        art::resIcon(c_, {tx + 8, ly + 9}, 0.9f, e.carryRes);
        std::snprintf(buf, sizeof buf, "Carrying %d", e.carry);
        c_.text(buf, tx + 22, ly, Font::Body, kPaper);
    }
    if (!isBuilding(e.kind)) return;
    if (!e.done()) {
        std::snprintf(buf, sizeof buf, "Building, %d%% done", int(e.progress * 100));
        c_.text(buf, tx, ly, Font::Body, kGold);
        return;
    }
    if (e.kind == Kind::Plot) {
        std::snprintf(buf, sizeof buf, "%d food left%s%s", int(e.stock), e.rich ? ", rich soil" : "", e.farmer ? "" : ", needs a Fenner");
        c_.text(buf, tx, ly, Font::Body, e.farmer ? kPaper : kWarn);
        return;
    }
    if (e.owner != me_ || e.queue.empty()) return;
    for (size_t i = 0; i < e.queue.size(); i++) {
        const QueueItem& q = e.queue[i];
        float s = i == 0 ? 42.0f : 32.0f;
        Box b{tx + (i ? 50 + float(i - 1) * 37 : 0), h_ - 66 + (42 - s), s, s};
        if (b.x + b.w > cardX - 8) break;
        c_.rect(b, Color::hex(0x3A2F26));
        if (q.tech) art::techIcon(c_, {b.x + s / 2, b.y + s / 2}, s / 34, Tech(q.id));
        else art::kindIcon(c_, {b.x + 2, b.y + 2, s - 4, s - 4}, Kind(q.id), eraOf(me_), art::team(me_));
        c_.frame(b, 1, kEdge);
        EntityId id = e.id;
        int at = int(i);
        misc_.push_back({b, 0, q.tech ? techDef(Tech(q.id)).name : def(Kind(q.id)).name, "Click to cancel and get the cost back", {}, nullptr, false, 0, 0,
                         [this, id, at] { order({Cmd::CancelQueue, me_, {id}, {}, {}, 0, at}); }});
    }
    const QueueItem& q = e.queue[0];
    float need = q.tech ? techDef(Tech(q.id)).time : def(Kind(q.id)).time;
    bool stuck = q.t >= need && !q.tech;
    c_.rect({tx, h_ - 18, 150, 6}, Color::hex(0x100E0D));
    c_.rect({tx, h_ - 18, 150 * std::min(1.0f, q.t / need), 6}, stuck ? kWarn : kGold);
    if (stuck) c_.text("No room. Build cottages", tx + 158, h_ - 23, Font::Small, kWarn);
}

// ------------------------------------------------------------ command card

void Game::buildCard() {
    card_.clear();
    if (!commandable() || screen_ != Screen::Playing) return;
    static const char keys[16] = "QWERTASDFGZXCVB";
    auto put = [&](int slot, Button b) {
        b.key = keys[slot];
        b.box = {w_ - 5 * 58 - 14 + float(slot % 5) * 57, h_ - kBottom + 11 + float(slot / 5) * 54, 52, 50};
        card_.push_back(std::move(b));
    };
    const Entity& first = *world_->get(sel_[0]);
    const Player& p = world_->player(me_);

    if (!isBuilding(first.kind)) {
        auto workers = workersIn();
        if (workers.size() == sel_.size()) {
            static const Kind list[12] = {Kind::Cottage, Kind::Storehouse, Kind::Plot, Kind::MusterYard, Kind::SlingGreen, Kind::Stable,
                                          Kind::Workshop, Kind::Smithy, Kind::Tower, Kind::Moothall, Kind::Wall, Kind::Gate};
            for (int i = 0; i < 12; i++) {
                Kind k = list[i];
                Button b;
                b.icon = 1;
                b.arg = int(k);
                b.title = def(k).name;
                b.detail = def(k).blurb;
                b.cost = def(k).cost;
                b.active = mode_ == Mode::Place && placing_ == k;
                if (def(k).era > p.era()) b.blocked = "Needs the Oak Era";
                else if (!world_->canAfford(me_, b.cost)) b.blocked = "Not enough resources";
                b.run = [this, k] { mode_ = Mode::Place; placing_ = k; wallDrag_ = false; };
                put(i, b);
            }
        } else {
            Button b;
            b.icon = 4;
            b.arg = 0;
            b.title = "Attack-move";
            b.detail = "March to a point and fight anything met on the way. Then click the ground.";
            b.active = mode_ == Mode::AttackMove;
            b.run = [this] { mode_ = Mode::AttackMove; };
            put(0, b);
        }
        Button s;
        s.icon = 4;
        s.arg = 1;
        s.title = "Stop";
        s.detail = "Drop what they are doing";
        s.run = [this] { order({Cmd::Stop, me_, sel_, {}, {}, 0, 0}); };
        put(13, s);
        return;
    }
    if (!first.done()) return;

    auto train = [&](int slot, Kind k) {
        Button b;
        b.icon = 1;
        b.arg = int(k);
        b.title = std::string("Train ") + def(k).name;
        b.detail = def(k).blurb;
        b.cost = def(k).cost;
        if (const char* why = world_->canTrain(me_, k)) b.blocked = why;
        else if (!world_->canAfford(me_, b.cost)) b.blocked = "Not enough resources";
        b.run = [this, k] {
            int n = SDL_GetModState() & SDL_KMOD_SHIFT ? 5 : 1;
            for (int i = 0; i < n; i++)
                if (!order({Cmd::Train, me_, sel_, {}, {}, 0, int(k)}, true)) break;
        };
        put(slot, b);
    };
    auto research = [&](int slot, Tech t) {
        int lv = p.level(t);
        if (lv >= techDef(t).maxLevel) return;
        Button b;
        b.icon = 2;
        b.arg = int(t);
        b.title = std::string(techDef(t).name) + (techDef(t).maxLevel > 1 ? (lv ? " II" : " I") : "");
        b.detail = techDef(t).blurb;
        b.cost = world_->techCost(me_, t);
        if (const char* why = world_->canResearch(me_, t)) b.blocked = why;
        else if (!world_->canAfford(me_, b.cost)) b.blocked = "Not enough resources";
        b.run = [this, t] { order({Cmd::Research, me_, sel_, {}, {}, 0, int(t)}, true); };
        put(slot, b);
    };

    switch (first.kind) {
        case Kind::Moothall:
            train(0, Kind::Fenner);
            research(1, p.era() == 0 ? Tech::OakEra : Tech::BrickEra);
            if (p.era() >= 1) {
                int slot = 5;
                for (Res get : {Res::Iron, Res::Clay})
                    for (Res give : {Res::Food, Res::Timber}) {
                        Button b;
                        b.icon = 3;
                        b.arg = int(give) * 4 + int(get);
                        b.title = std::string("Barter ") + resName(give) + " for " + resName(get);
                        b.detail = std::string("Give ") + std::to_string(kBarterGive) + ", get " + std::to_string(kBarterGain);
                        b.cost[size_t(give)] = kBarterGive;
                        if (!world_->canAfford(me_, b.cost)) b.blocked = "Not enough resources";
                        int code = b.arg;
                        b.run = [this, code] { order({Cmd::Barter, me_, {}, {}, {}, 0, code}, true); };
                        put(slot++, b);
                    }
            }
            break;
        case Kind::MusterYard: train(0, Kind::Spearhand); train(1, Kind::Warden); break;
        case Kind::SlingGreen: train(0, Kind::Slinger); break;
        case Kind::Stable: train(0, Kind::Rider); break;
        case Kind::Workshop: train(0, Kind::Ram); train(1, Kind::Firepot); break;
        case Kind::Storehouse: research(0, Tech::Axes); research(1, Tech::Flails); research(2, Tech::Picks); break;
        case Kind::Smithy: research(0, Tech::Edges); research(1, Tech::Shot); research(2, Tech::Coats); research(3, Tech::Masonry); break;
        default: break;
    }
}

void Game::drawCard() {
    static const char keys[16] = "QWERTASDFGZXCVB";
    for (int s = 0; s < 15; s++) {
        Box b{w_ - 5 * 58 - 14 + float(s % 5) * 57, h_ - kBottom + 11 + float(s / 5) * 54, 52, 50};
        c_.rect(b, Color::hex(0x231C17));
        c_.frame(b, 1, kEdge.fade(0.25f));
        (void)keys;
    }
    for (const Button& b : card_) {
        bool hot = b.box.has(mouse_);
        c_.rect(b.box, b.active ? Color::hex(0x7A5A2A) : hot ? Color::hex(0x5C5238) : Color::hex(0x464330));
        Box in{b.box.x + 6, b.box.y + 5, 40, 40};
        P m{b.box.x + 26, b.box.y + 25};
        if (b.icon == 1) art::kindIcon(c_, in, Kind(b.arg), eraOf(me_), art::team(me_));
        if (b.icon == 2) art::techIcon(c_, m, 1.25f, Tech(b.arg));
        if (b.icon == 3) {
            art::resIcon(c_, {m.x - 11, m.y - 6}, 1.0f, Res(b.arg / 4));
            art::resIcon(c_, {m.x + 11, m.y + 8}, 1.0f, Res(b.arg % 4));
            c_.line({m.x - 3, m.y + 6}, {m.x + 4, m.y - 4}, 1.6f, kPaper);
        }
        if (b.icon == 4 && b.arg == 0) {
            c_.line({m.x - 13, m.y + 11}, {m.x + 9, m.y - 9}, 2.6f, Color::hex(0x8A6440));
            c_.tri({m.x + 6, m.y - 12}, {m.x + 12, m.y - 6}, {m.x + 15, m.y - 15}, Color::hex(0xC3CCD1));
            c_.ellipse({m.x + 6, m.y + 7}, 7, 7.5f, art::team(me_), art::team(me_).lit(0.7f), 14);
        }
        if (b.icon == 4 && b.arg == 1) c_.rect({m.x - 9, m.y - 9, 18, 18}, Color::hex(0xB8432F));
        if (b.blocked) c_.rect(b.box, Color::hex(0x171310, 0.62f));
        c_.frame(b.box, hot || b.active ? 2.0f : 1.0f, hot || b.active ? kGold : kEdge);
        char k[2] = {b.key, 0};
        c_.rect({b.box.x + 2, b.box.y + 2, 13, 14}, Color::hex(0x171310, 0.8f));
        c_.text(k, b.box.x + 8.5f, b.box.y + 1, Font::Small, b.blocked ? kDim : kPaper, Align::Center);
    }
}

void Game::drawTooltip() {
    const Button* over = nullptr;
    for (const Button& b : card_) if (b.box.has(mouse_)) over = &b;
    for (const Button& b : misc_) if (b.box.has(mouse_) && !b.title.empty()) over = &b;
    if (!over || dragging_) return;
    bool costed = false;
    for (int v : over->cost) costed |= v > 0;
    float w = std::max({c_.textWidth(over->title, Font::Head) + 24, c_.textWidth(over->detail, Font::Body) + 24, 170.0f});
    w = std::min(w, 340.0f);
    int lines = int(std::ceil(c_.textWidth(over->detail, Font::Body) * 1.08f / (w - 24)));
    bool reason = over->blocked && std::string(over->blocked) != "Not enough resources";
    float h = 34 + float(lines) * 19 + (costed ? 24 : 0) + (reason ? 19 : 0) + 6;
    bool top = over->box.y < kTop;
    Box b{std::clamp(over->box.x + over->box.w / 2 - w / 2, 6.0f, w_ - w - 6), top ? kTop + 6 : h_ - kBottom - h - 6, w, h};
    panel(b);
    c_.text(over->title, b.x + 12, b.y + 7, Font::Head, kPaper);
    float y = b.y + 31;
    y += c_.paragraph(over->detail, b.x + 12, y, w - 24, Font::Body, kDim) + 2;
    if (costed) { costLine(over->cost, b.x + 10, y, true); y += 23; }
    if (reason) c_.text(over->blocked, b.x + 12, y, Font::Body, kWarn);
}

void Game::drawNotices() {
    float y = h_ - kBottom - 28;
    if (focus_ == Field::Chat) {
        textField({12, y - 8, 460, 30}, Field::Chat, chat_, "Say something. Enter sends, Esc cancels");
        y -= 40;
    }
    for (size_t i = notices_.size(); i-- > 0;) {
        const Notice& n = notices_[i];
        float a = std::min(1.0f, (7 - n.t) * 1.2f);
        float w = c_.textWidth(n.text, Font::Body);
        c_.rect({12, y - 2, w + 20, 22}, Color::hex(0x171310, 0.72f * a));
        c_.rect({12, y - 2, 3, 22}, n.color.fade(a));
        c_.text(n.text, 23, y, Font::Body, n.color.fade(a));
        y -= 26;
    }
}

void Game::drawGuide() {
    static const char* text[7] = {
        "Put 3 Fenners on bilberries", "Put 2 Fenners on trees", "Build a Cottage", "Grow to 12 people",
        "Build a Muster Yard or Sling Green", "Reach the Oak Era at the Moothall", "Burn down a rival building"};
    int left = 0;
    for (bool b : steps_) left += !b;
    if (!left) return;
    Box b{w_ - 292, kTop + 12, 280, 34 + 7 * 21.0f + 4};
    c_.rect(b, Color::hex(0x1D1815, 0.80f));
    c_.frame(b, 1, kEdge.fade(0.7f));
    c_.text("First steps", b.x + 12, b.y + 6, Font::Head, kPaper);
    c_.text("Tab hides", b.x + b.w - 12, b.y + 10, Font::Small, kDim, Align::Right);
    bool next = true;
    for (int i = 0; i < 7; i++) {
        float y = b.y + 32 + float(i) * 21;
        bool done = steps_[size_t(i)];
        Box t{b.x + 13, y + 3, 11, 11};
        c_.frame(t, 1.2f, done ? kDim : kGold);
        if (done) { c_.line({t.x + 2, t.y + 5}, {t.x + 5, t.y + 9}, 1.8f, kGold); c_.line({t.x + 5, t.y + 9}, {t.x + 11, t.y - 1}, 1.8f, kGold); }
        c_.text(text[i], b.x + 33, y, Font::Body, done ? kDim.fade(0.6f) : next ? kPaper : kDim);
        if (!done) next = false;
    }
}

// ------------------------------------------------------------ full-screen panels

bool Game::menuButton(Box b, const std::string& label, bool on, char key) {
    bool hot = b.has(mouse_);
    c_.rect(b, on ? Color::hex(0x7A5A2A) : hot ? Color::hex(0x4A3C2C) : Color::hex(0x2F2620));
    c_.frame(b, hot || on ? 2.0f : 1.0f, hot || on ? kGold : kEdge);
    std::string s = key ? label + "  (" + key + ")" : label;
    c_.text(s, b.x + b.w / 2, b.y + (b.h - 19) / 2, Font::Number, kPaper, Align::Center);
    return hot;
}

void Game::drawMenu() {
    misc_.clear();
    card_.clear();
    c_.rect({0, 0, w_, h_}, Color::hex(0x17130F, 0.42f));
    float cw = 440, x = 72, y = std::max(30.0f, h_ * 0.5f - 290);
    c_.quad({0, 0}, {x + cw + 60, 0}, {x + cw - 60, h_}, {0, h_}, Color::hex(0x1D1815, 0.90f));
    c_.line({x + cw + 60, 0}, {x + cw - 60, h_}, 3, kEdge);
    c_.text("Fenmark", x - 2, y, Font::Title, kPaper);
    y += 78;
    if (page_ == Page::Campaign) return drawCampaign(x, y, 346);
    if (page_ == Page::Online) return drawOnline(x, y, 346);
    if (page_ == Page::Room) return drawRoom(x, y, 346);
    c_.paragraph("Rival holds share one drowned country. Gather, build, and time your marches: when the tide comes in, the fords turn to mire.", x, y, cw - 60, Font::Body, kDim);
    y += 76;
    auto add = [&](Box b, std::function<void()> f, char key = 0) { misc_.push_back({b, key, "", "", {}, nullptr, false, 0, 0, std::move(f)}); };

    c_.text("Rivals", x, y, Font::Head, kPaper);
    for (int i = 1; i <= 3; i++) {
        Box b{x + float(i - 1) * 118, y + 28, 110, 40};
        menuButton(b, std::to_string(i), menuRivals_ == i);
        add(b, [this, i] { menuRivals_ = i; });
    }
    y += 92;
    c_.text("Their skill", x, y, Font::Head, kPaper);
    static const char* skill[3] = {"Gentle", "Steady", "Fierce"};
    static const char* about[3] = {"Slow to grow, first raid after ten minutes.", "A fair fight. Expects you to defend by minute seven.", "Quick hands and a big army. No free resources."};
    for (int i = 0; i < 3; i++) {
        Box b{x + float(i) * 118, y + 28, 110, 40};
        menuButton(b, skill[i], menuSkill_ == i);
        add(b, [this, i] { menuSkill_ = i; });
    }
    c_.text(about[menuSkill_], x, y + 76, Font::Body, kDim);
    y += 118;
    Box go{x, y, 346, 52};
    menuButton(go, "Start match", true);
    add(go, [this] { start(menuRivals_, Skill(menuSkill_), seed_); }, '\r');
    Box s{x, y + 64, 169, 38}, o{x + 177, y + 64, 169, 38}, l{x, y + 110, 228, 38}, q{x + 236, y + 110, 110, 38};
    menuButton(s, "Campaign", false);
    add(s, [this] { openCampaign(); });
    menuButton(o, "Play with others", false);
    add(o, [this] { openOnline(); });
    menuButton(l, "Load match", false);
    add(l, [this] { openSheet(Sheet::Load); });
    menuButton(q, "Quit", false);
    add(q, [this] { quit_ = true; });
    c_.text("Every match grows a new map.", x, y + 160, Font::Small, kDim);
}

void Game::drawOver() {
    misc_.clear();
    const bool won = matchWon(), last = mission_ && mission_->index() == Mission::kChapters - 1;
    c_.rect({0, 0, w_, h_}, Color::hex(0x14110E, 0.45f));
    Box b{w_ / 2 - 290, h_ / 2 - 210, 580, mission_ ? 430.0f : 390.0f};
    panel(b);
    c_.text(won ? (mission_ && !last ? "Chapter won" : "The fen is yours") : mission_ ? "Chapter lost" : "Your hold has fallen", w_ / 2, b.y + 18, Font::Title, won ? kGold : kPaper, Align::Center);
    int t = int(world_->now() / kTicksPerSecond);
    char buf[80];
    std::snprintf(buf, sizeof buf, "after %d minutes and %d seconds", t / 60, t % 60);
    c_.text(buf, w_ / 2, b.y + 90, Font::Body, kDim, Align::Center);
    float y = b.y + 128;
    static const char* head[6] = {"Hold", "Era", "Felled", "Lost", "Razed", "Gathered"};
    static const float col[6] = {30, 160, 290, 360, 430, 550};
    for (int i = 0; i < 6; i++) c_.text(head[i], b.x + col[i], y, Font::Small, kDim, i < 2 ? Align::Left : Align::Right);
    for (int p = 0; p < world_->playerCount(); p++) {
        const Player& pl = world_->player(p);
        y += 27;
        c_.rect({b.x + 14, y + 3, 8, 13}, art::team(p));
        c_.text(holdName(p) + (p == me_ ? " (you)" : ""), b.x + col[0], y, Font::Number, pl.alive ? kPaper : kDim);
        c_.text(eraName(pl.era()), b.x + col[1], y, Font::Body, kPaper);
        int sum = 0;
        for (int g : pl.gathered) sum += g;
        int v[4] = {pl.kills, pl.losses, pl.razed, sum};
        for (int i = 0; i < 4; i++) c_.text(std::to_string(v[i]), b.x + col[i + 2], y, Font::Number, kPaper, Align::Right);
    }
    if (net_ && net_->state() == Session::State::Playing && world_->winner() < 0)
        c_.text(net_->hosting() ? "The others are playing on. You are hosting, so leaving ends it for them." : "The others are playing on.", w_ / 2, b.y + b.h - 84, Font::Small, kDim, Align::Center);
    if (mission_) c_.paragraph(won ? mission_->about().won : mission_->about().lost, b.x + 30, y + 40, b.w - 60, Font::Body, kPaper);
    const bool more = mission_ && !(won && last);
    Box m{b.x + (more ? 300.0f : 185.0f), b.y + b.h - 60, 210, 40};
    if (more) {
        Box g{b.x + 70, m.y, 210, 40};
        menuButton(g, won ? "Next chapter" : "Try again", true);
        misc_.push_back({g, '\r', "", "", {}, nullptr, false, 0, 0, [this, won] { startChapter(mission_->index() + won, mission_->skill()); }});
    }
    menuButton(m, "Back to menu", !more);
    misc_.push_back({m, 0, "", "", {}, nullptr, false, 0, 0, [this] { toMenu(); }});
}

// The list of save slots, for saving into or loading from.
void Game::drawSheet() {
    misc_.clear();
    card_.clear();
    const bool saving = sheet_ == Sheet::Save;
    c_.rect({0, 0, w_, h_}, Color::hex(0x14110E, 0.6f));
    Box b{w_ / 2 - 300, h_ / 2 - 252, 600, 504};
    panel(b);
    c_.text(saving ? "Save match" : "Load match", b.x + 26, b.y + 16, Font::Head, kPaper);
    c_.text(saving ? "Pick a slot. The match stays paused." : "Pick a match to carry on with.", b.x + 26, b.y + 41, Font::Body, kDim);
    static const char* skill[3] = {"Gentle", "Steady", "Fierce"};
    float y = b.y + 72;
    for (const SaveSlot& s : slots_) {
        bool own = s.slot.rfind("slot", 0) == 0;
        if (saving && !own) continue;  // auto and quick saves are written by the game
        Box r{b.x + 24, y, b.w - 48, 46};
        bool usable = saving || (s.used && !s.fault), hot = usable && r.has(mouse_), asking = confirm_ == s.slot;
        c_.rect(r, asking ? Color::hex(0x7A5A2A) : hot ? Color::hex(0x4A3C2C) : Color::hex(usable ? 0x2F2620 : 0x231C17));
        c_.frame(r, hot || asking ? 2.0f : 1.0f, hot || asking ? kGold : kEdge.fade(usable ? 1 : 0.4f));
        c_.text(s.name, r.x + 14, r.y + 13, Font::Number, usable ? kPaper : kDim);
        char line[96];
        if (asking) c_.text("Click again to replace what is here", r.x + 130, r.y + 14, Font::Body, kPaper);
        else if (!s.used) c_.text("Empty", r.x + 130, r.y + 14, Font::Body, kDim);
        else if (s.fault) c_.text(s.fault, r.x + 130, r.y + 14, Font::Body, kWarn);
        else {
            int t = int(s.info.ticks / kTicksPerSecond);
            std::snprintf(line, sizeof line, "%s, %d people, %d:%02d played", eraName(s.info.era), s.info.pop, t / 60, t % 60);
            c_.text(line, r.x + 130, r.y + 5, Font::Body, kPaper);
            if (s.info.chapter >= 0) std::snprintf(line, sizeof line, "Campaign: %s, %s", Mission::chapter(s.info.chapter).title, skill[std::clamp(s.info.skill, 0, 2)]);
            else std::snprintf(line, sizeof line, "%d %s rival%s", s.info.rivals, skill[std::clamp(s.info.skill, 0, 2)], s.info.rivals == 1 ? "" : "s");
            c_.text(line, r.x + 130, r.y + 24, Font::Small, kDim);
            std::time_t when = std::time_t(s.info.savedAt);
            if (const std::tm* lt = std::localtime(&when)) {
                std::strftime(line, sizeof line, "%d %b, %H:%M", lt);
                c_.text(line, r.x + r.w - 14, r.y + 14, Font::Body, kDim, Align::Right);
            }
        }
        if (usable) {
            std::string slot = s.slot, name = s.name;
            bool full = s.used;
            misc_.push_back({r, 0, "", "", {}, nullptr, false, 0, 0, [this, saving, slot, name, full] {
                if (!saving) {
                    if (!load(slot)) openSheet(Sheet::Load);  // refresh, in case the file changed under us
                    return;
                }
                if (full && confirm_ != slot) { confirm_ = slot; return; }
                bool ok = save(slot);
                sheet_ = Sheet::None;
                say(ok ? "Saved to " + name : std::string("Could not save the match"), ok ? kPaper : kWarn);
            }});
        }
        y += 51;
    }
    Box m{b.x + b.w - 174, b.y + b.h - 54, 150, 36};
    menuButton(m, "Back", true);
    misc_.push_back({m, 0, "", "", {}, nullptr, false, 0, 0, [this] { sheet_ = Sheet::None; }});
}

void Game::drawHelp() {
    misc_.clear();
    card_.clear();
    c_.rect({0, 0, w_, h_}, Color::hex(0x14110E, 0.5f));
    Box b{w_ / 2 - 400, h_ / 2 - 300, 800, 600};
    panel(b);
    c_.text("How to hold the fen", b.x + 26, b.y + 16, Font::Head, kPaper);
    static const char* keys[][2] = {
        {"Click, drag", "Select. Double-click takes all of a kind"}, {"Shift-click", "Add or remove"}, {"Right-click", "Move, gather, build, repair, attack, set rally"},
        {"Arrows, edges", "Scroll. Middle-drag also works"}, {"Wheel", "Zoom"}, {"Q W E R T ...", "Buttons on the command card"},
        {"Shift + build", "Keep placing the same building"}, {"Shift + train", "Queue five"}, {"Ctrl + 1-9", "Set a group; the number recalls it"},
        {". (period)", "Next idle Fenner"}, {", (comma)", "Select the whole army"}, {"H", "Go to the Moothall"},
        {"Space", "Go to the last alarm"}, {"P, Esc", "Pause"}, {"+ and -", "Game speed"},
        {"F5, F8", "Quick save, quick load (also Cmd or Ctrl + S, L)"}, {"Enter", "Chat, in online matches"}, {"Delete", "Demolish or dismiss"}, {"F9, F10", "Sound, music on or off"}};
    float y = b.y + 50;
    for (auto& k : keys) {
        c_.text(k[0], b.x + 26, y, Font::Number, kGold);
        c_.text(k[1], b.x + 148, y + 1, Font::Body, kPaper);
        y += 25.0f;
    }
    float x = b.x + 482, w = 290;
    y = b.y + 50;
    auto part = [&](const char* h, const char* t) {
        c_.text(h, x, y, Font::Number, kGold);
        y += 22;
        y += c_.paragraph(t, x, y, w, Font::Body, kPaper) + 11;
    };
    part("Winning", "Bring down every rival Moothall. Lose all of yours and you are out.");
    part("The tide", "Fen floods for about a minute, then drains. Flooded fen more than halves walking speed for everyone.");
    part("High ground", "Blows from above do a quarter more harm, from below a quarter less. Hills give longer sight and range. Climbing is slow, and slopes take only walls.");
    part("Barley beside fen", "Plots touching fen yield 35% more food.");
    part("What beats what", "Spearhands stop Riders. Riders run down Slingers. Slingers wear out foot. Wardens beat Spearhands. Rams and Firepots break buildings.");
    part("Barter", "From the Oak Era the Moothall swaps spare food or timber for iron and clay.");
    Box m{b.x + 26, b.y + b.h - 56, 150, 36};
    menuButton(m, "Close", true);
    misc_.push_back({m, 0, "", "", {}, nullptr, false, 0, 0, [this] { help_ = false; }});
}

}  // namespace fen
