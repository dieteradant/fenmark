#include "audio.h"

#include <algorithm>
#include <cmath>

namespace fen {

static constexpr int kRate = 44100;
static constexpr float kTau = 6.2831853f;

bool Audio::init() {
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kRate};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, this);
    if (!stream_) return false;
    SDL_ResumeAudioStreamDevice(stream_);
    return true;
}

void Audio::quit() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
}

void Audio::play(Sfx s, float vol, float pan) {
    if (!stream_ || !sound || vol < 0.02f) return;
    SDL_LockAudioStream(stream_);
    int same = 0;
    for (const Voice& v : voices_) same += v.s == s && v.t < 0.05;
    if (same < 2 && voices_.size() < 28) voices_.push_back({s, vol, std::clamp(pan, -0.8f, 0.8f), 0, uint32_t(voices_.size() * 77 + 991), 0});
    SDL_UnlockAudioStream(stream_);
}

void SDLCALL Audio::feed(void* self, SDL_AudioStream* st, int more, int) {
    float buf[1024];
    int frames = more / int(sizeof(float) * 2);
    while (frames > 0) {
        int n = std::min(frames, 512);
        static_cast<Audio*>(self)->render(buf, n);
        SDL_PutAudioStreamData(st, buf, n * int(sizeof(float)) * 2);
        frames -= n;
    }
}

float Audio::sample(Voice& v, bool& done) {
    float t = float(v.t);
    v.noise = v.noise * 1664525u + 1013904223u;
    float n = float(v.noise >> 8) / float(1 << 23) - 1.0f;
    auto env = [&](float d) { return std::exp(-t / d); };
    auto tone = [&](float f) { return std::sin(kTau * f * t); };
    auto low = [&](float k) { v.lp += (n - v.lp) * k; return v.lp; };
    float life = 0.3f, y = 0;
    switch (v.s) {
        case Sfx::Click: life = 0.06f; y = tone(720) * env(0.012f) * 0.35f; break;
        case Sfx::Order: life = 0.14f; y = (tone(330) + 0.5f * tone(495)) * env(0.035f) * 0.28f; break;
        case Sfx::Chop: life = 0.16f; y = low(0.35f) * env(0.018f) * 0.9f + tone(190 - 300 * t) * env(0.03f) * 0.4f; break;
        case Sfx::Dig: life = 0.18f; y = low(0.12f) * env(0.05f) * 0.9f; break;
        case Sfx::Hammer: life = 0.16f; y = tone(860) * env(0.014f) * 0.2f + low(0.4f) * env(0.012f) * 0.6f + tone(240) * env(0.03f) * 0.3f; break;
        case Sfx::Sling: life = 0.2f; y = low(0.5f) * std::sin(std::min(1.0f, t / 0.12f) * 3.1416f) * env(0.08f) * 0.45f; break;
        case Sfx::Hit: life = 0.14f; y = low(0.6f) * env(0.014f) * 0.5f + tone(1250) * env(0.02f) * 0.10f + tone(140) * env(0.03f) * 0.4f; break;
        case Sfx::Fire: life = 0.5f; y = low(0.07f) * env(0.16f) * 1.3f; break;
        case Sfx::Boom: life = 1.3f; y = low(0.05f) * env(0.35f) * 1.8f + tone(70 - 25 * t) * env(0.22f) * 0.5f; break;
        case Sfx::Death: life = 0.3f; y = std::sin(kTau * (210 * t - 180 * t * t)) * env(0.09f) * 0.35f + low(0.15f) * env(0.06f) * 0.4f; break;
        case Sfx::Built: life = 0.9f; y = (tone(392) * env(0.16f) + (t > 0.14f ? std::sin(kTau * 587 * (t - 0.14f)) * std::exp(-(t - 0.14f) / 0.22f) : 0)) * 0.26f; break;
        case Sfx::Trained: life = 0.4f; y = (tone(294) + 0.6f * tone(441)) * env(0.09f) * 0.24f; break;
        case Sfx::Alert: life = 1.0f; y = std::sin(kTau * (std::fmod(t, 0.32f) < 0.16f ? 466.0f : 349.0f) * t) * std::min(1.0f, t * 40) * env(0.4f) * 0.32f; break;
        case Sfx::Tide: life = 3.0f; {
            float a = std::min(1.0f, t / 0.4f) * std::min(1.0f, (3.0f - t) / 1.2f);
            float f = 98 * (1 + 0.004f * std::sin(kTau * 4.5f * t));
            for (int h = 1; h <= 5; h++) y += std::sin(kTau * f * h * t) / float(h * h);
            y = y * a * 0.28f + low(0.03f) * a * 0.8f;
        } break;
        case Sfx::Deny: life = 0.2f; y = (tone(150) + 0.6f * tone(159)) * env(0.05f) * 0.4f; break;
        case Sfx::Win: case Sfx::Lose: life = 2.6f; {
            static const float up[4] = {294, 392, 440, 587}, down[4] = {294, 262, 220, 147};
            const float* seq = v.s == Sfx::Win ? up : down;
            for (int i = 0; i < 4; i++) {
                float u = t - 0.3f * i;
                if (u > 0) y += (std::sin(kTau * seq[i] * u) + 0.4f * std::sin(kTau * seq[i] * 2 * u)) * std::exp(-u / 0.6f) * 0.2f;
            }
        } break;
    }
    done = t > life;
    return y * std::min(1.0f, (life - t) * 60);
}

