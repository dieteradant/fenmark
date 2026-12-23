// Draws the app icon with the game's own art: icon OUT.png (2048x2048, transparent margin).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/art.h"

using namespace fen;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const int n = 2048;
    SDL_Surface* s = SDL_CreateSurface(n, n, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = s ? SDL_CreateSoftwareRenderer(s) : nullptr;
    Canvas c;
    if (!r || !c.init(r, 1)) { std::fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    c.begin(Color::hex(0x16181A));
    const float f = float(n), mid = f * 0.60f;
    c.rectV({0, 0, f, mid}, Color::hex(0xE9A85C), Color::hex(0xF6DDA0));
    c.ellipse({f * 0.70f, mid - f * 0.17f}, f * 0.105f, f * 0.105f, Color::hex(0xFFF3CF), Color::hex(0xFBE6B0), 64);
    c.rectV({0, mid, f, f - mid}, Color::hex(0x5F9A97), Color::hex(0x274C54));
    for (int i = 0; i < 16; i++) {  // ripples
        float y = mid + f * (0.03f + 0.022f * float(i)), x = f * std::fmod(0.17f + 0.37f * float(i), 0.9f), w = f * (0.05f + 0.006f * float(i));
        c.line({x, y}, {x + w, y}, f * 0.004f, Color::hex(0xD5EAE2, 0.5f));
    }
    c.ellipse({f * 0.5f, f * 0.67f}, f * 0.40f, f * 0.155f, Color::hex(0x98A358), Color::hex(0x6E7A4B), 72);
    float k = f / 2048 * 6.0f;
    art::building(c, {f * 0.5f, f * 0.445f, k}, Kind::Moothall, 1, art::team(1), 1, 0.4f);
    for (int i = 0; i < 4; i++) {
        art::reeds(c, {f * (0.13f + 0.055f * float(i)), f * (0.83f + 0.02f * float(i % 2))}, k * 1.25f, uint8_t(40 + i * 37), 1, 0.4f, 1);
        art::reeds(c, {f * (0.72f + 0.055f * float(i)), f * (0.84f - 0.02f * float(i % 2))}, k * 1.25f, uint8_t(61 + i * 29), 1, -0.3f, 1);
    }
    c.flush();
    SDL_RenderPresent(r);
    // Rounded square, with the usual margin.
    const float half = f * 0.4023f, round = f * 0.181f;
    for (int y = 0; y < n; y++) {
        auto* px = static_cast<Uint8*>(s->pixels) + y * s->pitch;
        for (int x = 0; x < n; x++) {
            float dx = std::max(std::abs(float(x) + 0.5f - f / 2) - half + round, 0.0f), dy = std::max(std::abs(float(y) + 0.5f - f / 2) - half + round, 0.0f);
            px[x * 4 + 3] = Uint8(255 * std::clamp(round - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f));
        }
    }
    return SDL_SavePNG(s, argv[1]) ? 0 : 1;
}
