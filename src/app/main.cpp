// Fenmark: a real-time strategy game of rival holds in a flooding fenland.
//
//   fenmark                              play
//   fenmark --match 2 fierce 42          skip the menu: rivals, skill, map seed
//   fenmark --chapter 3 fierce           go straight to a campaign chapter
//   fenmark --size 1280x800              window size
//   fenmark --saves dir                  keep saved games somewhere else
//   fenmark --host                       open a match for others to join
//   fenmark --join 192.168.1.20          join one (--name NAME, --port N)
//   fenmark --script file                drive the real UI from a file (see README)
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "game.h"

using namespace fen;

namespace {

// Feeds synthetic input through the same event path as a person's mouse and keyboard.
struct Script {
    std::vector<std::string> lines;
    size_t at = 0;
    int wait = 0;
    bool quit = false;
    double since = 0;
    std::string typed;

    static void mouse(Uint32 type, float x, float y, int button) {
        SDL_Event e{};
        e.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) { e.motion.x = x; e.motion.y = y; }
        else { e.button.x = x; e.button.y = y; e.button.button = Uint8(button); }
        SDL_PushEvent(&e);
    }
    static void click(P p, int button) {
        mouse(SDL_EVENT_MOUSE_MOTION, p.x, p.y, 0);
        mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, p.x, p.y, button);
        mouse(SDL_EVENT_MOUSE_BUTTON_UP, p.x, p.y, button);
    }

    void step(Game& g, SDL_Renderer* r) {
        if (wait > 0) { wait--; return; }
        if (at >= lines.size()) return;
        std::istringstream in(lines[at++]);
        std::string op;
        in >> op;
        if (op == "until") {  // until people N | until playing | until tick N | until over; gives up after 100 s
            std::string what;
            long long n = 0;
            in >> what >> n;
            Session* s = g.net();
            bool ok = what == "people" ? s && int(s->lobby().people.size()) >= n : what == "playing" ? s && s->state() == Session::State::Playing
                    : what == "found" ? g.foundCount() > 0 : what == "alone" ? !s : g.world()->now() >= n;
            if (since <= 0) since = netSeconds();
            if (!ok && netSeconds() - since < 100) { at--; return; }
            if (!ok) { std::printf("gave up waiting for %s\n", what.c_str()); quit = true; }
            since = 0;
            return;
        }
        if (op == "hashat") { long long n = 0; in >> n; g.printAt(n); return; }
        if (op == "type") {
            std::getline(in >> std::ws, typed);
            SDL_Event e{};
            e.type = SDL_EVENT_TEXT_INPUT;
            e.text.text = typed.c_str();
            SDL_PushEvent(&e);
            return;
        }
        float a = 0, b = 0, c = 0, d = 0;
        if (op == "wait") in >> wait;
        else if (op == "forward") { int n = 0; in >> n; g.fastForward(n); }
        else if (op == "click" || op == "rclick") { in >> a >> b; click({a, b}, op == "click" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT); }
        else if (op == "tile" || op == "rtile") {  // click at an offset, in tiles, from our hall
            in >> a >> b;
            click(g.screenOf(g.world()->player(g.me()).start + Vec2{a, b}), op == "tile" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT);
        } else if (op == "res" || op == "spot") {  // right-click nearest resource, or left-click a free building spot
            int k = 0;
            in >> k;
            World& w = *g.world();
            Vec2 s = w.player(g.me()).start;
            if (op == "res") {
                int t = w.nearestRes(s, Res(k), 25, g.me());
                if (t >= 0) click(g.screenOf({t % w.size() + 0.5f, t / w.size() + 0.5f}), SDL_BUTTON_RIGHT);
            } else {
                float half = def(Kind(k)).size * 0.5f;
                for (int ring = 4; ring < 12; ring++)
                    for (int y = -ring; y <= ring; y++)
                        for (int x = -ring; x <= ring; x++)
                            if (std::max(std::abs(x), std::abs(y)) == ring && !w.canPlace(g.me(), Kind(k), int(s.x) + x, int(s.y) + y)) {
                                P p = g.screenOf({s.x + x + half, s.y + y + half});
                                if (p.y < 60 || p.x < 20 || p.x > 1200) continue;
                                click(p, SDL_BUTTON_LEFT);
                                return;
                            }
            }
        } else if (op == "move") { in >> a >> b; mouse(SDL_EVENT_MOUSE_MOTION, a, b, 0); }
        else if (op == "drag") {
            in >> a >> b >> c >> d;
            mouse(SDL_EVENT_MOUSE_MOTION, a, b, 0);
            mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, a, b, SDL_BUTTON_LEFT);
            mouse(SDL_EVENT_MOUSE_MOTION, (a + c) / 2, (b + d) / 2, 0);
            mouse(SDL_EVENT_MOUSE_MOTION, c, d, 0);
            mouse(SDL_EVENT_MOUSE_BUTTON_UP, c, d, SDL_BUTTON_LEFT);
        } else if (op == "key") {
            std::string k;
            in >> k;
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.key = SDL_GetKeyFromName(k.c_str());
            SDL_PushEvent(&e);
            e.type = SDL_EVENT_KEY_UP;
            SDL_PushEvent(&e);
        } else if (op == "give") { for (int& v : g.world()->player(g.me()).res) v += 5000; }
        else if (op == "era") { int n = 0; in >> n; g.world()->player(g.me()).tech[0] = n > 0; g.world()->player(g.me()).tech[1] = n > 1; }
        else if (op == "spawn") {
            int p = 0, k = 0, n = 0;
            in >> p >> k >> n >> a >> b;
            if (k < 0 || k >= int(Kind::Moothall) || p >= g.world()->playerCount()) { std::fprintf(stderr, "bad spawn\n"); quit = true; return; }
            for (int i = 0; i < n; i++) g.world()->spawnUnit(p, Kind(k), g.world()->player(g.me()).start + Vec2{a + float(i % 5) * 0.7f, b + float(i / 5) * 0.7f});
        } else if (op == "raise") {
            int p = 0, k = 0;
            in >> p >> k >> a >> b;
            if (k < int(Kind::Moothall) || k >= kKindCount || p >= g.world()->playerCount()) { std::fprintf(stderr, "bad raise\n"); quit = true; return; }
            Vec2 s = g.world()->player(g.me()).start;
            g.world()->spawnBuilding(p, Kind(k), int(s.x + a), int(s.y + b), true);
        } else if (op == "reveal") g.reveal(true);
        else if (op == "center") { in >> a >> b; g.centerOn(g.world()->player(g.me()).start + Vec2{a, b}); }
        else if (op == "zoom") { in >> a; g.setZoom(a); }
        else if (op == "aim") {  // how far, in pixels, the ground found under the pointer is from it
            float worst = 0;
            int on = 0;
            for (float y = 60; y < 640; y += 3)
                for (float x = 2; x < 1278; x += 3) {
                    Vec2 t = g.tileAt({x, y});
                    if (!g.world()->inMap(int(std::floor(t.x)), int(std::floor(t.y)))) continue;
                    P back = g.screenOf(t);
                    worst = std::max(worst, std::hypot(back.x - x, back.y - y));
                    on += g.world()->height(t) > 0;
                }
            std::printf("aim: worst error %.3f px, %d points on hills\n", double(worst), on);
        } else if (op == "print") {
            const World& w = *g.world();
            const Player& p = w.player(g.me());
            int busy = 0;
            for (EntityId id : w.active()) if (const Entity* e = w.get(id); e && e->owner == g.me() && e->order != Order::Idle) busy++;
            std::printf("hash %016llx ", static_cast<unsigned long long>(w.hash()));
            std::printf("t=%.0fs pop %d/%d era %d res %d %d %d %d selected %d busy %d kills %d losses %d", double(w.now()) / kTicksPerSecond, p.pop, p.popCap, p.era(),
                        p.res[0], p.res[1], p.res[2], p.res[3], int(g.selection().size()), busy, p.kills, p.losses);
            for (int k = int(Kind::Moothall); k < kKindCount; k++) if (int n = w.count(g.me(), Kind(k), false)) std::printf(" %s:%d", def(Kind(k)).name, n);
            std::printf("\n");
            std::fflush(stdout);
        } else if (op == "shot") {
            std::string path;
            in >> path;
            g.draw();
            if (SDL_Surface* s = SDL_RenderReadPixels(r, nullptr)) { SDL_SavePNG(s, path.c_str()); SDL_DestroySurface(s); }
        } else if (op == "chord") {  // a key with Ctrl held
            std::string k;
            in >> k;
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.key = SDL_GetKeyFromName(k.c_str());
            e.key.mod = SDL_KMOD_CTRL;
            SDL_PushEvent(&e);
        } else if (op == "quit") quit = true;
    }
};

}  // namespace

