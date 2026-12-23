// Playing with other people: the online menu pages, the lobby, chat, and what happens
// when somebody goes away. The match itself is kept in step by net/session.
#include <SDL3/SDL.h>

#include "game.h"

namespace fen {

static const Color kPaper = Color::hex(0xEFE3C6), kDim = Color::hex(0xB3A586), kGold = Color::hex(0xF0C66A);
static const Color kEdge = Color::hex(0x8A6B3E), kWarn = Color::hex(0xF08A5D);

std::string Game::holdName(int p) const {
    return p >= 0 && size_t(p) < names_.size() ? names_[size_t(p)] : std::string(art::teamName(p));
}

// ------------------------------------------------------------ joining and leaving

// The player's name and the last address are kept beside the saved games.
void Game::useSaves(const std::string& dir) {
    saves_.open(dir);
    if (dir.empty()) return;
    readProgress();
    profile_ = dir + "player.txt";
    size_t n = 0;
    if (char* data = static_cast<char*>(SDL_LoadFile(profile_.c_str(), &n))) {
        std::string s(data, std::min<size_t>(n, 200));
        SDL_free(data);
        size_t cut = s.find('\n');
        if (std::string who = cleanText(s.substr(0, cut), kNameMax); !who.empty()) name_ = who;
        if (cut != std::string::npos) address_ = cleanText(s.substr(cut + 1), 60);
    }
}

void Game::remember() const {
    if (profile_.empty()) return;
    std::string s = name_ + "\n" + address_ + "\n";
    SDL_SaveFile(profile_.c_str(), s.data(), s.size());  // a convenience; failing is harmless
}

void Game::openOnline() {
    leaveNet();
    page_ = Page::Online;
    netError_.clear();
    found_.clear();
    finder_.open(true);
}

void Game::leaveNet() {
    net_.reset();
    finder_.close();
    focus_ = Field::None;
    if (page_ == Page::Room) page_ = Page::Online;
}

void Game::hostOnline() {
    const char* why = nullptr;
    leaveNet();
    net_ = Session::host(name_, port_, why);
    if (!net_) { openOnline(); netError_ = why; return; }
    remember();
    addresses_ = localAddresses();
    if (port_ != kMatchPort) for (std::string& a : addresses_) a += ":" + std::to_string(port_);
    page_ = Page::Room;
}

void Game::joinOnline(const std::string& address) {
    const char* why = nullptr;
    leaveNet();
    net_ = Session::join(address, name_, why);
    if (!net_) { openOnline(); netError_ = why; return; }
    remember();
    page_ = Page::Room;
}

void Game::beginNet() {
    std::unique_ptr<World> w;
    std::vector<Ai> ais;
    if (!net_->takeStart(w, ais)) return;
    world_ = std::move(w);
    ais_ = std::move(ais);
    mission_.reset();
    me_ = net_->seat();
    names_ = net_->names();
    resetView();
    centerOn(world_->player(me_).start);
    say("The match has begun. Press Enter to talk to the others.", kPaper);
}

void Game::orphaned() {
    // Rather than throw the match away, computers take the empty seats and play goes on here.
    std::string why = net_->ending();
    for (int p = 0; p < world_->playerCount(); p++) {
        bool run = p == me_ || !world_->player(p).alive;
        for (const Ai& a : ais_) run |= a.player() == p;
        if (!run) ais_.emplace_back(p, Skill::Steady);
    }
    net_.reset();
    focus_ = Field::None;
    if (screen_ != Screen::Playing) return;
    paused_ = true;
    say(why + ". Computers take over the other holds, so you can play on.", kWarn);
}

void Game::updateNet() {
    if (page_ == Page::Online && screen_ == Screen::Menu) finder_.poll(found_);
    if (!net_) return;
    net_->poll();
    if (net_->state() == Session::State::Playing && screen_ == Screen::Menu) beginNet();
    for (const NetNote& n : net_->notes) {
        if (n.chat) say(holdName(n.seat) + ": " + n.text, art::team(n.seat).lit(1.5f));
        else say(n.text, kGold);
        if (n.chat && n.seat != me_) audio_.play(Sfx::Click, 0.8f);
    }
    net_->notes.clear();
    for (const char* why : net_->refusals) { say(why, kWarn); audio_.play(Sfx::Deny, 0.6f); }
    net_->refusals.clear();
    if (net_->state() != Session::State::Ended) return;
    if (screen_ == Screen::Menu) {
        std::string why = net_->ending();
        openOnline();
        netError_ = why;
    } else orphaned();
}

// ------------------------------------------------------------ typing

std::string& Game::fieldText() { return focus_ == Field::Name ? name_ : focus_ == Field::Address ? address_ : chat_; }

void Game::typeText(const char* s) {
    if (focus_ == Field::None || !s) return;
    const size_t room = focus_ == Field::Name ? kNameMax : focus_ == Field::Address ? 60 : 100;
    std::string& t = fieldText();
    for (; *s; s++)
        if (*s >= 32 && *s < 127 && t.size() < room) t += *s;
}

void Game::typeKey(SDL_Keycode k, SDL_Keymod mod) {
    const bool chord = mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL);
    std::string& t = fieldText();
    if (k == SDLK_BACKSPACE) { if (chord) t.clear(); else if (!t.empty()) t.pop_back(); }
    else if (chord && k == SDLK_V) {
        if (char* clip = SDL_GetClipboardText()) { typeText(clip); SDL_free(clip); }
    } else if (k == SDLK_ESCAPE) focus_ = Field::None;
    else if (k == SDLK_TAB && focus_ != Field::Chat) focus_ = focus_ == Field::Name ? Field::Address : Field::Name;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        Field f = focus_;
        focus_ = Field::None;
        if (f == Field::Chat && net_) { net_->chat(chat_); chat_.clear(); }
        if (f == Field::Address) joinOnline(address_);
    }
}

