#include "mapgen.h"

namespace fen {

float MapGen::lattice(int x, int y, uint32_t salt) const {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + salt * 2246822519u + uint32_t(seed);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return float(h & 0xFFFFFF) / float(0xFFFFFF);
}

float MapGen::noise(float x, float y, uint32_t salt) const {
    float total = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < 3; o++) {
        int xi = int(std::floor(x)), yi = int(std::floor(y));
        float fx = x - xi, fy = y - yi;
        fx = fx * fx * (3 - 2 * fx);
        fy = fy * fy * (3 - 2 * fy);
        uint32_t s = salt + uint32_t(o) * 17;
        float a = lattice(xi, yi, s), b = lattice(xi + 1, yi, s);
        float c = lattice(xi, yi + 1, s), d = lattice(xi + 1, yi + 1, s);
        total += amp * ((a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy);
        norm += amp;
        amp *= 0.5f;
        x *= 2.03f;
        y *= 2.03f;
    }
    return total / norm;
}

void MapGen::run() {
    const int n = w.n_;
    const float mid = n * 0.5f;
    Rng& rng = w.rng_;

    // Holds sit evenly around the mere so nobody gets a better seat.
    float spin = rng.unit() * 6.2831f;
    if (w.cfg_.players == 2) spin = 0.785f + (rng.unit() - 0.5f) * 0.7f;
    for (int p = 0; p < w.cfg_.players; p++) {
        float a = spin + 6.2831853f * p / w.cfg_.players;
        float r = mid - 13;
        w.players_[size_t(p)].start = {std::floor(mid + std::cos(a) * r), std::floor(mid + std::sin(a) * r)};
    }

    auto startDist = [&](float x, float y) {
        float best = 1e9f;
        for (int p = 0; p < w.cfg_.players; p++) best = std::min(best, dist(w.players_[size_t(p)].start, {x, y}));
        return best;
    };

    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            Tile& t = w.tiles_[size_t(w.idx(x, y))];
            t.variant = uint8_t(rng.next() & 0xFF);
            float d = dist({float(x), float(y)}, {mid, mid}) / mid;
            float wet = noise(x / 13.0f, y / 13.0f, 1) + 0.20f * std::max(0.0f, 1.0f - d * 1.5f);
            wet -= 0.7f * std::max(0.0f, 1.0f - startDist(float(x), float(y)) / 17.0f);
            if (wet > 0.66f) t.terrain = Terrain::Water;
            else if (wet > 0.565f) t.terrain = Terrain::Fen;
            else t.terrain = noise(x / 9.0f, y / 9.0f, 5) > 0.56f ? Terrain::Heath : Terrain::Meadow;

            float wood = noise(x / 8.0f, y / 8.0f, 9);
            if (t.terrain <= Terrain::Heath && wood > 0.585f && startDist(float(x), float(y)) > 11 && rng.unit() < 0.88f) {
                t.res = Res::Timber;
                t.amount = 110;
            }
        }

    // Guaranteed fords from every hold to the middle. These are fen, so the tide slows them.
    for (int p = 0; p < w.cfg_.players; p++) {
        Vec2 s = w.players_[size_t(p)].start, d = Vec2{mid, mid} - s;
        int steps = int(d.len() * 2);
        for (int i = 0; i <= steps; i++) {
            Vec2 c = s + d * (float(i) / steps);
            c.x += std::sin(i * 0.11f + p) * 2.5f * std::min(1.0f, float(steps - i) / 20);
            for (int oy = -2; oy <= 2; oy++)
                for (int ox = -2; ox <= 2; ox++) {
                    int x = int(c.x) + ox, y = int(c.y) + oy;
                    if (!w.inMap(x, y) || ox * ox + oy * oy > 5) continue;
                    Tile& t = w.tiles_[size_t(w.idx(x, y))];
                    if (t.terrain == Terrain::Water) t.terrain = Terrain::Fen;
                    t.res = Res::None;
                    t.amount = 0;
                }
        }
    }

    for (int p = 0; p < w.cfg_.players; p++) {
        Vec2 s = w.players_[size_t(p)].start;
        Vec2 toMid = Vec2{mid, mid} - s;
        float a0 = std::atan2(toMid.y, toMid.x);
        // Same distances for everyone; only the side they fall on differs.
        float side = rng.unit() < 0.5f ? 1.0f : -1.0f;
        cluster(s, a0 + side * 0.9f, 7.0f, Res::Food, 7, 150);
        cluster(s, a0 - side * 0.8f, 8.5f, Res::Clay, 7, 450);
        cluster(s, a0 + side * 1.9f, 9.5f, Res::Iron, 7, 450);
        cluster(s, a0 - side * 1.7f, 9.0f, Res::Timber, 26, 110);
        cluster(s, a0 + side * 2.7f, 9.5f, Res::Timber, 24, 110);
    }