// A wandering line on a Dorian scale: mostly steps, sometimes a leap, resting often.
void Audio::composeStep() {
    static const int scale[7] = {0, 2, 3, 5, 7, 9, 10};
    auto pluck = [&](int deg, float vol, float pan) {
        int oct = deg >= 0 ? deg / 7 : -((6 - deg) / 7);
        int semis = scale[((deg % 7) + 7) % 7] + 12 * oct;
        float f = 146.83f * std::pow(2.0f, float(semis) / 12);
        Pluck p{std::vector<float>(size_t(kRate / f)), 0, vol, pan, kRate * 4};
        float last = 0;
        for (float& s : p.ring) s = last = last * 0.55f + (rnd() * 2 - 1) * 0.45f;
        plucks_.push_back(std::move(p));
    };
    if (step_ % 8 == 0) pluck(step_ % 32 < 16 ? -7 : (step_ % 32 < 24 ? -4 : -3), 0.5f, -0.2f);
    if (rnd() < 0.62f) {
        degree_ += rnd() < 0.75f ? (rnd() < 0.5f ? 1 : -1) : (rnd() < 0.5f ? 3 : -2);
        degree_ = std::clamp(degree_, 0, 11);
        if (step_ % 32 == 28) degree_ = 7;
        pluck(degree_, 0.34f, 0.25f);
    }
    step_++;
    untilNote_ += step_ % 32 == 0 ? 2.6 : 0.46;
}

void Audio::render(float* out, int frames) {
    for (int i = 0; i < frames; i++) {
        float l = 0, r = 0;
        for (size_t k = 0; k < voices_.size();) {
            Voice& v = voices_[k];
            bool done = false;
            float y = sample(v, done) * v.vol;
            l += y * (1 - std::max(0.0f, v.pan));
            r += y * (1 + std::min(0.0f, v.pan));
            v.t += 1.0 / kRate;
            if (done) { voices_[k] = voices_.back(); voices_.pop_back(); }
            else k++;
        }
        if (music) {
            untilNote_ -= 1.0 / kRate;
            if (untilNote_ <= 0) composeStep();
        }
        for (size_t k = 0; k < plucks_.size();) {
            Pluck& p = plucks_[k];
            size_t nx = (p.at + 1) % p.ring.size();
            float y = p.ring[p.at];
            p.ring[p.at] = (p.ring[p.at] + p.ring[nx]) * 0.4985f;
            p.at = nx;
            y *= p.vol * (music ? 0.22f : 0.0f);
            l += y * (1 - std::max(0.0f, p.pan));
            r += y * (1 + std::min(0.0f, p.pan));
            if (--p.left <= 0) { std::swap(p, plucks_.back()); plucks_.pop_back(); }
            else k++;
        }
        out[i * 2] = std::tanh(l * 0.8f);
        out[i * 2 + 1] = std::tanh(r * 0.8f);
    }
}

}  // namespace fen