int main(int argc, char** argv) {
    int w = 1280, h = 800, rivals = 0, chapter = 0;
    uint64_t seed = 0;
    Skill skill = Skill::Steady;
    Script script;
    bool scripted = false;
    std::string saveDir, joinAt, name;
    bool hosting = false;
    int port = kMatchPort;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--size") && i + 1 < argc) std::sscanf(argv[++i], "%dx%d", &w, &h);
        else if (!std::strcmp(argv[i], "--match") && i + 3 < argc) {
            rivals = std::clamp(std::atoi(argv[i + 1]), 1, 3);
            skill = !std::strcmp(argv[i + 2], "gentle") ? Skill::Gentle : !std::strcmp(argv[i + 2], "fierce") ? Skill::Fierce : Skill::Steady;
            seed = std::strtoull(argv[i + 3], nullptr, 10);
            i += 3;
        } else if (!std::strcmp(argv[i], "--chapter") && i + 2 < argc) {
            chapter = std::clamp(std::atoi(argv[i + 1]), 1, Mission::kChapters);
            skill = !std::strcmp(argv[i + 2], "gentle") ? Skill::Gentle : !std::strcmp(argv[i + 2], "fierce") ? Skill::Fierce : Skill::Steady;
            i += 2;
        } else if (!std::strcmp(argv[i], "--saves") && i + 1 < argc) {
            saveDir = argv[++i];
            if (saveDir.empty() || saveDir.back() != '/') saveDir += '/';
        } else if (!std::strcmp(argv[i], "--host")) hosting = true;
        else if (!std::strcmp(argv[i], "--join") && i + 1 < argc) joinAt = argv[++i];
        else if (!std::strcmp(argv[i], "--name") && i + 1 < argc) name = argv[++i];
        else if (!std::strcmp(argv[i], "--port") && i + 1 < argc) port = std::clamp(std::atoi(argv[++i]), 1, 65535);
        else if (!std::strcmp(argv[i], "--script") && i + 1 < argc) {
            std::ifstream f(argv[++i]);
            if (!f) { std::fprintf(stderr, "cannot read %s\n", argv[i]); return 2; }
            for (std::string l; std::getline(f, l);) if (!l.empty() && l[0] != '#') script.lines.push_back(l);
            scripted = true;
        } else { std::fprintf(stderr, "usage: fenmark [--size WxH] [--match RIVALS gentle|steady|fierce SEED] [--chapter 1-6 gentle|steady|fierce] [--saves DIR] [--host | --join ADDRESS] [--name NAME] [--port N] [--script FILE]\n"); return 2; }
    }

    SDL_SetHint(SDL_HINT_MAC_CTRL_CLICK_EMULATE_RIGHT_CLICK, "1");
    SDL_SetAppMetadata("Fenmark", "1.4", "local.fenmark");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) { std::fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (scripted ? SDL_WINDOW_HIDDEN : 0);
    SDL_Window* win = SDL_CreateWindow("Fenmark", w, h, flags);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, nullptr) : nullptr;
    if (!ren) { std::fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(win, 1100, 680);
    SDL_SetRenderVSync(ren, scripted ? 0 : 1);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    float density = SDL_GetWindowPixelDensity(win);
    Canvas canvas;
    if (!canvas.init(ren, density)) { std::fprintf(stderr, "font atlas: %s\n", SDL_GetError()); return 1; }
    Audio audio;
    if (!scripted && !audio.init()) std::fprintf(stderr, "no sound: %s\n", SDL_GetError());

    Game game(canvas, audio);
    game.resize(float(w), float(h));
    // Scripted runs never touch the player's own saves unless given a folder.
    if (saveDir.empty() && !scripted)
        if (char* pref = SDL_GetPrefPath(nullptr, "Fenmark")) { saveDir = pref; SDL_free(pref); }
    game.useSaves(saveDir);
    game.usePort(uint16_t(port));
    game.useName(name);
    if (chapter) game.startChapter(chapter - 1, skill);
    else if (rivals) game.start(rivals, skill, seed);
    else game.toMenu();
    if (hosting) game.hostOnline();
    else if (!joinAt.empty()) game.joinOnline(joinAt);

    Uint64 last = SDL_GetPerformanceCounter();
    bool run = true;
    while (run) {
        if (scripted) script.step(game, ren);
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) run = false;
            else if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                float d = SDL_GetWindowPixelDensity(win);
                if (d != density) canvas.init(ren, density = d);
            }
            // A person moving the real mouse must not disturb a scripted run.
            if (scripted && e.type >= SDL_EVENT_MOUSE_MOTION && e.type <= SDL_EVENT_MOUSE_WHEEL && e.common.timestamp && e.motion.windowID) continue;
            game.event(e);
        }
        int lw = w, lh = h;
        SDL_GetWindowSize(win, &lw, &lh);
        game.resize(float(lw), float(lh));
        SDL_SetRenderScale(ren, density, density);
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = float(double(now - last) / double(SDL_GetPerformanceFrequency()));
        last = now;
        game.update(scripted ? 1.0f / 60 : dt);
        if (!scripted && game.typing() != SDL_TextInputActive(win)) game.typing() ? SDL_StartTextInput(win) : SDL_StopTextInput(win);
        // Out of sight there is nothing to draw, but an online match must keep its pace.
        if (!scripted && (SDL_GetWindowFlags(win) & (SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED))) SDL_Delay(8);
        else {
            game.draw();
            SDL_RenderPresent(ren);
        }
        if (game.wantsQuit() || script.quit) run = false;
        if (scripted && script.at >= script.lines.size() && script.wait <= 0) run = false;
    }
    game.autosave();
    audio.quit();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
