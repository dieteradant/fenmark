// Bakes the font atlas: CoreText on macOS, SDL's built-in bitmap font elsewhere.
#include <algorithm>
#include <cmath>

#include "canvas.h"

#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#endif

namespace fen {

namespace {
struct Spec { const char* family; float size; };
const Spec kSpecs[int(Font::Count)] = {
    {"Hoefler Text Black", 58}, {"Hoefler Text Black", 18}, {"Avenir Next Medium", 13.5f}, {"Avenir Next Medium", 11.5f}, {"Avenir Next Demi Bold", 15},
};
}

#ifdef __APPLE__
void Atlas::bake(float density) {
    CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
    CGContextRef ctx = CGBitmapContextCreate(alpha.data(), kSize, kSize, 8, kSize, gray, kCGImageAlphaNone);
    CGColorSpaceRelease(gray);
    CGContextSetGrayFillColor(ctx, 1, 1);
    CGContextSetShouldSmoothFonts(ctx, false);
    int px = 6, py = 6, row = 0;
    for (int f = 0; f < int(Font::Count); f++) {
        CFStringRef name = CFStringCreateWithCString(nullptr, kSpecs[f].family, kCFStringEncodingUTF8);
        CTFontRef font = CTFontCreateWithName(name, kSpecs[f].size * density, nullptr);
        CFRelease(name);
        FontFace& ff = face[f];
        ff.ascent = float(CTFontGetAscent(font)) / density;
        ff.line = float(CTFontGetAscent(font) + CTFontGetDescent(font) + CTFontGetLeading(font)) / density + 1;
        for (int c = 32; c < 127; c++) {
            UniChar u = UniChar(c);
            CGGlyph g = 0;
            CTFontGetGlyphsForCharacters(font, &u, &g, 1);
            CGSize adv;
            CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &g, &adv, 1);
            CGRect box;
            CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &g, &box, 1);
            Glyph& out = ff.glyph[c];
            out.advance = float(adv.width) / density;
            if (box.size.width < 0.5) continue;
            int left = int(std::floor(box.origin.x)) - 1, bottom = int(std::floor(box.origin.y)) - 1;
            int w = int(std::ceil(box.origin.x + box.size.width)) + 1 - left;
            int h = int(std::ceil(box.origin.y + box.size.height)) + 1 - bottom;
            if (px + w + 2 > kSize) { px = 2; py += row + 2; row = 0; }
            if (py + h + 2 > kSize) break;  // atlas full; remaining glyphs stay blank
            CGPoint at = CGPointMake(px - left, kSize - (py + h) - bottom);
            CTFontDrawGlyphs(font, &g, &at, 1, ctx);
            out.u0 = float(px) / kSize; out.v0 = float(py) / kSize;
            out.u1 = float(px + w) / kSize; out.v1 = float(py + h) / kSize;
            out.w = float(w) / density; out.h = float(h) / density;
            out.ox = float(left) / density;
            out.oy = ff.ascent - float(bottom + h) / density;
            px += w + 2;
            row = std::max(row, h);
        }
        CFRelease(font);
    }
    CGContextRelease(ctx);
}
#else
void Atlas::bake(float) {
    SDL_Surface* s = SDL_CreateSurface(128 * 8, 8, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(s);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    for (int c = 32; c < 127; c++) { char t[2] = {char(c), 0}; SDL_RenderDebugText(r, float(c * 8), 0, t); }
    SDL_RenderPresent(r);
    for (int c = 0; c < 127; c++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                const auto* p = static_cast<const uint8_t*>(s->pixels) + y * s->pitch + (c * 8 + x) * 4;
                alpha[size_t((10 + c / 64 * 10 + y) * kSize + (c % 64) * 10 + x + 4)] = p[0];
            }
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
    for (int f = 0; f < int(Font::Count); f++) {
        float k = std::max(1.0f, kSpecs[f].size / 11.0f) * 8;
        face[f].ascent = k;
        face[f].line = k * 1.45f;
        for (int c = 32; c < 127; c++) {
            Glyph& g = face[f].glyph[c];
            float u = float((c % 64) * 10 + 4), v = float(10 + c / 64 * 10);
            g = {u / kSize, v / kSize, (u + 8) / kSize, (v + 8) / kSize, k, k, 0, k * 0.2f, k * 0.88f};
        }
    }
}
#endif

}  // namespace fen