void Game::textField(Box b, Field f, const std::string& text, const char* hint) {
    const bool on = focus_ == f;
    c_.rect(b, Color::hex(0x171310, 0.95f));
    c_.frame(b, on ? 2.0f : 1.0f, on ? kGold : kEdge);
    float ty = b.y + (b.h - 18) / 2, tx = b.x + 11;
    // Keep the end of a long line in view.
    std::string shown = text;
    while (shown.size() > 1 && c_.textWidth(shown, Font::Body) > b.w - 26) shown.erase(shown.begin());
    if (text.empty()) c_.text(hint, tx + (on ? 4 : 0), ty, Font::Body, kDim.fade(0.7f));
    float end = tx + (text.empty() ? 0 : c_.text(shown, tx, ty, Font::Body, kPaper));
    if (on && std::fmod(time_, 1.0f) < 0.6f) c_.rect({end + 1, ty + 1, 1.5f, 16}, kGold);
    misc_.push_back({b, 0, "", "", {}, nullptr, false, 0, 0, [this, f] { focus_ = f; }});
}

// ------------------------------------------------------------ pages

void Game::drawOnline(float x, float y, float w) {
    auto add = [&](Box b, std::function<void()> f) { misc_.push_back({b, 0, "", "", {}, nullptr, false, 0, 0, std::move(f)}); };
    c_.text("Your name", x, y, Font::Head, kPaper);
    textField({x, y + 28, w, 36}, Field::Name, name_, "Type a name");
    y += 84;
    Box h{x, y, w, 46};
    menuButton(h, "Host a match", true);
    add(h, [this] { hostOnline(); });
    y += 66;
    c_.text("Matches on your network", x, y, Font::Head, kPaper);
    y += 28;
    if (found_.empty()) c_.text("None yet. They appear here when someone hosts.", x, y + 8, Font::Body, kDim);
    for (size_t i = 0; i < found_.size() && i < 3; i++) {
        const Found& f = found_[i];
        Box b{x, y + float(i) * 42, w, 36};
        menuButton(b, f.name + "'s match, " + std::to_string(f.people) + " of 4 here", false);
        add(b, [this, at = f.address] { joinOnline(at); });
    }
    y += 138;
    c_.text("Join by address", x, y, Font::Head, kPaper);
    textField({x, y + 28, w - 118, 36}, Field::Address, address_, "Such as 192.168.1.20");
    Box j{x + w - 110, y + 28, 110, 36};
    menuButton(j, "Join", false);
    add(j, [this] { joinOnline(address_); });
    if (!netError_.empty()) c_.paragraph(netError_, x, y + 74, w, Font::Body, kWarn);
    Box b{x, y + 118, 110, 38};
    menuButton(b, "Back", false);
    add(b, [this] { leaveNet(); page_ = Page::Main; });
}

