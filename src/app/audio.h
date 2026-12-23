// All sound is synthesised: short effects plus a quiet generative tune.
#pragma once
#include <SDL3/SDL.h>

#include <vector>

namespace fen {

enum class Sfx { Click, Order, Chop, Dig, Hammer, Sling, Hit, Fire, Boom, Death, Built, Trained, Alert, Tide, Deny, Win, Lose };

class Audio {
public:
    bool init();
    void quit();
    void play(Sfx s, float volume = 1, float pan = 0);
    bool sound = true, music = true;

private:
    struct Voice { Sfx s; float vol, pan; double t; uint32_t noise; float lp; };
    struct Pluck { std::vector<float> ring; size_t at; float vol, pan; int left; };
    static void SDLCALL feed(void* self, SDL_AudioStream* st, int more, int total);
    void render(float* out, int frames);
    float sample(Voice& v, bool& done);
    void composeStep();
    SDL_AudioStream* stream_ = nullptr;
    std::vector<Voice> voices_;
    std::vector<Pluck> plucks_;
    double untilNote_ = 1.5;
    int degree_ = 4, step_ = 0;
    uint32_t seed_ = 12345;
    float rnd() { seed_ = seed_ * 1664525u + 1013904223u; return float(seed_ >> 8) / float(1 << 24); }
};

}  // namespace fen
