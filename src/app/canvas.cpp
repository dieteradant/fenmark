#include "canvas.h"

#include <algorithm>
#include <cmath>

namespace fen {

static constexpr float kWhite = 1.5f / Atlas::kSize;

bool Canvas::init(SDL_Renderer* r, float density) {
    r_ = r;
    atlas_ = Atlas{};
    atlas_.bake(density);
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 3; x++) atlas_.alpha[size_t(y * Atlas::kSize + x)] = 255;
    std::vector<uint8_t> px(atlas_.alpha.size() * 4, 255);
    for (size_t i = 0; i < atlas_.alpha.size(); i++) px[i * 4 + 3] = atlas_.alpha[i];
    if (tex_) SDL_DestroyTexture(tex_);
    tex_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, Atlas::kSize, Atlas::kSize);
    if (!tex_) return false;
    SDL_UpdateTexture(tex_, nullptr, px.data(), Atlas::kSize * 4);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_LINEAR);
    return true;
}

void Canvas::begin(Color c) {
    tris_ = 0;
    SDL_SetRenderDrawColorFloat(r_, c.r, c.g, c.b, 1);
    SDL_RenderClear(r_);
}

void Canvas::flush() {
    if (v_.empty()) return;
    tris_ += int(v_.size() / 3);
    SDL_RenderGeometry(r_, tex_, v_.data(), int(v_.size()), nullptr, 0);
    v_.clear();
}

void Canvas::clip(Box b) {
    flush();
    SDL_Rect r{int(b.x), int(b.y), int(b.w), int(b.h)};
    SDL_SetRenderClipRect(r_, &r);
}
void Canvas::unclip() {
    flush();
    SDL_SetRenderClipRect(r_, nullptr);
}

void Canvas::tri(P a, P b, P c, Color ca, Color cb, Color cc) {
    vert(a, ca, kWhite, kWhite);
    vert(b, cb, kWhite, kWhite);
    vert(c, cc, kWhite, kWhite);
}

void Canvas::rectV(Box b, Color t, Color o) {
    quad({b.x, b.y}, {b.x + b.w, b.y}, {b.x + b.w, b.y + b.h}, {b.x, b.y + b.h}, t, t, o, o);
}

void Canvas::frame(Box b, float w, Color c) {
    rect({b.x, b.y, b.w, w}, c);
    rect({b.x, b.y + b.h - w, b.w, w}, c);
    rect({b.x, b.y + w, w, b.h - 2 * w}, c);
    rect({b.x + b.w - w, b.y + w, w, b.h - 2 * w}, c);
}

void Canvas::line(P a, P b, float w, Color c) {
    P d = b - a;
    float l = std::sqrt(d.x * d.x + d.y * d.y);
    if (l < 0.001f) return;
    P n{-d.y / l * w * 0.5f, d.x / l * w * 0.5f};
    quad(a + n, b + n, b - n, a - n, c);
}

void Canvas::ellipse(P c, float rx, float ry, Color in, Color out, int seg) {
    P last{c.x + rx, c.y};
    for (int i = 1; i <= seg; i++) {
        float a = 6.2831853f * float(i) / float(seg);
        P p{c.x + std::cos(a) * rx, c.y + std::sin(a) * ry};
        tri(c, last, p, in, out, out);
        last = p;
    }
}
void Canvas::ellipse(P c, float rx, float ry, Color col, int seg) { ellipse(c, rx, ry, col, col, seg); }

void Canvas::ring(P c, float rx, float ry, float w, Color col, int seg) {
    P last{c.x + rx, c.y};
    for (int i = 1; i <= seg; i++) {
        float a = 6.2831853f * float(i) / float(seg);
        P p{c.x + std::cos(a) * rx, c.y + std::sin(a) * ry};
        line(last, p, w, col);
        last = p;
    }
}

void Canvas::hatch(P a, P b, P c, P d, int n, float w, Color col) {
    for (int i = 1; i <= n; i++) {
        float t = float(i) / float(n + 1);
        line(mix(a, b, t), mix(d, c, t), w, col);
    }
}

float Canvas::textWidth(const std::string& s, Font f) const {
    float w = 0;
    for (char ch : s) w += atlas_.face[int(f)].glyph[ch & 127].advance;
    return w;
}

float Canvas::text(const std::string& s, float x, float y, Font f, Color c, Align al) {
    const FontFace& ff = atlas_.face[int(f)];
    float w = textWidth(s, f);
    if (al == Align::Center) x -= w * 0.5f;
    if (al == Align::Right) x -= w;
    float pen = x;
    for (char ch : s) {
        const Glyph& g = ff.glyph[ch & 127];
        if (g.w > 0) {
            float x0 = pen + g.ox, y0 = y + g.oy, x1 = x0 + g.w, y1 = y0 + g.h;
            vert({x0, y0}, c, g.u0, g.v0); vert({x1, y0}, c, g.u1, g.v0); vert({x1, y1}, c, g.u1, g.v1);
            vert({x0, y0}, c, g.u0, g.v0); vert({x1, y1}, c, g.u1, g.v1); vert({x0, y1}, c, g.u0, g.v1);
        }
        pen += g.advance;
    }
    return w;
}

float Canvas::paragraph(const std::string& s, float x, float y, float width, Font f, Color c) {
    float top = y;
    std::string lineText;
    size_t i = 0;
    while (i <= s.size()) {
        size_t e = std::min(s.find(' ', i), s.size());
        std::string word = s.substr(i, e - i);
        std::string next = lineText.empty() ? word : lineText + " " + word;
        if (!lineText.empty() && textWidth(next, f) > width) {
            text(lineText, x, y, f, c);
            y += lineHeight(f);
            lineText = word;
        } else lineText = next;
        i = e + 1;
    }
    if (!lineText.empty()) { text(lineText, x, y, f, c); y += lineHeight(f); }
    return y - top;
}

}  // namespace fen