void Game::drawRoom(float x, float y, float w) {
    auto add = [&](Box b, std::function<void()> f) { misc_.push_back({b, 0, "", "", {}, nullptr, false, 0, 0, std::move(f)}); };
    auto leave = [&](const char* label) {
        Box b{x, h_ * 0.5f + 250, 110, 38};
        menuButton(b, label, false);
        add(b, [this] { openOnline(); });
    };
    if (!net_) { page_ = Page::Online; return; }
    if (net_->state() == Session::State::Connecting) {
        c_.text("Connecting...", x, y, Font::Head, kPaper);
        return leave("Cancel");
    }
    const Lobby lobby = net_->lobby();
    const bool host = net_->hosting();
    static const char* skill[3] = {"Gentle", "Steady", "Fierce"};
    c_.text(host ? "Your match" : lobby.people[0] + "'s match", x, y, Font::Head, kPaper);
    y += 30;
    for (int i = 0; i < kMaxPlayers; i++) {
        Box r{x, y + float(i) * 38, w, 33};
        bool person = i < int(lobby.people.size()), taken = i < lobby.seats();
        c_.rect(r, Color::hex(taken ? 0x2F2620 : 0x1F1915));
        c_.frame(r, 1, kEdge.fade(taken ? 0.8f : 0.35f));
        if (taken) c_.rect({r.x + 11, r.y + 10, 9, 13}, art::team(i));
        std::string who = person ? lobby.people[size_t(i)] + (i == net_->seat() ? " (you)" : i == 0 ? " (host)" : "") : taken ? std::string("Computer, ") + skill[lobby.skill] : "Open seat";
        c_.text(who, r.x + 32, r.y + 7, Font::Body, taken ? kPaper : kDim);
    }
    y += 166;
    if (!host) {
        c_.text("Waiting for " + lobby.people[0] + " to start the match.", x, y, Font::Body, kDim);
        return leave("Leave");
    }
    c_.text("Computers", x, y, Font::Number, kPaper);
    const int room = kMaxPlayers - int(lobby.people.size());
    for (int i = 0; i <= room; i++) {
        Box b{x + 118 + float(i) * 58, y - 6, 50, 32};
        menuButton(b, std::to_string(i), lobby.computers == i);
        add(b, [this, i, s = lobby.skill] { net_->configure(i, s); });
    }
    y += 40;
    if (lobby.computers)
        for (int i = 0; i < 3; i++) {
            Box b{x + float(i) * 118, y, 110, 32};
            menuButton(b, skill[i], lobby.skill == i);
            add(b, [this, i, n = lobby.computers] { net_->configure(n, i); });
        }
    y += 48;
    std::string at = addresses_.empty() ? "" : addresses_[0];
    c_.paragraph(at.empty() ? "This computer is not on a network, so only copies on it can join." : "On your network, others will see this match listed. Or they can join by address: " + at, x, y, w, Font::Body, kDim);
    Box go{x + 118, h_ * 0.5f + 250, w - 118, 38};
    if (lobby.seats() >= 2) {
        menuButton(go, "Start match", true);
        add(go, [this] { net_->begin(seed_); });
    } else c_.text("Waiting for someone to join", go.x + go.w / 2, go.y + 10, Font::Body, kDim, Align::Center);
    leave("Close");
}

// Who is who, in the corner of an online match.
void Game::drawPeople() {
    float y = kTop + 12, wide = 0;
    for (int p = 0; p < world_->playerCount(); p++) wide = std::max(wide, c_.textWidth(holdName(p) + (p == me_ ? " (you)" : ""), Font::Body));
    c_.rect({12, y, wide + 40, float(world_->playerCount()) * 20 + 10}, Color::hex(0x1D1815, 0.72f));
    for (int p = 0; p < world_->playerCount(); p++) {
        bool alive = world_->player(p).alive;
        c_.rect({21, y + 9, 8, 12}, art::team(p).fade(alive ? 1 : 0.4f));
        c_.text(holdName(p) + (p == me_ ? " (you)" : ""), 37, y + 5, Font::Body, alive ? kPaper : kDim.fade(0.6f));
        y += 20;
    }
    if (net_ && net_->stalledFor() > 0.7) {
        Box b{w_ / 2 - 120, kTop + 14, 240, 32};
        c_.rect(b, Color::hex(0x1D1815, 0.9f));
        c_.frame(b, 1, kGold);
        c_.text("Waiting for the host...", w_ / 2, b.y + 7, Font::Body, kPaper, Align::Center);
    }
}

}  // namespace fen
