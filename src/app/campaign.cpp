// The campaign's side of the front end: chapter list, briefing, goals and progress.
#include <cmath>

#include "game.h"

namespace fen {

static const Color kPaper = Color::hex(0xEFE3C6), kDim = Color::hex(0xB3A586), kGold = Color::hex(0xF0C66A);
static const Color kEdge = Color::hex(0x8A6B3E), kWarn = Color::hex(0xF08A5D);
static const char* const kSkill[3] = {"Gentle", "Steady", "Fierce"};

// ------------------------------------------------------------ progress

void Game::readProgress() {
    best_.fill(-1);
    allOpen_ = false;
    if (!saves_.exists("campaign")) return;
    SaveInfo info;
    std::vector<uint8_t> body;
    bool ok = !saves_.read("campaign", info, body);
    if (ok) {
        Reader ar(body.data(), body.size());
        io(ar, best_);
        ok = ar.ok;
        for (int& b : best_) if (b < -1 || b > 2) ok = false;
    }
    // Rather than send anyone back to the start, a spoiled file opens every chapter.
    if (!ok) { best_.fill(-1); allOpen_ = true; }
}

void Game::chapterEnded() {
    if (!matchWon()) return;
    int& best = best_[size_t(mission_->index())];
    best = std::max(best, int(mission_->skill()));
    menuChapter_ = std::min(mission_->index() + 1, Mission::kChapters - 1);
    if (!saves_.enabled()) return;
    SaveInfo info;
    Writer ar;
    io(ar, best_);
    if (!saves_.write("campaign", info, ar.out)) say("Could not write down your campaign progress", kWarn);
}

void Game::openCampaign() {
    page_ = Page::Campaign;
    menuChapter_ = 0;
    while (menuChapter_ < Mission::kChapters - 1 && best_[size_t(menuChapter_)] >= 0) menuChapter_++;
}

void Game::startChapter(int chapter, Skill skill) {
    leaveNet();
    me_ = 0;
    names_.clear();
    mission_ = std::make_unique<Mission>(chapter, skill, world_, ais_);
    menuSkill_ = int(skill);
    resetView();
    guide_ = true;
    centerOn(world_->player(0).start);
    briefing_ = true;
}

void Game::advance() {
    for (Ai& a : ais_) a.think(*world_);
    world_->tick();
    if (!mission_) return;
    mission_->tick(*world_);
    for (const Word& n : mission_->words) {
        say(n.text, n.grave ? kWarn : kGold, n.pos, n.hasPos);
        if (n.hasPos) { lastAlert_ = n.pos; hasAlert_ = true; }
        if (screen_ == Screen::Playing) audio_.play(n.grave ? Sfx::Alert : Sfx::Built, 0.7f);
    }
    mission_->words.clear();
}

// ------------------------------------------------------------ drawing

void Game::drawCampaign(float x, float y, float w) {
    auto add = [&](Box b, std::function<void()> f, char key = 0) { misc_.push_back({b, key, "", "", {}, nullptr, false, 0, 0, std::move(f)}); };
    c_.text("Campaign", x, y, Font::Head, kPaper);
    y += 30;
    for (int i = 0; i < Mission::kChapters; i++) {
        Box b{x, y, w, 36};
        const bool open = chapterOpen(i), on = i == menuChapter_, hot = open && b.has(mouse_);
        c_.rect(b, on ? Color::hex(0x7A5A2A) : hot ? Color::hex(0x4A3C2C) : Color::hex(open ? 0x2F2620 : 0x231C17));
        c_.frame(b, on || hot ? 2.0f : 1.0f, on || hot ? kGold : kEdge.fade(open ? 1 : 0.4f));
        c_.text(std::to_string(i + 1) + "   " + Mission::chapter(i).title, b.x + 14, b.y + 8, Font::Number, open ? kPaper : kDim.fade(0.7f));
        const int best = best_[size_t(i)];
        c_.text(best >= 0 ? std::string("Won, ") + kSkill[best] : open ? "" : "Win the one before", b.x + b.w - 12, b.y + 10, Font::Small, best >= 0 ? kGold : kDim.fade(0.7f), Align::Right);
        if (open) add(b, [this, i] { menuChapter_ = i; });
        y += 41;
    }
    if (allOpen_) c_.text("Your progress could not be read, so every chapter is open.", x, y, Font::Small, kWarn);
    y += 18;
    c_.text("Rivals' skill", x, y, Font::Head, kPaper);
    for (int i = 0; i < 3; i++) {
        Box b{x + float(i) * 118, y + 28, 110, 36};
        menuButton(b, kSkill[i], menuSkill_ == i);
        add(b, [this, i] { menuSkill_ = i; });
    }
    y += 82;
    Box go{x, y, w, 48}, back{x, y + 58, w, 36};
    menuButton(go, "Begin chapter", true);
    add(go, [this] { startChapter(menuChapter_, Skill(menuSkill_)); }, '\r');
    menuButton(back, "Back", false);
    add(back, [this] { page_ = Page::Main; }, 27);
}

void Game::drawBriefing() {
    misc_.clear();
    card_.clear();
    const Chapter& ch = mission_->about();
    c_.rect({0, 0, w_, h_}, Color::hex(0x14110E, 0.55f));
    const float w = 620, h = 440;
    Box b{w_ / 2 - w / 2, h_ / 2 - h / 2, w, h};
    panel(b);
    c_.text("Chapter " + std::to_string(mission_->index() + 1) + " of " + std::to_string(Mission::kChapters) + ", " + kSkill[int(mission_->skill())], b.x + 30, b.y + 18, Font::Small, kDim);
    c_.text(ch.title, b.x + 28, b.y + 40, Font::Title, kGold);
    float y = b.y + 112;
    y += c_.paragraph(ch.brief, b.x + 30, y, w - 60, Font::Body, kPaper) + 16;
    c_.text("Your goals", b.x + 30, y, Font::Head, kPaper);
    y += 27;
    for (const Goal& g : mission_->goals()) {
        c_.frame({b.x + 31, y + 4, 9, 9}, 1.2f, g.done ? kDim : kGold);
        c_.text(g.text, b.x + 50, y, Font::Body, g.done ? kDim : kPaper);
        y += 20;
    }
    c_.paragraph(ch.advice, b.x + 30, y + 10, w - 60, Font::Body, kDim);
    Box m{b.x + b.w - 200, b.y + b.h - 56, 170, 38};
    menuButton(m, world_->now() ? "Carry on" : "Begin", true);
    misc_.push_back({m, '\r', "", "", {}, nullptr, false, 0, 0, [this] { briefing_ = false; }});
}

void Game::drawGoals() {
    const auto& goals = mission_->goals();
    float w = 280;
    for (const Goal& g : goals) w = std::max(w, c_.textWidth(g.text, Font::Body) + 48);
    Box b{w_ - w - 12, kTop + 12, w, 38 + float(goals.size()) * 21};
    c_.rect(b, Color::hex(0x1D1815, 0.80f));
    c_.frame(b, 1, kEdge.fade(0.7f));
    c_.text(mission_->about().title, b.x + 12, b.y + 6, Font::Head, kPaper);
    c_.text("Tab hides", b.x + b.w - 12, b.y + 10, Font::Small, kDim, Align::Right);
    float y = b.y + 32;
    for (const Goal& g : goals) {
        Box t{b.x + 13, y + 3, 11, 11};
        c_.frame(t, 1.2f, g.done ? kDim : kGold);
        if (g.done) { c_.line({t.x + 2, t.y + 5}, {t.x + 5, t.y + 9}, 1.8f, kGold); c_.line({t.x + 5, t.y + 9}, {t.x + 11, t.y - 1}, 1.8f, kGold); }
        c_.text(g.text, b.x + 33, y, Font::Body, g.done ? kDim : kPaper);
        y += 21;
    }
}

// Rings on the ground round the places the goals speak of.
void Game::drawMarkers() {
    c_.clip(worldArea());
    for (const Marker& m : mission_->markers()) {
        P at = toScreen(m.pos.x, m.pos.y);
        float r = m.radius * 45.25f * zoom_, beat = 0.5f + 0.5f * std::sin(time_ * 2.4f);
        c_.ring(at, r, r * 0.5f, 3.5f, kGold.fade(0.35f + 0.35f * beat), 44);
        c_.ring(at, r * 0.9f, r * 0.45f, 1.4f, kPaper.fade(0.30f), 44);
    }
    c_.unclip();
}

}  // namespace fen
