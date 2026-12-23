// Path finding: A* over tiles with string pulling, plus collision-aware stepping.
#include <queue>

#include "world.h"

namespace fen {

void World::setGoal(Entity& e, TileRect r, bool adjacent, Vec2 exact) {
    e.goal = r;
    e.goalAdjacent = adjacent;
    e.goalPos = exact;
    if (e.ps != PathState::Pending) pathQueue_.push_back(e.id);
    e.ps = PathState::Pending;  // keeps walking its old path until served
}

void World::goTo(Entity& e, Vec2 p) {
    p.x = std::clamp(p.x, 0.3f, n_ - 0.3f);
    p.y = std::clamp(p.y, 0.3f, n_ - 0.3f);
    setGoal(e, {int(p.x), int(p.y), 1, 1}, false, p);
}

void World::servicePaths() {
    // Budgeted by tiles searched, so a crowd of hopeless requests cannot stall a tick.
    int budget = 26000;
    size_t i = 0;
    for (; i < pathQueue_.size() && budget > 0; i++) {
        Entity* e = get(pathQueue_[i]);
        if (!e || e->ps != PathState::Pending) continue;
        std::vector<Vec2> out;
        bool partial = false;
        expanded_ = 0;
        findPath(*e, out, partial);
        budget -= expanded_ + 40;
        e->path = std::move(out);
        e->pathAt = 0;
        e->partial = partial;
        e->stuck = 0;
        e->ps = e->path.empty() ? PathState::Arrived : PathState::Following;
    }
    pathQueue_.erase(pathQueue_.begin(), pathQueue_.begin() + long(i));
}

bool World::findPath(const Entity& e, std::vector<Vec2>& out, bool& partial) {
    const int p = e.owner;
    const int start = tileOf(e.pos);
    const TileRect& r = e.goal;
    const float fenCost = 1.0f + 1.3f * flood();

    auto heur = [&](int x, int y) {
        int dx = std::max({r.x - x, 0, x - (r.x + r.w - 1)});
        int dy = std::max({r.y - y, 0, y - (r.y + r.h - 1)});
        return float(std::max(dx, dy)) + 0.4142f * float(std::min(dx, dy));
    };
    auto isGoal = [&](int x, int y) {
        if (!e.goalAdjacent) return r.has(x, y);
        return x >= r.x - 1 && y >= r.y - 1 && x <= r.x + r.w && y <= r.y + r.h;
    };

    if (++stampNow_ == 0) {
        std::fill(stamp_.begin(), stamp_.end(), 0u);
        std::fill(closed_.begin(), closed_.end(), 0u);
        stampNow_ = 1;
    }
    using Node = std::pair<float, int>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;
    g_[size_t(start)] = 0;
    from_[size_t(start)] = -1;
    stamp_[size_t(start)] = stampNow_;
    open.push({heur(start % n_, start / n_), start});
    int best = start, found = -1;
    float bestH = heur(start % n_, start / n_);

    static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const int DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    while (!open.empty()) {
        int cur = open.top().second;
        open.pop();
        if (closed_[size_t(cur)] == stampNow_) continue;
        closed_[size_t(cur)] = stampNow_;
        expanded_++;
        int cx = cur % n_, cy = cur / n_;
        if (isGoal(cx, cy)) { found = cur; break; }
        float h = heur(cx, cy);
        if (h < bestH) { bestH = h; best = cur; }
        for (int d = 0; d < 8; d++) {
            int nx = cx + DX[d], ny = cy + DY[d];
            if (!passable(nx, ny, p)) continue;
            if (d >= 4 && (!passable(cx, ny, p) || !passable(nx, cy, p))) continue;
            size_t ni = size_t(idx(nx, ny));
            if (closed_[ni] == stampNow_) continue;
            float step = (d >= 4 ? 1.4142f : 1.0f) * (tiles_[ni].terrain == Terrain::Fen ? fenCost : steep(nx, ny) ? 1.25f : 1.0f);
            float ng = g_[size_t(cur)] + step;
            if (stamp_[ni] != stampNow_ || ng < g_[ni]) {
                stamp_[ni] = stampNow_;
                g_[ni] = ng;
                from_[ni] = cur;
                open.push({ng + heur(nx, ny), int(ni)});
            }
        }
    }
    partial = found < 0;
    int end = partial ? best : found;
    if (end == start) {
        if (!partial && !e.goalAdjacent) out.push_back(e.goalPos);
        return !partial;
    }

    std::vector<Vec2> raw;
    for (int i = end; i != start && i >= 0; i = from_[size_t(i)]) raw.push_back({i % n_ + 0.5f, i / n_ + 0.5f});
    std::reverse(raw.begin(), raw.end());
    if (!partial && !e.goalAdjacent) raw.back() = e.goalPos;

    // String pulling: skip waypoints that can be reached in a straight line.
    Vec2 at = e.pos;
    size_t i = 0;
    while (i < raw.size()) {
        size_t far = i;
        for (size_t j = i + 1; j < raw.size() && j < i + 14; j++) {
            if (!lineClear(at, raw[j], p)) break;
            far = j;
        }
        out.push_back(raw[far]);
        at = raw[far];
        i = far + 1;
    }
    return !partial;
}

bool World::lineClear(Vec2 a, Vec2 b, int p, bool minding) const {
    Vec2 d = b - a;
    float len = d.len();
    if (len < 0.01f) return true;
    Vec2 side{-d.y / len * 0.27f, d.x / len * 0.27f};
    bool wetOk = flood() < 0.2f || tile(tileOf(a)).terrain == Terrain::Fen;
    bool climbOk = !minding || !hilly_ || steep(int(a.x), int(a.y));
    int steps = int(len / 0.25f) + 1;
    for (int i = 1; i <= steps; i++) {
        Vec2 c = a + d * (float(i) / steps);
        for (Vec2 q : {c + side, c - side})
            if (!passable(int(std::floor(q.x)), int(std::floor(q.y)), p)) return false;
        if (!wetOk && tile(tileOf(c)).terrain == Terrain::Fen) return false;
        if (!climbOk && steep(int(c.x), int(c.y))) return false;
    }
    return true;
}

// Moves a unit, sliding along obstacles. Returns false if it could not move at all.
bool World::shift(Entity& e, Vec2 d) {
    auto ok = [&](Vec2 to) {
        if (to.x < 0.1f || to.y < 0.1f || to.x > n_ - 0.1f || to.y > n_ - 0.1f) return false;
        int fx = int(e.pos.x), fy = int(e.pos.y), tx = int(to.x), ty = int(to.y);
        if (fx == tx && fy == ty) return true;
        if (!passable(tx, ty, e.owner)) return false;
        // Never squeeze through a diagonal gap between two blocked tiles.
        return fx == tx || fy == ty || passable(fx, ty, e.owner) || passable(tx, fy, e.owner);
    };
    if (ok(e.pos + d)) { e.pos = e.pos + d; return true; }
    if (ok({e.pos.x + d.x, e.pos.y}) && std::abs(d.x) > 0.002f) { e.pos.x += d.x; return true; }
    if (ok({e.pos.x, e.pos.y + d.y}) && std::abs(d.y) > 0.002f) { e.pos.y += d.y; return true; }
    return false;
}

void World::advance(Entity& e) {
    if (e.pathAt >= e.path.size()) {
        if (e.ps == PathState::Following) e.ps = PathState::Arrived;
        return;
    }
    float speed = def(e.kind).speed * kDt;
    if (tile(tileOf(e.pos)).terrain == Terrain::Fen) speed *= 1.0f - 0.55f * flood();
    if (hilly_ && steep(int(e.pos.x), int(e.pos.y))) {
        Vec2 to = e.path[e.pathAt] - e.pos;
        float len = to.len();
        if (len > 0.01f && height(e.pos + to * (0.3f / len)) > height(e.pos) + 0.05f) speed *= kClimb;
    }
    Vec2 before = e.pos;
    float left = speed;
    while (left > 0.0001f && e.pathAt < e.path.size()) {
        Vec2 d = e.path[e.pathAt] - e.pos;
        float len = d.len();
        if (len <= left) {
            if (!shift(e, d)) break;
            left -= len;
            e.pathAt++;
        } else {
            if (!shift(e, d * (left / len))) break;
            left = 0;
        }
    }
    Vec2 moved = e.pos - before;
    if (moved.len() > 0.004f) e.face = std::atan2(moved.y, moved.x);
    // Little real progress toward the waypoint: count toward a repath.
    bool last = e.pathAt + 1 >= e.path.size();
    if (moved.len() < speed * 0.3f) e.stuck += 2;
    else if (e.stuck > 0) e.stuck--;
    // Close enough to a crowded destination counts as there.
    if (last && e.pathAt < e.path.size() && dist(e.pos, e.path.back()) < 0.12f) e.pathAt = e.path.size();
    if (e.pathAt >= e.path.size() && e.ps == PathState::Following) e.ps = PathState::Arrived;
    if (e.stuck > 24 && e.ps == PathState::Following) {
        e.stuck = 0;
        if (++e.fails > 5) { e.ps = PathState::Arrived; e.partial = true; e.path.clear(); e.pathAt = 0; }
        else setGoal(e, e.goal, e.goalAdjacent, e.goalPos);
    }
}

static bool ghostly(const Entity& e) {
    // Working Fenners pass through each other so gathering lines never jam.
    return e.kind == Kind::Fenner && (e.order == Order::Gather || e.order == Order::Return || e.order == Order::Build);
}

static float bodyRadius(Kind k) {
    switch (k) {
        case Kind::Rider: return 0.34f;
        case Kind::Ram: case Kind::Firepot: return 0.44f;
        default: return 0.25f;
    }
}

void World::separate() {
    for (EntityId id : active_) {
        Entity* e = get(id);
        if (!e || isBuilding(e->kind)) continue;
        bool eg = ghostly(*e);
        Vec2 push{};
        forNear(e->pos, 1.0f, [&](Entity& o) {
            if (o.id == e->id) return;
            bool both = eg && ghostly(o);
            if (both && !(e->working && o.working)) return;
            if (eg != ghostly(o) && eg) return;
            float want = (bodyRadius(e->kind) + bodyRadius(o.kind)) * (both ? 0.7f : 1.0f);
            Vec2 d = e->pos - o.pos;
            float len = d.len();
            if (len >= want) return;
            if (len < 0.001f) {
                float a = float((e->id * 2654435761u) >> 16 & 1023) * 0.00614f;
                d = {std::cos(a), std::sin(a)};
                len = 1;
            }
            // Units that are fighting hold their ground more than those walking by.
            float give = e->ps == PathState::Following ? 0.45f : o.ps == PathState::Following ? 0.30f : 0.22f;
            if (e->order == Order::Idle && !e->target && o.owner != e->owner) give = 0.05f;
            push = push + d * ((want - std::min(len, want)) / len * give);
        });
        float l = push.len();
        if (l < 0.002f) continue;
        if (l > 0.09f) push = push * (0.09f / l);
        shift(*e, push);
    }
}

}  // namespace fen