    // Contested deposits.
    int extra = 6 + w.cfg_.players * 4;
    for (int i = 0, tries = 0; i < extra && tries < 4000; tries++) {
        int x = rng.range(4, n - 5), y = rng.range(4, n - 5);
        if (w.tile(x, y).terrain > Terrain::Heath || startDist(float(x), float(y)) < 18) continue;
        Res r = i % 3 == 0 ? Res::Food : i % 3 == 1 ? Res::Iron : Res::Clay;
        cluster({float(x), float(y)}, 0, 0, r, 6, r == Res::Food ? 170 : 600);
        i++;
    }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) w.refreshBlock(x, y);
    hills();
}

// Comes last and draws nothing from the match's own dice, so the rest of a map is the same
// with hills or without. Holds stand on level ground, each with a hill of its own in reach.
void MapGen::hills() {
    const int n = w.n_;
    auto raise = [&](int x, int y, int to) {
        if (!w.inMap(x, y)) return;
        for (int p = 0; p < w.cfg_.players; p++) if (dist(w.players_[size_t(p)].start, {x + 0.5f, y + 0.5f}) < 13) return;
        uint8_t& l = w.level_[size_t(w.idx(x, y))];
        l = std::max(l, uint8_t(std::clamp(to, 0, kMaxLevel)));
    };
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float h = noise(x / 11.0f, y / 11.0f, 31);
            raise(x, y, h > 0.68f ? 3 : h > 0.62f ? 2 : h > 0.56f ? 1 : 0);
        }
    for (int p = 0; p < w.cfg_.players; p++) {
        Vec2 s = w.players_[size_t(p)].start, best = s;
        int most = -1;
        for (int i = 0; i < 48; i++) {  // the driest and most open spot at about the usual distance
            float a = float(i % 16) * 0.3927f, far = 18.5f + 2.0f * float(i / 16);
            Vec2 at = s + Vec2{std::floor(std::cos(a) * far), std::floor(std::sin(a) * far)};
            int dry = 0;
            for (int y = -6; y <= 6; y++)
                for (int x = -6; x <= 6; x++) {
                    if (!w.inMap(int(at.x) + x, int(at.y) + y)) continue;
                    const Tile& t = w.tile(int(at.x) + x, int(at.y) + y);
                    if (t.terrain > Terrain::Heath) continue;
                    dry++;
                    if (t.res == Res::None && std::max(std::abs(x), std::abs(y)) <= 3) dry += 2;
                }
            if (dry > most) { most = dry; best = at; }
        }
        for (int y = -7; y <= 7; y++)  // a flat crown, broad enough for a tower or two
            for (int x = -7; x <= 7; x++) raise(int(best.x) + x, int(best.y) + y, int(5.0f - Vec2{float(x), float(y)}.len() / 1.7f));
    }
    w.settleHills();
}

void MapGen::cluster(Vec2 s, float angle, float d, Res r, int count, int amount) {
    int cx = int(s.x + std::cos(angle) * d), cy = int(s.y + std::sin(angle) * d);
    cx = std::clamp(cx, 2, w.n_ - 3);
    cy = std::clamp(cy, 2, w.n_ - 3);
    // Nearest tiles first, with jitter so clusters look natural.
    std::vector<std::pair<float, int>> spots;
    for (int y = cy - 6; y <= cy + 6; y++)
        for (int x = cx - 6; x <= cx + 6; x++) {
            if (!w.inMap(x, y)) continue;
            const Tile& t = w.tile(x, y);
            if (t.terrain == Terrain::Water || (t.res != Res::None && t.res != Res::Timber)) continue;
            if (d > 0 && dist({x + 0.5f, y + 0.5f}, s) < 5.0f) continue;
            spots.push_back({dist({float(x), float(y)}, {float(cx), float(cy)}) + w.rng_.unit() * 1.1f, w.idx(x, y)});
        }
    std::sort(spots.begin(), spots.end());
    for (int i = 0; i < count && i < int(spots.size()); i++) {
        Tile& t = w.tiles_[size_t(spots[size_t(i)].second)];
        t.res = r;
        t.amount = int16_t(amount);
        if (t.terrain == Terrain::Fen) t.terrain = Terrain::Meadow;
    }
}

}  // namespace fen
