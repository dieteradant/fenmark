// Multiplayer over real loopback sockets, without graphics. Run with a test name, or
// nothing for all of them.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <thread>

#include "net/session.h"
#include "sim/save.h"

using namespace fen;

static int failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { failures++; std::printf("  FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

struct Seat {
    std::unique_ptr<Session> net;
    std::unique_ptr<World> w;
    std::vector<Ai> ais;
    Rng rng;
    bool step() {
        bool ok = w && net->step(w, ais);
        if (ok) w->events.clear();
        return ok;
    }
};

// Polls everyone until something holds, for at most a few seconds.
static bool until(std::vector<Seat>& s, const std::function<bool()>& done, double limit = 8) {
    double t0 = netSeconds();
    while (!done()) {
        for (Seat& x : s) if (x.net) x.net->poll();
        if (netSeconds() - t0 > limit) return false;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    return true;
}

static std::vector<Seat> table(int people, int computers, uint64_t seed) {
    std::vector<Seat> s(static_cast<size_t>(people));
    const char* why = nullptr;
    s[0].net = Session::host("Ann", 0, why);
    CHECK(s[0].net);
    for (int i = 1; i < people; i++) {
        s[size_t(i)].net = Session::join("127.0.0.1:" + std::to_string(s[0].net->port()), "Bo", why);
        CHECK(s[size_t(i)].net);
        CHECK(until(s, [&] { return s[size_t(i)].net->state() == Session::State::Lobby; }));
    }
    s[0].net->configure(computers, 1);
    CHECK(s[0].net->begin(seed));
    CHECK(until(s, [&] {
        bool all = true;
        for (Seat& x : s) { x.net->takeStart(x.w, x.ais); all &= x.w != nullptr; }
        return all;
    }));
    if (failures) { std::printf("could not set up the match: %s\n", s.back().net->ending().c_str()); std::exit(1); }
    for (size_t i = 0; i < s.size(); i++) s[i].rng = Rng(i + 5);
    return s;
}

// A person who clicks a lot: sensible orders and nonsense alike.
static void fidget(Seat& s) {
    if (s.rng.next() % 12) return;
    int me = s.net->seat();
    World& w = *s.w;
    Command c;
    for (EntityId id : w.active())
        if (const Entity* e = w.get(id); e && e->owner == me && s.rng.next() % 3 == 0) c.units.push_back(id);
    c.type = Cmd(s.rng.next() % 13);
    if (c.type == Cmd::Destroy) return;
    c.pos = {s.rng.unit() * float(w.size()), s.rng.unit() * float(w.size())};
    c.pos2 = c.pos + Vec2{4, 2};
    c.arg = int(s.rng.next() % 20);
    if (c.type == Cmd::Gather) c.arg = std::max(0, w.nearestRes(w.player(me).start, Res(s.rng.next() % 4), 20, me));
    if (c.type == Cmd::Build) {
        c.arg = int(Kind::Cottage) + int(s.rng.next() % 5);
        c.pos = w.player(me).start + Vec2{s.rng.unit() * 16 - 8, s.rng.unit() * 16 - 8};
    }
    if (c.type == Cmd::Train) c.arg = int(s.rng.next() % 3);
    s.net->command(c);
}

static void run(std::vector<Seat>& s, int ticks, const std::function<void(int)>& each = {}) {
    int64_t goal = s[0].w->now() + ticks;
    double t0 = netSeconds();
    while (netSeconds() - t0 < 60) {
        bool all = true;
        for (size_t i = 0; i < s.size(); i++) {
            Seat& x = s[i];
            if (!x.net) continue;
            x.net->poll();
            if (x.net->state() != Session::State::Playing) continue;
            int n = i == 0 ? 1 : 12;  // guests may catch up
            while (n-- > 0 && x.w->now() < goal && x.step()) {
                fidget(x);
                if (i == 0 && each) each(int(x.w->now()));
            }
            // The last turns sit in a guest's buffer until later ones arrive, so allow for that.
            all &= x.w->now() >= goal - (i ? 8 : 0);
        }
        if (all) return;
    }
    CHECK(!"timed out");
}

// Compares every copy byte for byte at the same tick.
static void agree(std::vector<Seat>& s) {
    // Turns are whole: stop the host between two, or a guest may rightly be a tick past it.
    while (s[0].w->now() % kTurnTicks) s[0].step();
    int64_t goal = s[0].w->now();
    // The host runs on so that guests receive enough turns to reach the goal.
    std::vector<uint8_t> want = packMatch(*s[0].w, s[0].ais);
    std::vector<char> ok(s.size());
    double t0 = netSeconds();
    while (netSeconds() - t0 < 8) {
        bool all = true;
        if (s[0].w->now() < goal + 40) s[0].step();
        for (size_t i = 0; i < s.size(); i++) {
            if (!s[i].net) continue;
            s[i].net->poll();
            if (i == 0) continue;
            while (s[i].w->now() < goal && s[i].step()) {}
            if (s[i].w->now() == goal && !ok[i]) { ok[i] = 1; CHECK(packMatch(*s[i].w, s[i].ais) == want); }
            all &= ok[i] != 0;
        }
        if (all) return;
    }
    std::printf("  goal %lld host %lld", (long long)goal, (long long)s[0].w->now());
    for (Seat& x : s) if (x.net) std::printf(" | tick %lld state %d", (long long)x.w->now(), int(x.net->state()));
    std::printf("\n");
    CHECK(!"guests never caught up");
}

static void lockstep() {
    auto s = table(3, 1, 71);
    CHECK(s[1].net->names()[2] == "Bo 2");
    CHECK(s[2].net->seat() == 2);
    run(s, 5 * 60 * kTicksPerSecond);
    agree(s);
    CHECK(s[0].net->resyncs() == 0);
    s[1].net->chat("  hello\x01 there ");
    CHECK(until(s, [&] { return !s[2].net->notes.empty(); }));
    CHECK(s[2].net->notes.back().text == "hello there" && s[2].net->notes.back().seat == 1);
}

// A guest's order takes effect, for that guest only, on every copy.
static void orders() {
    auto s = table(2, 0, 75);
    World& w = *s[1].w;
    Command c;
    c.type = Cmd::Gather;
    for (EntityId id : w.active())
        if (const Entity* e = w.get(id); e && e->owner == 1 && e->kind == Kind::Fenner) c.units.push_back(id);
    CHECK(c.units.size() == 5);
    c.arg = w.nearestRes(w.player(1).start, Res::Timber, 30, 1);
    s[1].net->command(c);
    // Nothing paces this host, so the order may arrive late in match time. It must still
    // arrive: play on until it shows, and fail if it never does.
    int mine = 0, theirs = 0, arrived = -1;
    double t0 = netSeconds();
    while (mine == 0 && netSeconds() - t0 < 20) {
        for (Seat& x : s) { x.net->poll(); for (int n = 0; n < 4 && (&x != &s[0] || !n); n++) x.step(); }
        if (const Entity* e = s[0].w->get(c.units[0]); arrived < 0 && e && e->order == Order::Gather) arrived = int(s[0].w->now());
        mine = theirs = 0;
        for (size_t r = 0; r < 4; r++) { mine += int(s[0].w->player(1).gathered[r]); theirs += int(s[0].w->player(0).gathered[r]); }
    }
    std::printf("  order took effect at tick %d\n", arrived);
    std::printf("  guest gathered %d, idle host %d\n", mine, theirs);
    CHECK(mine > 0 && theirs == 0);
    agree(s);
}

static void dropout() {
    auto s = table(3, 0, 72);
    run(s, 60 * kTicksPerSecond);
    s[1].net.reset();
    run(s, 120 * kTicksPerSecond);
    agree(s);
    CHECK(s[0].ais.size() == 1 && s[0].ais[0].player() == 1);
    CHECK(s[0].w->player(1).pop > 5);  // the computer is getting on with it
    // The host leaving is reported to those who remain.
    s[0].net.reset();
    CHECK(until(s, [&] { return s[2].net->state() == Session::State::Ended; }));
    CHECK(s[2].net->ending() == "The host left");
}

static void drift() {
    auto s = table(2, 1, 73);
    run(s, 30 * kTicksPerSecond);
    s[1].w->player(0).res[1] += 7;  // as if this copy had computed something differently
    run(s, 30 * kTicksPerSecond);
    CHECK(s[1].net->resyncs() == 1);
    agree(s);
}

static void strangers() {
    std::vector<Seat> s(1);
    const char* why = nullptr;
    s[0].net = Session::host("Ann", 0, why);
    std::string at = "127.0.0.1:" + std::to_string(s[0].net->port());
    Rng rng(3);
    // Noise before saying hello, a wrong version, and an absurd length.
    std::vector<std::unique_ptr<Conn>> raw;
    for (int i = 0; i < 9; i++) {
        raw.push_back(std::make_unique<Conn>());
        CHECK(!raw.back()->dial(at));
        std::vector<uint8_t> junk(size_t(i * 90 + 1));
        for (uint8_t& b : junk) b = uint8_t(rng.next());
        raw.back()->send(uint8_t(i % 3 ? i : 1), junk);
    }
    CHECK(until(s, [&] {
        bool gone = true;
        for (auto& c : raw) { std::vector<Msg> in; c->pump(in, 4096); gone &= c->dead(); }
        return gone;
    }));
    CHECK(s[0].net->lobby().people.size() == 1);

    // A seated guest sending garbage orders cannot crash the match or act for others.
    auto t = table(2, 0, 74);
    for (int k = 0; k < 400; k++) {
        Command c;
        c.type = Cmd(rng.next() % 20);
        c.player = 0;
        for (int i = 0; i < int(rng.next() % 9); i++) c.units.push_back(rng.next() % 2 ? t[0].w->active()[rng.next() % t[0].w->active().size()] : rng.next());
        c.pos = {rng.next() % 5 ? (rng.unit() - 0.5f) * 1e9f : NAN, (rng.unit() - 0.5f) * 400};
        c.pos2 = {(rng.unit() - 0.5f) * 1e30f, rng.unit() * 90};
        c.target = rng.next() % 2 ? t[0].w->active()[rng.next() % t[0].w->active().size()] : rng.next();
        c.arg = rng.next() % 2 ? int(rng.next()) : int(rng.next() % 30) - 5;
        t[1].net->command(c);
        for (Seat& x : t) { x.net->poll(); x.step(); }
    }
    CHECK(t[0].w->count(0, Kind::Moothall) == 1 && t[0].w->player(0).pop == 5);
    agree(t);
}

// A hostile host: valid opening, then nonsense. The guest must stop cleanly, never crash.
static void hostileHost() {
    Rng rng(11);
    for (int round = 0; round < 24; round++) {
        Listener door;
        CHECK(door.open(0));
        const char* why = nullptr;
        auto guest = Session::join("127.0.0.1:" + std::to_string(door.port()), "Bo", why);
        CHECK(guest);
        int fd = -1;
        for (double t0 = netSeconds(); fd < 0 && netSeconds() - t0 < 5;) { guest->poll(); fd = door.accept(); }
        CHECK(fd >= 0);
        if (fd < 0) return;
        Conn host(fd);
        World w({uint64_t(round + 1), 2, 0});
        std::vector<Ai> none;
        Writer start;
        int seat = 1, humans = 2;
        std::vector<std::string> names = {"Ann", "Bo"};
        auto match = packMatch(w, none);
        io(start, seat); io(start, humans); io(start, names); io(start, match);
        if (round % 4 == 1) for (int i = 0; i < 6; i++) start.out[rng.next() % start.out.size()] = uint8_t(rng.next());
        host.send(19, start.out);
        std::unique_ptr<World> mine;
        std::vector<Ai> ais;
        for (int k = 0; k < 60; k++) {
            Writer turn;
            int64_t tick = k * kTurnTicks;
            uint32_t n = 1, units = 2, idA = rng.next(), idB = w.active()[0];
            io(turn, tick); io(turn, n);
            Cmd type = Cmd(rng.next() % 16);
            int player = round % 2 ? int(rng.next() % 2) : int(rng.next() % 9) - 4, arg = int(rng.next());
            Vec2 p{rng.next() % 6 ? rng.unit() * 90 : NAN, rng.unit() * 1e20f};
            uint32_t none32 = 0;
            io(turn, type); io(turn, player); io(turn, units); io(turn, idA); io(turn, idB);
            io(turn, p); io(turn, p); io(turn, idA); io(turn, arg); io(turn, none32);
            if (round % 3 == 2) turn.out.resize(rng.next() % turn.out.size());
            host.send(20, turn.out);
            if (k == 30 && round % 4 == 3) { auto bad = match; for (int i = 0; i < 9; i++) bad[rng.next() % bad.size()] = uint8_t(rng.next()); host.send(21, bad); }
            std::vector<Msg> in;
            host.pump(in, 1 << 20);
            guest->poll();
            guest->takeStart(mine, ais);
            for (int i = 0; i < 4 && mine && guest->step(mine, ais); i++) mine->events.clear();
        }
        double t0 = netSeconds();
        while (netSeconds() - t0 < 0.05) { guest->poll(); guest->takeStart(mine, ais); while (mine && guest->step(mine, ais)) mine->events.clear(); }
        if (round % 2 == 0) CHECK(guest->state() == Session::State::Ended);
    }
}

static void refusals() {
    std::vector<Seat> s(6);
    const char* why = nullptr;
    s[0].net = Session::host("Ann", 0, why);
    std::string at = "127.0.0.1:" + std::to_string(s[0].net->port());
    s[0].net->configure(3, 2);
    for (size_t i = 1; i < 5; i++) {
        s[i].net = Session::join(at, "Guest", why);
        CHECK(until(s, [&] { return s[i].net->state() != Session::State::Connecting; }));
    }
    CHECK(s[4].net->state() == Session::State::Ended && s[4].net->ending() == "That match is full");
    CHECK(s[0].net->lobby().computers == 0);  // people take computers' seats
    s[2].net.reset();
    CHECK(until(s, [&] { return s[3].net->lobby().people.size() == 3; }));
    CHECK(s[3].net->seat() == 2);
    CHECK(s[0].net->begin(5));
    s[5].net = Session::join(at, "Late", why);
    CHECK(until(s, [&] { return s[5].net->state() == Session::State::Ended; }));
    CHECK(s[5].net->ending() == "That match has already started");
    CHECK(!Session::join("", "x", why) && why);
    s[4].net = Session::join("127.0.0.1:1", "x", why);
    CHECK(!s[4].net || until(s, [&] { return s[4].net->state() == Session::State::Ended; }));
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);  // keep what was printed if a test crashes
    struct { const char* name; void (*fn)(); } tests[] = {
        {"lockstep", lockstep}, {"orders", orders}, {"dropout", dropout}, {"drift", drift}, {"strangers", strangers}, {"refusals", refusals}, {"hostile", hostileHost}};
    int ran = 0;
    for (auto& t : tests) {
        if (argc > 1 && std::strcmp(argv[1], t.name)) continue;
        int before = failures;
        t.fn();
        std::printf("%s: %s\n", t.name, failures == before ? "ok" : "FAILED");
        ran++;
    }
    return !ran || failures;
}
