// Batched 2D drawing. Everything goes through one texture (a font atlas with a white
// texel), so a whole frame is usually a handful of draw calls.
#pragma once
#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace fen {

struct P { float x = 0, y = 0; };
inline P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
inline P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
inline P operator*(P a, float s) { return {a.x * s, a.y * s}; }
inline P mix(P a, P b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

struct Color {
    float r = 0, g = 0, b = 0, a = 1;
    static constexpr Color hex(uint32_t v, float a = 1) {
        return {float(v >> 16 & 255) / 255.0f, float(v >> 8 & 255) / 255.0f, float(v & 255) / 255.0f, a};
    }
    constexpr Color lit(float k) const { return {r * k, g * k, b * k, a}; }
    constexpr Color fade(float k) const { return {r, g, b, a * k}; }
};
inline Color mix(Color a, Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(P p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
};

enum class Font { Title, Head, Body, Small, Number, Count };
enum class Align { Left, Center, Right };

struct Glyph { float u0 = 0, v0 = 0, u1 = 0, v1 = 0, w = 0, h = 0, ox = 0, oy = 0, advance = 0; };
struct FontFace { Glyph glyph[128]; float ascent = 0, line = 0; };

// Renders the glyphs of every face into an RGBA atlas (text.cpp).
struct Atlas {
    static constexpr int kSize = 1024;
    std::vector<uint8_t> alpha = std::vector<uint8_t>(size_t(kSize * kSize));
    FontFace face[int(Font::Count)];
    void bake(float density);
};

class Canvas {
public:
    bool init(SDL_Renderer* r, float density);
    void begin(Color clear);
    void flush();

    void tri(P a, P b, P c, Color col) { tri(a, b, c, col, col, col); }
    void tri(P a, P b, P c, Color ca, Color cb, Color cc);
    void quad(P a, P b, P c, P d, Color col) { tri(a, b, c, col); tri(a, c, d, col); }
    void quad(P a, P b, P c, P d, Color ca, Color cb, Color cc, Color cd) { tri(a, b, c, ca, cb, cc); tri(a, c, d, ca, cc, cd); }
    void rect(Box b, Color c) { quad({b.x, b.y}, {b.x + b.w, b.y}, {b.x + b.w, b.y + b.h}, {b.x, b.y + b.h}, c); }
    void rectV(Box b, Color top, Color bottom);
    void frame(Box b, float w, Color c);
    void line(P a, P b, float w, Color c);
    void ellipse(P c, float rx, float ry, Color col, int seg = 14);
    void ellipse(P c, float rx, float ry, Color inner, Color outer, int seg = 14);
    void ring(P c, float rx, float ry, float w, Color col, int seg = 28);
    void poly(const P* p, int n, Color c) { for (int i = 2; i < n; i++) tri(p[0], p[i - 1], p[i], c); }
    // Parallel strokes across a quad (a-b is one side, d-c the other): woodcut shading.
    void hatch(P a, P b, P c, P d, int n, float w, Color col);

    float textWidth(const std::string& s, Font f) const;
    float lineHeight(Font f) const { return atlas_.face[int(f)].line; }
    // y is the top of the line. Returns the width drawn.
    float text(const std::string& s, float x, float y, Font f, Color c, Align a = Align::Left);
    // Wraps to a width; returns the height used.
    float paragraph(const std::string& s, float x, float y, float width, Font f, Color c);

    void clip(Box b);
    void unclip();
    int triangles() const { return tris_; }

private:
    void vert(P p, Color c, float u, float v) { v_.push_back({{p.x, p.y}, {c.r, c.g, c.b, c.a}, {u, v}}); }
    SDL_Renderer* r_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    Atlas atlas_;
    std::vector<SDL_Vertex> v_;
    int tris_ = 0;
};

}  // namespace fen
