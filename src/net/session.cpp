#include "session.h"

#include <cmath>

#include "sim/save.h"

namespace fen {

namespace {
enum MsgType : uint8_t { Hello = 1, Orders, Check, Say, Ping, Bye, Welcome = 16, Refused, LobbyIs, Start, TurnIs, Snapshot, Said };
constexpr double kQuiet = 15;            // seconds without a word before a peer counts as gone
constexpr int kCheckTicks = 100;         // checksum every five seconds
constexpr size_t kGuestBody = 32 << 10;  // largest message a guest may send
constexpr size_t kHostBody = 8 << 20;

// Copies built with different balance data would drift at once, so compare it up front.
uint64_t rules() {
    Writer w;
    for (int k = 0; k < kKindCount; k++) {
        Def d = def(Kind(k));
        io(w, d.cost); io(w, d.time); io(w, d.era); io(w, d.hp); io(w, d.speed); io(w, d.attack); io(w, d.range);
        io(w, d.cooldown); io(w, d.armor); io(w, d.shotArmor); io(w, d.sight); io(w, d.bonus); io(w, d.size); io(w, d.popGive);
    }
    for (int t = 0; t < kTechCount; t++) {
        TechDef d = techDef(Tech(t));
        io(w, d.cost); io(w, d.time); io(w, d.era); io(w, d.maxLevel);
    }
    uint64_t h = 1469598103934665603ull;
    for (uint8_t b : w.out) h = (h ^ b) * 1099511628211ull;
    return h;
}

template <class Ar> void ioCommand(Ar& ar, Command& c) {
    io(ar, c.type); io(ar, c.player); io(ar, c.units); io(ar, c.pos); io(ar, c.pos2); io(ar, c.target); io(ar, c.arg);
}

// Nothing a guest sends is trusted: bad values are refused before they reach the match.
bool tidy(Command& c, int size) {
    if (c.type > Cmd::Barter || c.units.size() > 400) return false;
    for (Vec2* v : {&c.pos, &c.pos2}) {
        if (!std::isfinite(v->x) || !std::isfinite(v->y)) return false;
        v->x = std::clamp(v->x, 0.0f, float(size) - 0.01f);
        v->y = std::clamp(v->y, 0.0f, float(size) - 0.01f);
    }
    std::vector<EntityId> once;
    for (EntityId id : c.units)
        if (std::find(once.begin(), once.end(), id) == once.end()) once.push_back(id);
    c.units = std::move(once);
    return true;
}
std::string nameOr(const std::string& s, const char* fallback) {
    std::string n = cleanText(s, kNameMax);
    return n.empty() ? fallback : n;
}
}  // namespace

template <class Ar> void Session::ioTurn(Ar& ar, Turn& t) {
    io(ar, t.tick);
    t.cmds.resize(ioCount(ar, t.cmds.size()));
    for (Command& c : t.cmds) ioCommand(ar, c);
    io(ar, t.drops);
}

// ------------------------------------------------------------ opening and closing

std::unique_ptr<Session> Session::host(const std::string& name, uint16_t port, const char*& why) {
    std::unique_ptr<Session> s(new Session);
    s->host_ = true;
    s->name_ = nameOr(name, "Host");
    if (!s->listener_.open(port)) { why = "Could not open the match port. Is another match being hosted here?"; return nullptr; }
    if (port) s->beacon_.open(false);  // joining by address works without it; tests use port 0 and stay quiet
    s->lobby_.people = {s->name_};
    s->state_ = State::Lobby;
    return s;
}

std::unique_ptr<Session> Session::join(const std::string& address, const std::string& name, const char*& why) {
    std::unique_ptr<Session> s(new Session);
    s->name_ = nameOr(name, "Guest");
    if ((why = s->link_.dial(cleanText(address, 80)))) return nullptr;
    return s;
}

Session::~Session() {
    if (host_) broadcast(Bye, {});
    else link_.send(Bye, {});
}

void Session::end(const std::string& why) {
    if (state_ == State::Ended) return;
    state_ = State::Ended;
    ending_ = why;
    link_.close();
}

void Session::broadcast(uint8_t type, const std::vector<uint8_t>& body) {
    for (Guest& g : guests_)
        if (g.seat >= 0) g.conn->send(type, body);
}

// ------------------------------------------------------------ lobby

void Session::configure(int computers, int skill) {
    if (!host_ || state_ != State::Lobby) return;
    lobby_.computers = std::clamp(computers, 0, kMaxPlayers - int(lobby_.people.size()));
    lobby_.skill = std::clamp(skill, 0, 2);
    sendLobby();
}

void Session::sendLobby() {
    for (Guest& g : guests_) {
        if (g.seat < 0) continue;
        Writer w;
        Lobby l = lobby_;
        io(w, l.people); io(w, l.computers); io(w, l.skill); io(w, g.seat);
        g.conn->send(LobbyIs, w.out);
    }
}

bool Session::begin(uint64_t seed) {
    if (!host_ || state_ != State::Lobby || lobby_.seats() < 2) return false;
    humans_ = int(lobby_.people.size());
    names_ = lobby_.people;
    for (int i = 0; i < lobby_.computers; i++) names_.push_back(lobby_.computers > 1 ? "Computer " + std::to_string(i + 1) : "Computer");
    startWorld_ = std::make_unique<World>(WorldConfig{seed, lobby_.seats(), 0});
    startAis_.clear();
    for (int p = humans_; p < lobby_.seats(); p++) startAis_.emplace_back(p, Skill(lobby_.skill));
    size_ = startWorld_->size();
    auto match = packMatch(*startWorld_, startAis_);
    for (Guest& g : guests_) {
        if (g.seat < 0) continue;
        Writer w;
        auto names = names_;
        int humans = humans_;
        io(w, g.seat); io(w, humans); io(w, names); io(w, match);
        g.conn->send(Start, w.out);
    }
    beacon_.close();
    state_ = State::Playing;
    return true;
}

bool Session::takeStart(std::unique_ptr<World>& w, std::vector<Ai>& ais) {
    if (!startWorld_) return false;
    w = std::move(startWorld_);
    ais = std::move(startAis_);
    return true;
}

// ------------------------------------------------------------ talking

void Session::poll() {
    if (state_ == State::Ended) return;
    if (host_) pollHost();
    else pollGuest();
}

void Session::refuse(Guest& g, const std::string& why) {
    Writer w;
    std::string s = why;
    io(w, s);
    g.conn->send(Refused, w.out);
    g.conn->close();
}

void Session::hear(Guest& g, const Msg& m) {
    Reader r(m.body.data(), m.body.size());
    if (g.seat < 0) {
        uint32_t protocol = 0;
        uint64_t theirs = 0;
        std::string name;
        io(r, protocol); io(r, theirs); io(r, name);
        if (m.type != Hello || !r.ok) { g.conn->close(); return; }
        if (protocol != kProtocol || theirs != rules()) return refuse(g, "The host has a different version of Fenmark");
        if (state_ != State::Lobby) return refuse(g, "That match has already started");
        if (int(lobby_.people.size()) >= kMaxPlayers) return refuse(g, "That match is full");
        g.name = nameOr(name, "Guest");
        // Two people with one name would be confusing.
        for (int n = 2; std::find(lobby_.people.begin(), lobby_.people.end(), g.name) != lobby_.people.end(); n++)
            g.name = nameOr(name, "Guest").substr(0, kNameMax - 2) + " " + std::to_string(n);
        g.seat = int(lobby_.people.size());
        lobby_.people.push_back(g.name);
        lobby_.computers = std::min(lobby_.computers, kMaxPlayers - int(lobby_.people.size()));
        sendLobby();
        return;
    }
    switch (m.type) {
        case Orders: {
            Command c;
            ioCommand(r, c);
            if (!r.ok || state_ != State::Playing) return;
            c.player = g.seat;  // whatever they claimed
            if (g.budget > 0 && tidy(c, size_)) { g.budget--; pending_.push_back(std::move(c)); }
            return;
        }
        case Check: {
            int64_t tick = 0;
            uint64_t hash = 0;
            io(r, tick); io(r, hash);
            auto it = hashes_.find(tick);
            if (r.ok && it != hashes_.end() && it->second != hash && tick > g.syncedAt) g.wantSync = true;
            return;
        }
        case Say: {
            std::string text;
            io(r, text);
            text = cleanText(text, 120);
            if (!r.ok || text.empty() || state_ != State::Playing) return;
            Writer w;
            io(w, g.seat); io(w, text);
            broadcast(Said, w.out);
            notes.push_back({g.seat, text, true});
            return;
        }
        case Bye: g.conn->close(); return;
        default: return;
    }
}

void Session::pollHost() {
    const double now = netSeconds();
    for (int fd; (fd = listener_.accept()) >= 0;) {
        Guest g;
        g.conn = std::make_unique<Conn>(fd);
        g.since = now;
        if (guests_.size() < 12) guests_.push_back(std::move(g));
    }
    for (Guest& g : guests_) {
        std::vector<Msg> in;
        g.conn->pump(in, g.seat < 0 ? 256 : kGuestBody);
        for (const Msg& m : in) {
            hear(g, m);
            if (g.conn->dead() && m.type != Bye) break;
        }
        if (now - g.conn->heard() > kQuiet || (g.seat < 0 && now - g.since > 5)) g.conn->close();
    }
    bool changed = false;
    for (Guest& g : guests_) {
        if (!g.conn->dead() || g.seat < 0) continue;
        if (state_ == State::Playing) drops_.push_back(uint8_t(g.seat));
        else {
            lobby_.people.erase(lobby_.people.begin() + g.seat);
            for (Guest& o : guests_) if (o.seat > g.seat) o.seat--;
            changed = true;
        }
        g.seat = -1;
    }
    std::erase_if(guests_, [](const Guest& g) { return g.conn->dead(); });
    if (changed) sendLobby();
    if (now - pingAt_ > 1) { pingAt_ = now; broadcast(Ping, {}); }
    if (state_ == State::Lobby && now - beaconAt_ > 1) {
        beaconAt_ = now;
        beacon_.announce(name_, listener_.port(), int(lobby_.people.size()));
    }
}

void Session::pollGuest() {
    const double now = netSeconds();
    std::vector<Msg> in;
    link_.pump(in, kHostBody);
    if (!greeted_ && !link_.dead() && !link_.connecting()) {
        greeted_ = true;
        Writer w;
        uint32_t protocol = kProtocol;
        uint64_t mine = rules();
        io(w, protocol); io(w, mine); io(w, name_);
        link_.send(Hello, w.out);
    }
    for (const Msg& m : in) {
        Reader r(m.body.data(), m.body.size());
        switch (m.type) {
            case Refused: {
                std::string why;
                io(r, why);
                return end(cleanText(why, 100));
            }
            case LobbyIs: {
                Lobby l;
                int seat = 0;
                io(r, l.people); io(r, l.computers); io(r, l.skill); io(r, seat);
                if (!r.ok || l.people.size() > size_t(kMaxPlayers) || seat < 0 || seat >= int(l.people.size()) || l.computers < 0 || l.seats() > kMaxPlayers) break;
                for (std::string& n : l.people) n = nameOr(n, "Guest");
                l.skill = std::clamp(l.skill, 0, 2);
                lobby_ = l;
                seat_ = seat;
                if (state_ == State::Connecting) state_ = State::Lobby;
                break;
            }
            case Start: {
                std::vector<uint8_t> match;
                io(r, seat_); io(r, humans_); io(r, names_); io(r, match);
                if (!r.ok || !unpackMatch(match, startWorld_, startAis_) || seat_ < 0 || seat_ >= startWorld_->playerCount() ||
                    state_ == State::Playing || humans_ < 1 || humans_ > startWorld_->playerCount() ||
                    names_.size() != size_t(startWorld_->playerCount())) { startWorld_.reset(); return end("The host sent a match this copy cannot read"); }
                for (std::string& n : names_) n = nameOr(n, "Guest");
                size_ = startWorld_->size();
                state_ = State::Playing;
                break;
            }
            case TurnIs: {
                Turn t;
                ioTurn(r, t);
                bool sane = r.ok;
                for (Command& c : t.cmds) sane = sane && c.player >= 0 && c.player < int(names_.size()) && tidy(c, size_);
                for (uint8_t seat : t.drops) sane = sane && seat < humans_;
                if (!sane || state_ != State::Playing) return end("The host sent something this copy cannot read");
                turns_.push_back(std::move(t));
                break;
            }
            case Snapshot:
                turns_.clear();
                snapshot_ = m.body;
                break;
            case Said: {
                int seat = 0;
                std::string text;
                io(r, seat); io(r, text);
                if (r.ok && seat >= 0 && seat < int(names_.size())) notes.push_back({seat, cleanText(text, 120), true});
                break;
            }
            case Bye: return end(state_ == State::Playing ? "The host left" : "The host closed the match");
            default: break;
        }
    }
    if (link_.dead()) return end(greeted_ ? "Lost the connection to the host" : "Nobody is hosting at that address");
    if (now - link_.heard() > (greeted_ ? kQuiet : 8)) return end(greeted_ ? "Lost the connection to the host" : "No answer from that address");
    if (greeted_ && now - pingAt_ > 1) { pingAt_ = now; link_.send(Ping, {}); }
}

void Session::command(Command c) {
    c.player = seat_;
    if (state_ != State::Playing || !tidy(c, size_)) return;
    if (host_) { pending_.push_back(std::move(c)); return; }
    Writer w;
    ioCommand(w, c);
    link_.send(Orders, w.out);
}

void Session::chat(const std::string& raw) {
    std::string text = cleanText(raw, 120);
    if (text.empty() || state_ != State::Playing) return;
    if (!host_) {
        Writer w;
        io(w, text);
        link_.send(Say, w.out);
        return;  // it comes back from the host, in the same order everyone sees
    }
    Writer w;
    io(w, seat_); io(w, text);
    broadcast(Said, w.out);
    notes.push_back({seat_, text, true});
}

// ------------------------------------------------------------ playing

void Session::apply(const Turn& t, World& w, std::vector<Ai>& ais) {
    for (uint8_t seat : t.drops) {
        if (seat >= names_.size()) continue;
        ais.emplace_back(seat, Skill::Steady);
        if (w.player(seat).alive) notes.push_back({-1, names_[seat] + " has left. A computer takes over their hold.", false});
        else notes.push_back({-1, names_[seat] + " has left.", false});
    }
    for (const Command& c : t.cmds)
        if (const char* why = w.issue(c); why && c.player == seat_) refusals.push_back(why);
}

float Session::rate() const {
    if (host_) return 1;
    int behind = int(turns_.size()) - 3;
    return behind <= 0 ? 1.0f : std::min(8.0f, 1.0f + 0.12f * float(behind));
}

bool Session::step(std::unique_ptr<World>& w, std::vector<Ai>& ais) {
    if (state_ != State::Playing) return false;
    if (!host_ && !snapshot_.empty()) {
        std::unique_ptr<World> fresh;
        std::vector<Ai> minds;
        if (!unpackMatch(snapshot_, fresh, minds) || fresh->size() != size_) { end("Lost step with the host"); return false; }
        w = std::move(fresh);
        ais = std::move(minds);
        snapshot_.clear();
        resyncs_++;
    }
    if (w->now() % kTurnTicks == 0) {
        Turn t;
        if (host_) {
            for (Guest& g : guests_) {
                g.budget = std::min(g.budget + 24, kBurst);
                if (!g.wantSync || g.seat < 0) continue;
                g.wantSync = false;
                g.syncedAt = w->now();
                g.conn->send(Snapshot, packMatch(*w, ais));
                resyncs_++;
            }
            t.tick = w->now();
            t.cmds = std::move(pending_);
            t.drops = std::move(drops_);
            pending_.clear();
            drops_.clear();
            Writer out;
            ioTurn(out, t);
            broadcast(TurnIs, out.out);
        } else {
            // After running dry, let a couple of turns gather so play stays smooth.
            if (turns_.empty() || (buffering_ && turns_.size() < 3)) {
                buffering_ = true;
                if (stallSince_ <= 0) stallSince_ = netSeconds();
                return false;
            }
            buffering_ = false;
            stallSince_ = 0;
            t = std::move(turns_.front());
            turns_.pop_front();
            if (t.tick != w->now()) { end("Lost step with the host"); return false; }
        }
        apply(t, *w, ais);
    }
    for (Ai& a : ais) a.think(*w);
    w->tick();
    if (w->now() % kCheckTicks == 0) {
        int64_t tick = w->now();
        uint64_t hash = w->hash();
        if (host_) {
            hashes_[tick] = hash;
            while (hashes_.size() > 40) hashes_.erase(hashes_.begin());
        } else {
            Writer out;
            io(out, tick); io(out, hash);
            link_.send(Check, out.out);
        }
    }
    return true;
}

}  // namespace fen
