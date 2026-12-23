#include "art.h"

namespace fen::art {

static const Color kInk = Color::hex(0x1E1A17);

Color team(int p) {
    static const Color c[4] = {Color::hex(0x2E7D8C), Color::hex(0xB8432F), Color::hex(0xDDA02E), Color::hex(0x83508F)};
    return c[p & 3];
}
const char* teamName(int p) {
    static const char* n[4] = {"Heron", "Madder", "Saffron", "Sloe"};
    return n[p & 3];
}
Color resColor(Res r) {
    static const Color c[5] = {Color::hex(0xD9B45A), Color::hex(0x9A6B3F), Color::hex(0xC97B52), Color::hex(0x8D9BA6), Color::hex(0x888888)};
    return c[int(r)];
}

// ------------------------------------------------------------ solid shapes

static void prism(Canvas& c, const Iso& q, float x0, float y0, float x1, float y1, float z0, float z1, Color col, int courses = 0) {
    P a = q(x0, y1, z0), b = q(x1, y1, z0), d = q(x1, y0, z0);
    P A = q(x0, y1, z1), B = q(x1, y1, z1), D = q(x1, y0, z1), T = q(x0, y0, z1);
    c.quad(A, B, b, a, col.lit(0.86f));
    c.quad(B, D, d, b, col.lit(0.62f));
    c.quad(T, D, B, A, col.lit(1.08f));
    if (courses) {
        Color ink = kInk.fade(0.22f);
        for (int i = 1; i <= courses; i++) {
            float t = float(i) / float(courses + 1);
            c.line(mix(A, a, t), mix(B, b, t), 0.8f * q.s, ink);
            c.line(mix(B, b, t), mix(D, d, t), 0.8f * q.s, ink);
        }
    }
    c.line(B, b, 1.0f * q.s, kInk.fade(0.35f));
}

// Roof with a straight ridge running along x (or along y when turned).
static void gable(Canvas& c, const Iso& q, float x0, float y0, float x1, float y1, float z, float h, Color roof, Color wall, bool turned, int strokes = 6) {
    const float e = 0.10f;
    Color ink = kInk.fade(0.28f);
    if (!turned) {
        float m = (y0 + y1) / 2;
        P r0 = q(x0 - e, m, z + h), r1 = q(x1 + e, m, z + h);
        P f0 = q(x0 - e, y1 + e, z - 0.06f), f1 = q(x1 + e, y1 + e, z - 0.06f);
        P b0 = q(x0 - e, y0 - e, z - 0.06f), b1 = q(x1 + e, y0 - e, z - 0.06f);
        c.quad(b0, b1, r1, r0, roof.lit(0.7f));
        c.tri(q(x1, y0, z), q(x1, y1, z), q(x1, m, z + h * 0.94f), wall.lit(0.60f));
        c.quad(r0, r1, f1, f0, roof.lit(1.02f));
        c.hatch(r0, r1, f1, f0, strokes, 0.9f * q.s, ink);
        c.line(r0, r1, 1.8f * q.s, roof.lit(0.55f));
        c.line(r1, f1, 1.4f * q.s, roof.lit(0.55f));
    } else {
        float m = (x0 + x1) / 2;
        P r0 = q(m, y0 - e, z + h), r1 = q(m, y1 + e, z + h);
        P f0 = q(x1 + e, y0 - e, z - 0.06f), f1 = q(x1 + e, y1 + e, z - 0.06f);
        P b0 = q(x0 - e, y0 - e, z - 0.06f), b1 = q(x0 - e, y1 + e, z - 0.06f);
        c.quad(b0, b1, r1, r0, roof.lit(1.05f));
        c.tri(q(x0, y1, z), q(x1, y1, z), q(m, y1, z + h * 0.94f), wall.lit(0.84f));
        c.quad(r0, r1, f1, f0, roof.lit(0.74f));
        c.hatch(r0, r1, f1, f0, strokes, 0.9f * q.s, ink);
        c.line(r0, r1, 1.8f * q.s, roof.lit(0.5f));
        c.line(r1, f1, 1.4f * q.s, roof.lit(0.5f));
        c.line(r1, b1, 1.4f * q.s, roof.lit(0.6f));
    }
}

// The signature of the fen holds: halls roofed with an upturned boat hull. Ridge along x.
static void hull(Canvas& c, const Iso& q, float x0, float y0, float x1, float y1, float z, float h, Color roof, float lift = 0.35f) {
    const int N = 8, M = 5;
    float m = (y0 + y1) / 2, half = (y1 - y0) / 2 + 0.1f;
    auto at = [&](int i, int j, float side) {
        float u = float(i) / N * 2 - 1;                       // -1..1 along the keel
        float a = float(j) / M * 1.5708f;                     // 0 eave .. 90 keel
        float taper = 1 - 0.30f * std::pow(std::abs(u), 3.0f);
        float top = h * (1 + lift * u * u);
        return q(x0 - 0.12f + (x1 - x0 + 0.24f) * float(i) / N, m + side * half * taper * std::cos(a), z - 0.05f + top * std::sin(a));
    };
    for (int side = -1; side <= 1; side += 2)
        for (int i = 0; i < N; i++)
            for (int j = 0; j < M; j++) {
                float k = side < 0 ? 0.95f + 0.04f * j : 0.70f + 0.085f * j;
                c.quad(at(i, j, float(side)), at(i + 1, j, float(side)), at(i + 1, j + 1, float(side)), at(i, j + 1, float(side)), roof.lit(k));
            }
    for (int j = 1; j < M; j++)  // planks
        for (int i = 0; i < N; i++) c.line(at(i, j, 1), at(i + 1, j, 1), 0.9f * q.s, kInk.fade(0.30f));
    P cap[M * 2 + 2];
    int n = 0;
    for (int j = 0; j <= M; j++) cap[n++] = at(N, j, 1);
    for (int j = M; j >= 0; j--) cap[n++] = at(N, j, -1);
    c.poly(cap, n, roof.lit(0.42f));
    for (int i = 0; i < N; i++) c.line(at(i, M, 1), at(i + 1, M, 1), 2.2f * q.s, roof.lit(0.5f));
}

static void cone(Canvas& c, const Iso& q, float x, float y, float r, float z, float h, Color col, int strokes = 7) {
    const int N = 16;
    P top = q(x, y, z + h);
    for (int i = 0; i < N; i++) {
        float a0 = 6.2832f * i / N, a1 = 6.2832f * (i + 1) / N;
        float light = 0.82f + 0.24f * std::cos(a0 + 0.4f - 2.6f);
        c.tri(q(x + std::cos(a0) * r, y + std::sin(a0) * r, z), q(x + std::cos(a1) * r, y + std::sin(a1) * r, z), top, col.lit(light));
    }
    for (int i = 0; i < strokes; i++) {
        float a = -0.7f + 3.0f * float(i) / float(strokes);
        c.line(q(x + std::cos(a) * r, y + std::sin(a) * r, z), mix(q(x + std::cos(a) * r, y + std::sin(a) * r, z), top, 0.8f), 0.9f * q.s, kInk.fade(0.28f));
    }
}

static void drum(Canvas& c, const Iso& q, float x, float y, float r, float z0, float z1, Color col, int courses = 0) {
    const int N = 14;
    for (int i = 0; i < N; i++) {  // the half that faces us runs from -45 to 135 degrees
        float a0 = -0.785f + 3.1416f * i / N, a1 = -0.785f + 3.1416f * (i + 1) / N;
        P p0{std::cos(a0) * r + x, std::sin(a0) * r + y}, p1{std::cos(a1) * r + x, std::sin(a1) * r + y};
        c.quad(q(p0.x, p0.y, z1), q(p1.x, p1.y, z1), q(p1.x, p1.y, z0), q(p0.x, p0.y, z0), col.lit(0.58f + 0.36f * float(i) / N));
        for (int k = 1; k <= courses; k++) {
            float z = z0 + (z1 - z0) * float(k) / float(courses + 1);
            c.line(q(p0.x, p0.y, z), q(p1.x, p1.y, z), 0.8f * q.s, kInk.fade(0.22f));
        }
    }
    P rim[16];
    for (int i = 0; i < 16; i++) rim[i] = q(x + std::cos(6.2832f * i / 16) * r, y + std::sin(6.2832f * i / 16) * r, z1);
    c.poly(rim, 16, col.lit(1.05f));
}

static void pennant(Canvas& c, P foot, float h, float s, Color col, float time) {
    P top{foot.x, foot.y - h * s};
    c.line(foot, top, 1.6f * s, kInk);
    P last0 = top, last1{top.x, top.y + 9 * s};
    for (int i = 1; i <= 5; i++) {
        float w = std::sin(time * 4 - i * 0.9f) * i * 0.45f * s;
        P a{top.x + i * 3.6f * s, top.y + w}, b{a.x, a.y + (9 - i * 1.3f) * s};
        c.quad(last0, a, b, last1, col.lit(i & 1 ? 1.0f : 0.86f));
        last0 = a;
        last1 = b;
    }
}

static void smoke(Canvas& c, P at, float s, float time) {
    for (int i = 0; i < 5; i++) {
        float t = std::fmod(time * 0.28f + i * 0.2f, 1.0f);
        c.ellipse({at.x + (std::sin(t * 5 + i) * 4 + t * 14) * s, at.y - t * 40 * s}, (3 + t * 8) * s, (2.4f + t * 6) * s, Color::hex(0xD8D2C4, 0.34f * (1 - t)), Color::hex(0xD8D2C4, 0), 10);
    }
}

static void doorX(Canvas& c, const Iso& q, float x, float y0, float y1, float h, Color col) {
    c.quad(q(x, y0, h), q(x, y1, h), q(x, y1, 0), q(x, y0, 0), col);
}
static void doorY(Canvas& c, const Iso& q, float y, float x0, float x1, float h, Color col) {
    c.quad(q(x0, y, h), q(x1, y, h), q(x1, y, 0), q(x0, y, 0), col);
}

// ------------------------------------------------------------ buildings

struct Look { Color wall, roof, trim; int courses; };
static Look look(int era, float light) {
    static const Look l[3] = {
        {Color::hex(0xC9B083), Color::hex(0xC79F4E), Color::hex(0x6B4A2C), 0},   // wattle and reed
        {Color::hex(0x8F6844), Color::hex(0x7A6A58), Color::hex(0x4A3220), 3},   // oak
        {Color::hex(0xB4614A), Color::hex(0x47676B), Color::hex(0xE2D3B2), 5},   // brick and glazed tile
    };
    Look k = l[std::clamp(era, 0, 2)];
    k.wall = k.wall.lit(light); k.roof = k.roof.lit(light); k.trim = k.trim.lit(light);
    return k;
}

void plotGround(Canvas& c, Iso q, float progress, float stock, bool rich, float light) {
    Color soil = Color::hex(rich ? 0x54422E : 0x6E5638).lit(light);
    c.quad(q(0.04f, 0.04f), q(1.96f, 0.04f), q(1.96f, 1.96f), q(0.04f, 1.96f), soil);
    Color barley = mix(Color::hex(0x8A9A4A), Color::hex(0xE0BC5A), 0.7f).lit(light);
    for (int r = 0; r < 7; r++) {
        float x = 0.2f + r * 0.267f;
        c.line(q(x, 0.1f), q(x, 1.9f), 2.4f * q.s, soil.lit(0.78f));
        if (progress < 1 || stock <= 0) continue;
        for (int i = 0; i < 8; i++) {
            if ((r * 8 + i * 5) % 56 > stock * 56) continue;
            P b = q(x, 0.2f + i * 0.23f);
            float h = (6 + (r * 3 + i * 7) % 4) * q.s;
            c.tri({b.x - 2.2f * q.s, b.y}, {b.x + 2.2f * q.s, b.y}, {b.x + 0.8f * q.s, b.y - h}, barley.lit((r + i) & 1 ? 1.0f : 0.84f));
        }
    }
    if (rich) c.line(q(0.04f, 1.98f), q(1.96f, 1.98f), 2.2f * q.s, Color::hex(0x5D8C8A).lit(light));
}

void building(Canvas& c, Iso q, Kind k, int era, Color tm, float progress, float time, float light, float stock, bool rich) {
    if (k == Kind::Plot) { plotGround(c, q, progress, stock, rich, light); return; }
    const float n = float(def(k).size);
    Look L = look(era, light);
    tm = tm.lit(light);
    Color dark = Color::hex(0x2B211A).lit(light);

    // Contact shadow and trodden ground.
    c.quad(q(-0.05f, 0.1f), q(n + 0.12f, -0.02f), q(n + 0.22f, n + 0.05f), q(-0.02f, n + 0.14f), Color::hex(0x2A2118, 0.28f));

    if (progress < 1) {
        Color peg = Color::hex(0xA98456).lit(light);
        c.quad(q(0.06f, 0.06f), q(n - 0.06f, 0.06f), q(n - 0.06f, n - 0.06f), q(0.06f, n - 0.06f), Color::hex(0x7C6343).lit(light));
        for (P p : {P{0.1f, 0.1f}, P{n - 0.1f, 0.1f}}) c.line(q(p.x, p.y), q(p.x, p.y, 0.4f + n * 0.28f), 2 * q.s, peg.lit(0.7f));
        q.zs = 0.06f + 0.94f * progress;
        if (progress < 0.06f) {
            for (P p : {P{0.1f, n - 0.1f}, P{n - 0.1f, n - 0.1f}}) c.line(q(p.x, p.y), {q(p.x, p.y).x, q(p.x, p.y).y - (0.4f + n * 0.28f) * 34 * q.s}, 2 * q.s, peg);
            return;
        }
    }

    switch (k) {
        case Kind::Moothall: {
            prism(c, q, 0.35f, 0.75f, 3.65f, 3.25f, 0, 0.75f, L.wall, L.courses);
            for (int i = 0; i < 6; i++) { float x = 0.42f + i * 0.63f; c.line(q(x, 3.26f, 0), q(x, 3.26f, 0.75f), 2.4f * q.s, L.trim); }
            doorX(c, q, 3.66f, 1.6f, 2.4f, 0.62f, dark);
            for (float x : {0.95f, 1.75f, 2.55f}) doorY(c, Iso{q(0, 0, 0.3f).x, q(0, 0, 0.3f).y, q.s, q.zs}, 3.26f, x, x + 0.24f, 0.24f, Color::hex(0xF0C66A).lit(light));
            hull(c, q, 0.3f, 0.65f, 3.75f, 3.35f, 0.75f, 1.5f, L.roof, 0.42f);
            // Carved posts at the prow.
            c.line(q(3.85f, 2.0f, 2.1f), q(4.12f, 2.0f, 3.15f), 3.4f * q.s, L.trim);
            c.ellipse(q(4.12f, 2.0f, 3.2f), 3.6f * q.s, 3.6f * q.s, tm);
            c.line(q(0.18f, 2.0f, 2.1f), q(-0.1f, 2.0f, 3.15f), 3.4f * q.s, L.trim);
            pennant(c, q(2.0f, 2.0f, 2.2f), 34, q.s, tm, time);
            if (progress >= 1) smoke(c, q(1.1f, 2.0f, 2.35f), q.s, time);
            // Painted shields along the wall.
            for (int i = 0; i < 4; i++) c.ellipse(q(0.72f + i * 0.8f, 3.3f, 0.52f), 3.4f * q.s, 4 * q.s, tm, tm.lit(0.7f), 10);
            break;
        }
        case Kind::Cottage:
            if (era == 0) {
                drum(c, q, 1.0f, 1.0f, 0.68f, 0, 0.42f, L.wall);
                doorX(c, q, 1.69f, 0.86f, 1.14f, 0.36f, dark);
                cone(c, q, 1.0f, 1.0f, 0.88f, 0.40f, 1.05f, L.roof, 8);
                c.line(q(1, 1, 1.42f), q(1, 1, 1.62f), 2.4f * q.s, tm);
            } else {
                prism(c, q, 0.3f, 0.35f, 1.7f, 1.65f, 0, 0.55f, L.wall, L.courses);
                doorY(c, q, 1.66f, 0.6f, 0.86f, 0.42f, dark);
                doorX(c, q, 1.71f, 0.8f, 1.12f, 0.36f, tm.lit(0.8f));
                gable(c, q, 0.3f, 0.35f, 1.7f, 1.65f, 0.55f, 0.72f, L.roof, L.wall, false, 8);
                if (era == 2) prism(c, q, 0.5f, 0.75f, 0.72f, 0.97f, 0.9f, 1.5f, L.wall.lit(0.9f));
                if (progress >= 1) smoke(c, q(0.6f, 0.85f, 1.5f), q.s * 0.7f, time);
            }
            break;
        case Kind::Storehouse: {
            for (P p : {P{0.25f, 0.3f}, P{1.75f, 0.3f}, P{0.25f, 1.7f}, P{1.75f, 1.7f}}) c.line(q(p.x, p.y), q(p.x, p.y, 0.75f), 3.2f * q.s, L.trim);
            prism(c, q, 0.35f, 0.35f, 1.1f, 1.1f, 0, 0.35f, Color::hex(0xA47A4C).lit(light), 1);
            for (int i = 0; i < 3; i++) c.ellipse(q(1.45f, 0.62f + i * 0.4f, 0.12f), 5.4f * q.s, 5 * q.s, Color::hex(0xC9A468).lit(light * (0.8f + 0.1f * i)), 10);
            for (int i = 0; i < 3; i++) c.line(q(0.45f + i * 0.16f, 1.35f, 0.08f), q(0.45f + i * 0.16f, 1.85f, 0.08f), 4.6f * q.s, Color::hex(0x7A5433).lit(light * (0.9f + i * 0.1f)));
            gable(c, q, 0.2f, 0.25f, 1.8f, 1.75f, 0.75f, 0.42f, L.roof, L.wall, false, 9);
            c.quad(q(1.92f, 0.85f, 0.95f), q(1.92f, 1.15f, 0.95f), q(1.92f, 1.15f, 0.55f), q(1.92f, 0.85f, 0.55f), tm);
            break;
        }
        case Kind::MusterYard: {
            c.quad(q(0.1f, 0.1f), q(2.9f, 0.1f), q(2.9f, 2.9f), q(0.1f, 2.9f), Color::hex(0x9C8258).lit(light));
            prism(c, q, 0.15f, 0.15f, 1.5f, 2.5f, 0, 0.6f, L.wall, L.courses);
            gable(c, q, 0.15f, 0.15f, 1.5f, 2.5f, 0.6f, 0.75f, L.roof, L.wall, true, 9);
            doorX(c, q, 1.51f, 1.1f, 1.5f, 0.46f, dark);
            for (int i = 0; i < 3; i++) {  // spear racks
                P b = q(2.2f, 0.7f + i * 0.5f), t = q(2.2f, 0.7f + i * 0.5f, 0.95f);
                c.line(b, t, 1.7f * q.s, L.trim);
                c.tri({t.x - 2.4f * q.s, t.y}, {t.x + 2.4f * q.s, t.y}, {t.x, t.y - 7 * q.s}, Color::hex(0xBFC7CB).lit(light));
            }
            c.line(q(2.3f, 2.5f), q(2.3f, 2.5f, 0.75f), 3 * q.s, L.trim);  // practice post
            c.ellipse(q(2.3f, 2.5f, 0.62f), 5.4f * q.s, 6.4f * q.s, tm, tm.lit(0.65f), 12);
            pennant(c, q(0.8f, 2.5f, 1.2f), 22, q.s, tm, time);
            break;
        }
        case Kind::SlingGreen: {
            c.quad(q(0.1f, 0.1f), q(2.9f, 0.1f), q(2.9f, 2.9f), q(0.1f, 2.9f), Color::hex(0x7F9354).lit(light));
            for (int i = 0; i < 3; i++) {  // woven targets on tripods
                float y = 0.7f + i * 0.8f;
                c.line(q(0.55f, y - 0.2f), q(0.55f, y, 0.95f), 1.6f * q.s, L.trim);
                c.line(q(0.55f, y + 0.2f), q(0.55f, y, 0.95f), 1.6f * q.s, L.trim);
                P m = q(0.62f, y, 0.62f);
                c.ellipse(m, 9 * q.s, 10 * q.s, Color::hex(0xDCC48C).lit(light), 16);
                c.ellipse(m, 6 * q.s, 6.8f * q.s, tm, 14);
                c.ellipse(m, 2.6f * q.s, 3 * q.s, Color::hex(0xDCC48C).lit(light), 10);
            }
            prism(c, q, 1.55f, 0.2f, 2.75f, 1.3f, 0, 0.5f, L.wall, L.courses);
            gable(c, q, 1.55f, 0.2f, 2.75f, 1.3f, 0.5f, 0.55f, L.roof, L.wall, false, 7);
            for (int i = 0; i < 6; i++) c.ellipse(q(2.1f + (i % 3) * 0.17f, 2.3f + (i / 3) * 0.2f, 0.05f), 3.1f * q.s, 2.8f * q.s, resColor(Res::Clay).lit(light * (0.85f + i * 0.04f)), 8);
            pennant(c, q(2.75f, 1.3f, 0.5f), 26, q.s, tm, time);
            break;
        }
        case Kind::Stable: {
            c.quad(q(0.1f, 0.1f), q(2.9f, 0.1f), q(2.9f, 2.9f), q(0.1f, 2.9f), Color::hex(0x93784E).lit(light));
            prism(c, q, 0.15f, 0.15f, 2.85f, 1.35f, 0, 0.65f, L.wall, L.courses);
            for (int i = 0; i < 3; i++) doorY(c, q, 1.36f, 0.4f + i * 0.85f, 0.9f + i * 0.85f, 0.52f, dark);
            gable(c, q, 0.15f, 0.15f, 2.85f, 1.35f, 0.65f, 0.7f, L.roof, L.wall, false, 13);
            for (int i = 0; i < 6; i++) c.line(q(0.25f + i * 0.5f, 2.8f), q(0.25f + i * 0.5f, 2.8f, 0.42f), 2.2f * q.s, L.trim);
            for (float z : {0.2f, 0.36f}) {
                c.line(q(0.25f, 2.8f, z), q(2.8f, 2.8f, z), 1.7f * q.s, L.trim.lit(1.2f));
                c.line(q(2.8f, 1.5f, z), q(2.8f, 2.8f, z), 1.7f * q.s, L.trim.lit(1.0f));
            }
            c.ellipse(q(0.9f, 2.2f, 0.12f), 9 * q.s, 6 * q.s, Color::hex(0xD6B25C).lit(light), 12);
            pennant(c, q(2.75f, 0.75f, 1.3f), 20, q.s, tm, time);
            break;
        }
        case Kind::Workshop: {
            c.quad(q(0.1f, 0.1f), q(2.9f, 0.1f), q(2.9f, 2.9f), q(0.1f, 2.9f), Color::hex(0x8B7350).lit(light));
            for (P p : {P{0.3f, 0.3f}, P{2.1f, 0.3f}, P{0.3f, 1.9f}}) c.line(q(p.x, p.y), q(p.x, p.y, 1.0f), 3.6f * q.s, L.trim);
            c.line(q(0.5f, 1.1f, 0.2f), q(1.8f, 1.1f, 0.2f), 9 * q.s, Color::hex(0x7B5636).lit(light));  // a log on trestles
            c.ellipse(q(1.8f, 1.1f, 0.2f), 4.4f * q.s, 4.6f * q.s, Color::hex(0xC79C64).lit(light), 10);
            c.line(q(2.1f, 1.9f), q(2.1f, 1.9f, 1.0f), 3.6f * q.s, L.trim);
            gable(c, q, 0.2f, 0.2f, 2.2f, 2.0f, 1.0f, 0.62f, L.roof, L.wall, false, 10);
            for (int i = 0; i < 2; i++) {  // spare wheels
                P w = q(2.55f, 1.3f + i * 0.85f, 0.25f);
                c.ellipse(w, 7.6f * q.s, 8.4f * q.s, L.trim, 14);
                c.ellipse(w, 5.2f * q.s, 6 * q.s, Color::hex(0xA9824F).lit(light), 14);
                c.ellipse(w, 1.7f * q.s, 1.9f * q.s, L.trim, 8);
            }
            pennant(c, q(0.3f, 1.95f, 1.0f), 22, q.s, tm, time);
            break;
        }
        case Kind::Smithy: {
            prism(c, q, 0.25f, 0.35f, 2.2f, 2.5f, 0, 0.62f, L.wall, L.courses);
            doorX(c, q, 2.21f, 1.1f, 1.75f, 0.5f, Color::hex(0xE8762C).lit(light * (0.85f + 0.15f * std::sin(time * 7))));
            gable(c, q, 0.25f, 0.35f, 2.2f, 2.5f, 0.62f, 0.72f, L.roof, L.wall, true, 9);
            prism(c, q, 0.45f, 0.55f, 0.95f, 1.05f, 0.7f, 1.9f, Color::hex(0x8A5140).lit(light), 6);
            if (progress >= 1) smoke(c, q(0.7f, 0.8f, 1.95f), q.s * 1.2f, time * 1.4f);
            prism(c, q, 2.45f, 1.3f, 2.8f, 1.55f, 0, 0.26f, Color::hex(0x4B5258).lit(light));  // anvil
            c.quad(q(2.22f, 2.0f, 0.62f), q(2.22f, 2.35f, 0.62f), q(2.22f, 2.35f, 0.2f), q(2.22f, 2.0f, 0.2f), tm);
            break;
        }
        case Kind::Tower: {
            if (era < 2) {
                prism(c, q, 0.4f, 0.4f, 1.6f, 1.6f, 0, 1.75f, L.wall, 7);
                prism(c, q, 0.25f, 0.25f, 1.75f, 1.75f, 1.75f, 2.1f, L.trim.lit(1.5f), 1);
            } else {
                drum(c, q, 1.0f, 1.0f, 0.68f, 0, 1.8f, L.wall, 9);
                drum(c, q, 1.0f, 1.0f, 0.84f, 1.8f, 2.15f, L.wall.lit(1.1f), 1);
            }
            cone(c, q, 1.0f, 1.0f, 0.95f, 2.12f, 0.85f, L.roof, 7);
            c.quad(q(1.62f, 0.9f, 1.4f), q(1.62f, 1.1f, 1.4f), q(1.62f, 1.1f, 1.05f), q(1.62f, 0.9f, 1.05f), dark);
            pennant(c, q(1, 1, 2.9f), 20, q.s, tm, time);
            break;
        }
        case Kind::Wall:
            if (era == 0) {
                for (int i = 0; i < 9; i++) {
                    float x = 0.17f + (i % 3) * 0.33f, y = 0.17f + (i / 3) * 0.33f;
                    P b = q(x, y), t = q(x, y, 0.72f + ((i * 5) % 3) * 0.05f);
                    Color w = Color::hex(0xA17C4E).lit(light * (0.78f + 0.09f * (i % 3)));
                    c.line(b, t, 7.5f * q.s, w);
                    c.tri({t.x - 3.75f * q.s, t.y}, {t.x + 3.75f * q.s, t.y}, {t.x, t.y - 6 * q.s}, w.lit(1.15f));
                }
            } else {
                prism(c, q, 0, 0, 1, 1, 0, era == 1 ? 0.8f : 0.95f, era == 1 ? Color::hex(0x8B8272).lit(light) : L.wall, 4);
                if (era == 2) for (float t : {0.0f, 0.55f}) prism(c, q, t, 0.72f, t + 0.32f, 1.0f, 0.95f, 1.16f, L.wall);
            }
            break;
        case Kind::Gate: {
            Color door = Color::hex(0x6B4A2C).lit(light);
            Color post = era == 0 ? Color::hex(0x7D5B38).lit(light) : L.wall;
            prism(c, q, 0, 0, 1, 0.24f, 0, 1.15f, post, 3);
            prism(c, q, 0, 0, 0.24f, 1, 0, 1.15f, post, 3);
            c.quad(q(0.3f, 0.95f, 0.8f), q(0.95f, 0.95f, 0.8f), q(0.95f, 0.95f, 0.1f), q(0.3f, 0.95f, 0.1f), door.lit(1.25f));
            c.quad(q(0.95f, 0.3f, 0.8f), q(0.95f, 0.95f, 0.8f), q(0.95f, 0.95f, 0.1f), q(0.95f, 0.3f, 0.1f), door.lit(0.95f));
            prism(c, q, 0.76f, 0.76f, 1, 1, 0, 1.15f, post, 3);
            prism(c, q, 0, 0, 1, 1, 1.15f, 1.32f, tm);
            break;
        }
        default: break;
    }
}

// ------------------------------------------------------------ plants and deposits

void tree(Canvas& c, P b, float s, uint8_t v, float amount, float sway, float light) {
    float k = (0.85f + (v & 15) / 40.0f) * s;
    static const Color leaf[5] = {Color::hex(0x6F8047), Color::hex(0x8A8A42), Color::hex(0xB08A3A), Color::hex(0x5C7550), Color::hex(0xA8683A)};
    Color col = leaf[(v >> 4) % 5].lit(light);
    c.ellipse({b.x + 5 * k, b.y + 1 * k}, 15 * k, 6 * k, Color::hex(0x1E1A14, 0.30f), Color::hex(0x1E1A14, 0.05f), 12);
    Color bark = Color::hex(0x5B4632).lit(light);
    P crown{b.x + sway * k * 2, b.y - 27 * k};
    if (v % 4 == 0) {  // pollard willow: thick bole, hanging withies
        c.quad({b.x - 4.5f * k, b.y + 1}, {b.x + 4.5f * k, b.y + 1}, {b.x + 3.5f * k, b.y - 18 * k}, {b.x - 3.5f * k, b.y - 18 * k}, bark, bark.lit(0.7f), bark.lit(0.7f), bark);
        c.ellipse({crown.x, crown.y + 3 * k}, 14 * k, 9 * k, col.lit(1.1f), col.lit(0.82f), 14);
        for (int i = 0; i < 9; i++) {
            float x = (i - 4) * 3.3f * k;
            c.line({crown.x + x, crown.y + 2 * k}, {crown.x + x * 1.25f + sway * 3 * k, crown.y + (17 - std::abs(i - 4) * 1.0f) * k}, 2.4f * k, col.lit(i & 1 ? 0.92f : 0.76f));
        }
        return;
    }
    c.line(b, {crown.x, crown.y + 6 * k}, 4.4f * k, bark);
    bool tall = v % 4 == 1;
    float w = tall ? 9.0f : 13.0f, h = tall ? 17.0f : 12.0f;
    c.ellipse({crown.x + 4 * k, crown.y + 4 * k}, w * k, h * k * 0.9f, col.lit(0.70f), 13);
    c.ellipse({crown.x - 3 * k, crown.y}, w * k, h * k, col, col.lit(0.86f), 13);
    c.ellipse({crown.x - 4 * k, crown.y - 6 * k}, w * 0.62f * k, h * 0.55f * k, col.lit(1.18f), col, 11);
    for (int i = 0; i < 4; i++) c.line({crown.x + (i * 4 - 2) * k, crown.y + (3 + i) * k}, {crown.x + (i * 4 + 4) * k, crown.y + (7 - i) * k}, 1.0f * k, kInk.fade(0.25f));
    (void)amount;
}

void deposit(Canvas& c, P b, float s, Res r, uint8_t v, float amount, float light) {
    c.ellipse({b.x + 2 * s, b.y + 2 * s}, 18 * s, 8 * s, Color::hex(0x1E1A14, 0.28f), Color::hex(0x1E1A14, 0.02f), 12);
    float k = s * (0.7f + 0.3f * amount);
    if (r == Res::Food) {
        Color bush = Color::hex(0x4F6B45).lit(light);
        c.ellipse({b.x, b.y - 6 * k}, 14 * k, 9 * k, bush.lit(1.05f), bush.lit(0.72f), 12);
        c.ellipse({b.x - 6 * k, b.y - 9 * k}, 8 * k, 6 * k, bush.lit(1.25f), bush, 10);
        int n = 3 + int(amount * 8);
        for (int i = 0; i < n; i++) {
            float a = i * 2.4f + v, d = 3 + (i * 5) % 8;
            c.ellipse({b.x + std::cos(a) * d * k, b.y - 7 * k + std::sin(a) * d * 0.55f * k}, 2.1f * k, 2.1f * k, Color::hex(0x6A5CC0).lit(light), Color::hex(0x3D3478).lit(light), 7);
        }
        return;
    }
    Color col = (r == Res::Clay ? Color::hex(0xC2744D) : Color::hex(0x76828B)).lit(light);
    for (int i = 0; i < 4; i++) {
        float x = b.x + ((i * 11 + v) % 21 - 10) * k, y = b.y + (i - 2) * 3.0f * k;
        float w = (7 + (v >> i & 3)) * k, h = (r == Res::Clay ? 7 : 12) * k;
        P top{x - 1 * k, y - h};
        c.tri({x - w, y}, {x + w * 0.1f, y + 3 * k}, top, col.lit(1.1f));
        c.tri({x + w * 0.1f, y + 3 * k}, {x + w, y - 1 * k}, top, col.lit(0.66f));
        if (r == Res::Iron) c.line({x - w * 0.6f, y - 2 * k}, {x - 1 * k, y - h * 0.7f}, 1.8f * k, Color::hex(0xB9613A).lit(light));
        else c.line({x - w * 0.7f, y - 1 * k}, {x, y - 1.5f * k}, 1.4f * k, Color::hex(0xE3A67F).lit(light));
    }
}

void reeds(Canvas& c, P b, float s, uint8_t v, float flood, float sway, float light) {
    Color stem = mix(Color::hex(0xA99A5A), Color::hex(0x6F8456), (v & 7) / 7.0f).lit(light);
    int n = 3 + (v & 3);
    for (int i = 0; i < n; i++) {
        float x = b.x + ((v * (i + 3)) % 34 - 17) * s, y = b.y + ((v * (i + 7)) % 13 - 6) * s;
        float h = (11 + (v >> i & 7)) * s * (1 - 0.35f * flood);
        P t{x + (sway * 2.5f + i - 1) * s, y - h};
        c.line({x, y}, t, 1.3f * s, stem);
        if (i % 2 == 0) c.line(t, {t.x + 0.4f * s, t.y - 4.5f * s}, 2.6f * s, Color::hex(0x6B4B30).lit(light));
    }
}

// ------------------------------------------------------------ people

static void tool(Canvas& c, P hand, float s, float dir, float swing, const UnitPose& u, float light) {
    float a = -0.9f + swing * 1.9f;  // raised to struck
    P d{std::cos(a) * dir, std::sin(a)};
    P tip = hand + d * (10 * s);
    Color wood = Color::hex(0x7A5636).lit(light), iron = Color::hex(0xB4BEC4).lit(light);
    c.line(hand - d * (2 * s), tip, 1.6f * s, wood);
    P n{-d.y * dir, d.x * dir};
    if (u.building) c.line(tip - n * (2.6f * s), tip + n * (2.6f * s), 3.6f * s, iron.lit(0.8f));
    else if (u.job == Res::Timber || u.job == Res::None) c.tri(tip, tip + n * (5.5f * s) + d * (2 * s), tip + n * (5.5f * s) - d * (4 * s), iron);
    else if (u.job == Res::Food) { c.line(tip, tip + n * (4 * s) + d * (2 * s), 1.6f * s, iron); c.line(tip + n * (4 * s) + d * (2 * s), tip + n * (7 * s), 1.6f * s, iron); }
    else c.line(tip - n * (5 * s), tip + n * (5 * s), 1.9f * s, iron);
}

static void person(Canvas& c, P f, float s, const UnitPose& u, Color tm, float light, bool legs) {
    // Heading on screen decides which way they lean and whether we see face or back.
    float sx = (std::cos(u.face) - std::sin(u.face)), sy = (std::cos(u.face) + std::sin(u.face));
    float dir = sx >= -0.05f ? 1.0f : -1.0f;
    bool away = sy < -0.35f;
    static const Color skins[5] = {Color::hex(0xE0B48C), Color::hex(0xC68E62), Color::hex(0x9A6540), Color::hex(0xEBC8A4), Color::hex(0x6F4630)};
    Color skin = skins[u.seed % 5].lit(light);
    Color cloth = tm.lit(light), hose = Color::hex(0x54483A).lit(light), iron = Color::hex(0xA9B4BA).lit(light);
    float step = u.moving ? std::sin(u.walk) : 0, bob = u.moving ? std::abs(std::cos(u.walk)) * 1.1f * s : 0;
    float hipY = f.y - 7.5f * s - bob, neckY = f.y - 17 * s - bob;

    if (legs) {
        c.line({f.x - 1.6f * s, hipY}, {f.x - 1.8f * s + step * 3.4f * s, f.y - std::max(0.0f, -step) * 1.5f * s}, 2.6f * s, hose);
        c.line({f.x + 1.6f * s, hipY}, {f.x + 1.8f * s - step * 3.4f * s, f.y - std::max(0.0f, step) * 1.5f * s}, 2.6f * s, hose.lit(0.8f));
    }
    P hand{f.x + dir * 6 * s, f.y - 11.5f * s - bob};
    float lean = u.swing * dir * 1.6f * s;

    auto shield = [&](float r, Color face) {
        P m{f.x - dir * 4.2f * s, f.y - 11 * s - bob};
        c.ellipse(m, r * 0.86f * s, r * s, kInk.lit(light), 12);
        c.ellipse(m, (r - 0.9f) * 0.86f * s, (r - 0.9f) * s, face, 12);
        c.ellipse(m, 1.4f * s, 1.5f * s, iron, 8);
    };
    auto torso = [&](Color col, float w) {
        P t[4] = {{f.x - w * 0.78f * s + lean, neckY}, {f.x + w * 0.78f * s + lean, neckY}, {f.x + w * s, hipY + 2.2f * s}, {f.x - w * s, hipY + 2.2f * s}};
        c.quad(t[0], t[1], t[2], t[3], col.lit(1.08f), col.lit(0.82f), col.lit(0.66f), col.lit(0.92f));
        c.line({f.x - w * 0.9f * s, hipY - 0.5f * s}, {f.x + w * 0.9f * s, hipY - 0.5f * s}, 1.3f * s, hose.lit(0.8f));
    };
    P head{f.x + lean * 1.3f, neckY - 3.2f * s};

    if (away && (u.kind == Kind::Spearhand || u.kind == Kind::Warden)) shield(u.kind == Kind::Warden ? 6.2f : 5.2f, cloth);

    switch (u.kind) {
        case Kind::Fenner: {
            if (u.load != Res::None) {
                Color g = resColor(u.load).lit(light);
                P b{f.x - dir * 4.6f * s, f.y - 13.5f * s - bob};
                if (u.load == Res::Timber) for (int i = 0; i < 3; i++) c.line({b.x - 5 * s, b.y - i * 2.2f * s}, {b.x + 5 * s, b.y - i * 2.2f * s - 1 * s}, 2.1f * s, g.lit(0.8f + 0.15f * i));
                else c.ellipse(b, 4.4f * s, 4.8f * s, g, g.lit(0.7f), 10);
            }
            torso(cloth, 4.2f);
            c.line({f.x + dir * 2 * s, neckY + 2 * s}, hand, 2.2f * s, cloth.lit(0.8f));
            tool(c, hand, s, dir, u.working ? u.swing : 0.1f, u, light);
            c.ellipse(head, 2.9f * s, 3.2f * s, skin, 10);
            c.ellipse({head.x, head.y - 1.7f * s}, 5.8f * s, 1.9f * s, Color::hex(0xD8BE7C).lit(light), Color::hex(0xB3934F).lit(light), 12);  // reed hat
            c.tri({head.x - 3 * s, head.y - 1.9f * s}, {head.x + 3 * s, head.y - 1.9f * s}, {head.x, head.y - 6.2f * s}, Color::hex(0xCDB06A).lit(light));
            break;
        }
        case Kind::Spearhand: {
            torso(cloth, 4.5f);
            c.line({f.x + dir * 2 * s, neckY + 2 * s}, hand, 2.3f * s, cloth.lit(0.78f));
            float th = u.swing * 7 * s;
            P lo{hand.x - dir * 3 * s + dir * th * 0.6f, hand.y + 9 * s - th}, hi{hand.x + dir * (4 * s + th), hand.y - 15 * s + th * 1.2f};
            c.line(lo, hi, 1.6f * s, Color::hex(0x7A5636).lit(light));
            P d = hi - lo;
            float l = std::max(1.0f, std::sqrt(d.x * d.x + d.y * d.y));
            d = d * (1 / l);
            c.tri(hi + P{-d.y, d.x} * (1.9f * s), hi - P{-d.y, d.x} * (1.9f * s), hi + d * (6 * s), iron.lit(1.15f));
            c.ellipse(head, 2.9f * s, 3.2f * s, skin, 10);
            c.ellipse({head.x, head.y - 1.3f * s}, 3.4f * s, 2.7f * s, Color::hex(0x7C6248).lit(light), 10);  // leather cap
            if (!away) shield(5.2f, cloth);
            break;
        }
        case Kind::Slinger: {
            torso(mix(cloth, Color::hex(0xB9A77E).lit(light), 0.35f), 3.9f);
            c.ellipse({f.x - dir * 3.6f * s, hipY}, 2.6f * s, 3 * s, resColor(Res::Clay).lit(light * 0.9f), 9);  // shot bag
            P up{f.x + dir * 4 * s, neckY - 4 * s};
            c.line({f.x + dir * 2 * s, neckY + 2 * s}, up, 2.1f * s, cloth.lit(0.8f));
            float a = u.swing > 0 ? u.swing * 9 : u.walk * 0.4f;
            P pouch{up.x + std::cos(a) * 7 * s, up.y - 3 * s + std::sin(a) * 4 * s};
            c.line(up, pouch, 1.0f * s, Color::hex(0xCDBB93).lit(light));
            c.ellipse(pouch, 1.7f * s, 1.7f * s, resColor(Res::Clay).lit(light), 7);
            c.ellipse(head, 2.9f * s, 3.2f * s, skin, 10);
            c.line({head.x - 3 * s, head.y - 1.5f * s}, {head.x + 3 * s, head.y - 1.5f * s}, 1.8f * s, cloth);  // headband
            c.line({head.x - dir * 3 * s, head.y - 1.5f * s}, {head.x - dir * 6 * s, head.y + 1.5f * s}, 1.4f * s, cloth);
            break;
        }
        case Kind::Warden: {
            torso(mix(cloth, iron, 0.25f), 5.4f);
            c.hatch({f.x - 4 * s, neckY + 2 * s}, {f.x + 4 * s, neckY + 2 * s}, {f.x + 4.6f * s, hipY}, {f.x - 4.6f * s, hipY}, 4, 0.8f * s, kInk.fade(0.35f));
            c.line({f.x + dir * 3 * s, neckY + 2 * s}, hand, 2.8f * s, iron.lit(0.75f));
            float a = -1.25f + u.swing * 2.0f;
            P d{std::cos(a) * dir, std::sin(a)}, tip = hand + d * (13 * s), n{-d.y * dir, d.x * dir};
            c.line(hand - d * (3 * s), tip, 1.9f * s, Color::hex(0x5E432C).lit(light));
            c.tri(tip - d * (1 * s), tip + n * (6.5f * s) + d * (3 * s), tip + n * (6.5f * s) - d * (6 * s), iron.lit(1.1f));
            c.ellipse(head, 3 * s, 3.3f * s, skin, 10);
            c.ellipse({head.x, head.y - 1.5f * s}, 3.7f * s, 3.4f * s, iron, iron.lit(0.7f), 11);  // iron helm
            c.line({head.x, head.y - 4.6f * s}, {head.x, head.y - 8 * s}, 2.2f * s, cloth);
            if (!away) shield(6.2f, cloth);
            break;
        }
        case Kind::Rider: {
            torso(cloth, 4.1f);
            float th = u.swing;
            P tip{hand.x + dir * (8 + th * 5) * s, hand.y - (9 - th * 13) * s};
            c.line(hand, tip, 1.9f * s, iron.lit(1.1f));
            c.line({f.x + dir * 2 * s, neckY + 2 * s}, hand, 2.2f * s, cloth.lit(0.8f));
            c.ellipse(head, 2.8f * s, 3.1f * s, skin, 10);
            c.tri({head.x - 3.4f * s, head.y - 0.6f * s}, {head.x + 3.4f * s, head.y - 0.6f * s}, {head.x - dir * 1.4f * s, head.y - 6.6f * s}, Color::hex(0x5D4C3C).lit(light));  // hood
            break;
        }
        default: break;
    }
}

void unit(Canvas& c, P f, float s, const UnitPose& u, Color tm, float light) {
    float sx = std::cos(u.face) - std::sin(u.face);
    float dir = sx >= -0.05f ? 1.0f : -1.0f;
    Color shade = Color::hex(0x1A1612, 0.34f), none = Color::hex(0x1A1612, 0.04f);
    if (u.kind == Kind::Rider) {
        c.ellipse({f.x + 2 * s, f.y}, 15 * s, 5.5f * s, shade, none, 14);
        static const Color coats[4] = {Color::hex(0x7C5B3E), Color::hex(0xA98A66), Color::hex(0x4B3B30), Color::hex(0xC9BDA8)};
        Color h = coats[u.seed % 4].lit(light);
        float g = u.moving ? std::sin(u.walk * 1.3f) : 0;
        P b{f.x, f.y - 11 * s - (u.moving ? std::abs(g) * 1.6f * s : 0)};
        for (int i = 0; i < 4; i++) {
            float x = (i < 2 ? -7.0f : 6.0f) + (i & 1) * 2.4f, k = (i & 1 ? g : -g) * 4.5f;
            c.line({b.x + x * s * dir, b.y + 2 * s}, {b.x + (x + k) * s * dir, f.y}, 2.3f * s, h.lit(i & 1 ? 0.62f : 0.85f));
        }
        c.line({b.x - 9 * s * dir, b.y - 2 * s}, {b.x - 14 * s * dir, b.y + 5 * s}, 2.6f * s, h.lit(0.5f));
        c.ellipse(b, 11 * s, 5.6f * s, h.lit(1.1f), h.lit(0.8f), 14);
        c.line({b.x + 8 * s * dir, b.y - 2 * s}, {b.x + 14 * s * dir, b.y - 11 * s}, 5.4f * s, h);
        c.line({b.x + 13 * s * dir, b.y - 11.5f * s}, {b.x + 19 * s * dir, b.y - 8 * s}, 4 * s, h.lit(0.92f));
        c.line({b.x + 8 * s * dir, b.y - 6 * s}, {b.x + 13 * s * dir, b.y - 14 * s}, 2 * s, h.lit(0.45f));
        c.quad({b.x - 4.5f * s, b.y - 5 * s}, {b.x + 4.5f * s, b.y - 5 * s}, {b.x + 5.5f * s, b.y + 3 * s}, {b.x - 5.5f * s, b.y + 3 * s}, tm.lit(light * 0.85f));
        person(c, {b.x, b.y + 4 * s}, s * 0.95f, u, tm, light, false);
        return;
    }
    if (u.kind == Kind::Ram || u.kind == Kind::Firepot) {
        c.ellipse({f.x + 2 * s, f.y}, 21 * s, 8.5f * s, shade, none, 16);
        // Built in tile space along the heading so it turns properly.
        Iso q{f.x, f.y, s};
        float cx = std::cos(u.face), cy = std::sin(u.face);
        auto at = [&](float along, float side, float z) { return q(cx * along - cy * side, cy * along + cx * side, z); };
        Color wood = Color::hex(0x8A6440).lit(light), darkW = Color::hex(0x553B26).lit(light);
        auto wheel = [&](float along, float side) {
            P w = at(along, side, 0.14f);
            c.ellipse(w, 4.8f * s, 5.2f * s, darkW, 12);
            c.ellipse(w, 1.8f * s, 2 * s, wood.lit(1.2f), 8);
            float a = u.walk * 0.6f;
            c.line({w.x - std::cos(a) * 4 * s, w.y - std::sin(a) * 4 * s}, {w.x + std::cos(a) * 4 * s, w.y + std::sin(a) * 4 * s}, 1 * s, wood);
        };
        float nearSide = (cx - cy) >= 0 ? 0.26f : -0.26f;  // the side facing the viewer
        if (cx + cy < 0 && std::abs(cx - cy) < 0.4f) nearSide = 0.26f;
        for (float a : {-0.36f, 0.36f}) wheel(a, -nearSide);
        if (u.kind == Kind::Ram) {
            float push = u.swing * 0.28f;
            c.quad(at(-0.55f, -0.24f, 0.25f), at(0.5f, -0.24f, 0.25f), at(0.5f, 0.24f, 0.25f), at(-0.55f, 0.24f, 0.25f), darkW);
            c.line(at(-0.5f + push, 0, 0.42f), at(0.72f + push, 0, 0.42f), 6.5f * s, wood.lit(0.9f));
            c.ellipse(at(0.74f + push, 0, 0.42f), 4.2f * s, 4.4f * s, Color::hex(0x9AA5AB).lit(light), Color::hex(0x5D676D).lit(light), 11);
            P r0 = at(-0.55f, 0, 0.98f), r1 = at(0.48f, 0, 0.98f);
            c.quad(r0, r1, at(0.52f, -nearSide * 1.35f, 0.5f), at(-0.6f, -nearSide * 1.35f, 0.5f), Color::hex(0xA58B55).lit(light * 0.75f));
            P e0 = at(0.52f, nearSide * 1.35f, 0.5f), e1 = at(-0.6f, nearSide * 1.35f, 0.5f);
            c.quad(r0, r1, e0, e1, Color::hex(0xB99C60).lit(light));
            c.hatch(r0, r1, e0, e1, 6, 1 * s, kInk.fade(0.3f));
            c.quad(mix(r0, r1, 0.38f), mix(r0, r1, 0.62f), mix(e1, e0, 0.62f), mix(e1, e0, 0.38f), tm.lit(light));
        } else {
            c.quad(at(-0.5f, -0.24f, 0.28f), at(0.45f, -0.24f, 0.28f), at(0.45f, 0.24f, 0.28f), at(-0.5f, 0.24f, 0.28f), wood);
            c.line(at(0.1f, -0.22f, 0.28f), at(0.1f, 0, 0.8f), 2.8f * s, darkW);
            c.line(at(0.1f, 0.22f, 0.28f), at(0.1f, 0, 0.8f), 2.8f * s, darkW);
            float a = 2.5f - u.swing * 1.5f;  // throwing arm
            P pivot = at(0.1f, 0, 0.8f), tip = at(0.1f + std::cos(a) * 0.72f, 0, 0.8f + std::sin(a) * 0.72f);
            c.line(at(0.1f - std::cos(a) * 0.3f, 0, 0.8f - std::sin(a) * 0.3f), tip, 2.8f * s, wood.lit(1.15f));
            c.ellipse(pivot, 2.4f * s, 2.4f * s, darkW, 8);
            c.ellipse(tip, 4.4f * s, 4.2f * s, resColor(Res::Clay).lit(light), resColor(Res::Clay).lit(light * 0.7f), 10);
            c.tri({tip.x - 2 * s, tip.y - 3 * s}, {tip.x + 2 * s, tip.y - 3 * s}, {tip.x + std::sin(u.walk * 3) * s, tip.y - 9 * s}, Color::hex(0xF2A33A));
            c.quad(at(-0.5f, nearSide, 0.45f), at(0.3f, nearSide, 0.45f), at(0.3f, nearSide, 0.2f), at(-0.5f, nearSide, 0.2f), tm.lit(light));
        }
        for (float a : {-0.36f, 0.36f}) wheel(a, nearSide * 1.1f);
        return;
    }
    c.ellipse({f.x + 1.5f * s, f.y}, 7.5f * s, 3.2f * s, shade, none, 12);
    person(c, f, s, u, tm, light, true);
}

// ------------------------------------------------------------ icons

void resIcon(Canvas& c, P m, float s, Res r) {
    Color col = resColor(r);
    switch (r) {
        case Res::Food:
            for (int i = -1; i <= 1; i++) {
                c.line({m.x + i * 1.5f * s, m.y + 7 * s}, {m.x + i * 4 * s, m.y - 2 * s}, 1.3f * s, col.lit(0.7f));
                c.ellipse({m.x + i * 4.4f * s, m.y - 4 * s}, 2.1f * s, 4.4f * s, col.lit(i ? 0.9f : 1.1f), 9);
            }
            break;
        case Res::Timber:
            for (int i = 0; i < 3; i++) {
                P a{m.x + (i == 2 ? 0.0f : (i ? 4.0f : -4.0f)) * s, m.y + (i == 2 ? -3.4f : 3.4f) * s};
                c.ellipse(a, 4.2f * s, 4.2f * s, col.lit(0.65f), 12);
                c.ellipse(a, 3.1f * s, 3.1f * s, Color::hex(0xD3A870), 12);
                c.ellipse(a, 1.4f * s, 1.4f * s, col, 8);
            }
            break;
        case Res::Clay:
            c.quad({m.x - 4 * s, m.y - 6 * s}, {m.x + 4 * s, m.y - 6 * s}, {m.x + 3 * s, m.y - 3 * s}, {m.x - 3 * s, m.y - 3 * s}, col.lit(1.1f));
            c.ellipse({m.x, m.y + 1.5f * s}, 6.4f * s, 5.6f * s, col.lit(1.1f), col.lit(0.75f), 14);
            c.line({m.x - 5.8f * s, m.y}, {m.x + 5.8f * s, m.y}, 1.2f * s, col.lit(0.55f));
            break;
        case Res::Iron:
            c.quad({m.x - 7 * s, m.y + 5 * s}, {m.x + 7 * s, m.y + 5 * s}, {m.x + 4.5f * s, m.y - 1 * s}, {m.x - 4.5f * s, m.y - 1 * s}, col.lit(0.85f));
            c.quad({m.x - 4.5f * s, m.y - 1 * s}, {m.x + 4.5f * s, m.y - 1 * s}, {m.x + 3 * s, m.y - 4 * s}, {m.x - 3 * s, m.y - 4 * s}, col.lit(1.25f));
            break;
        default: break;
    }
}

void techIcon(Canvas& c, P m, float s, Tech t) {
    Color iron = Color::hex(0xB7C1C6), wood = Color::hex(0x8A6440);
    switch (t) {
        case Tech::OakEra: tree(c, {m.x, m.y + 15 * s}, s * 0.95f, 0x22, 1, 0, 1); break;
        case Tech::BrickEra:
            for (int r = 0; r < 3; r++)
                for (int i = 0; i < 2 + (r & 1); i++)
                    c.rect({m.x - 14 * s + i * 14 * s - (r & 1) * 6 * s, m.y - 10 * s + r * 7.5f * s, 12.5f * s, 6 * s}, Color::hex(0xB4614A).lit(0.85f + 0.12f * ((r + i) & 1)));
            break;
        case Tech::Edges: c.line({m.x - 9 * s, m.y + 9 * s}, {m.x - 3 * s, m.y + 3 * s}, 3.6f * s, wood); c.quad({m.x - 5 * s, m.y + 1 * s}, {m.x - 1 * s, m.y + 5 * s}, {m.x + 12 * s, m.y - 9 * s}, {m.x + 11 * s, m.y - 12 * s}, iron); break;
        case Tech::Shot: for (int i = 0; i < 3; i++) c.ellipse({m.x + (i - 1) * 9 * s, m.y + (i == 1 ? -5 : 4) * s}, 5 * s, 5 * s, Color::hex(0xE58A55), Color::hex(0x9A4A2C), 12); break;
        case Tech::Coats: {
            P p[6] = {{m.x - 7 * s, m.y - 11 * s}, {m.x + 7 * s, m.y - 11 * s}, {m.x + 11 * s, m.y - 4 * s}, {m.x + 8 * s, m.y + 11 * s}, {m.x - 8 * s, m.y + 11 * s}, {m.x - 11 * s, m.y - 4 * s}};
            c.poly(p, 6, Color::hex(0xC6B184));
            for (int i = -2; i <= 2; i++) { c.line({m.x + (i * 4 - 4) * s, m.y - 8 * s}, {m.x + (i * 4 + 4) * s, m.y + 9 * s}, 1 * s, kInk.fade(0.5f)); c.line({m.x + (i * 4 + 4) * s, m.y - 8 * s}, {m.x + (i * 4 - 4) * s, m.y + 9 * s}, 1 * s, kInk.fade(0.5f)); }
            break;
        }
        case Tech::Axes: c.line({m.x - 6 * s, m.y + 11 * s}, {m.x + 4 * s, m.y - 10 * s}, 2.8f * s, wood); c.quad({m.x + 1 * s, m.y - 9 * s}, {m.x + 12 * s, m.y - 10 * s}, {m.x + 11 * s, m.y + 3 * s}, {m.x + 1 * s, m.y - 2 * s}, iron); break;
        case Tech::Flails: c.line({m.x - 10 * s, m.y + 10 * s}, {m.x + 3 * s, m.y - 8 * s}, 2.6f * s, wood); c.line({m.x + 3 * s, m.y - 8 * s}, {m.x + 6 * s, m.y - 5 * s}, 1.2f * s, iron); c.line({m.x + 6 * s, m.y - 5 * s}, {m.x + 11 * s, m.y + 8 * s}, 4 * s, wood.lit(1.25f)); break;
        case Tech::Picks: c.line({m.x, m.y + 12 * s}, {m.x, m.y - 8 * s}, 2.8f * s, wood); c.line({m.x - 12 * s, m.y - 3 * s}, {m.x, m.y - 9 * s}, 3 * s, iron); c.line({m.x, m.y - 9 * s}, {m.x + 12 * s, m.y - 3 * s}, 3 * s, iron); break;
        case Tech::Masonry: { Iso q{m.x, m.y - 4 * s, s * 0.42f}; prism(c, q, -0.5f, -0.5f, 0.5f, 0.5f, 0, 1.0f, Color::hex(0xB4614A), 3); c.line({m.x + 8 * s, m.y + 9 * s}, {m.x + 13 * s, m.y - 6 * s}, 2 * s, iron); break; }
        default: break;
    }
}

void kindIcon(Canvas& c, Box b, Kind k, int era, Color tm) {
    if (isBuilding(k)) {
        float n = float(def(k).size);
        float s = b.w / (n * 64 + 14);
        float tall = k == Kind::Tower ? 0.62f : k == Kind::Wall || k == Kind::Gate ? 0.75f : 1.0f;
        s *= tall;
        Iso q{b.x + b.w / 2, b.y + b.h - (n * 32 + 5) * s - 2, s};
        building(c, q, k, era, tm, 1, 0.4f);
        return;
    }
    UnitPose u;
    u.kind = k;
    u.face = 0.1f;
    u.seed = 0;
    float s = b.w / (k == Kind::Rider ? 38.0f : k == Kind::Ram || k == Kind::Firepot ? 50.0f : 32.0f);
    unit(c, {b.x + b.w / 2 - (k == Kind::Rider ? 2 : 0), b.y + b.h * (k == Kind::Ram || k == Kind::Firepot ? 0.78f : 0.9f)}, s, u, tm);
}

}  // namespace fen::art
