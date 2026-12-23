#pragma once
#include "world.h"

namespace fen {

struct MapGen {
    World& w;
    uint64_t seed;
    void run();

private:
    float lattice(int x, int y, uint32_t salt) const;
    float noise(float x, float y, uint32_t salt) const;
    void hills();
    void cluster(Vec2 start, float angle, float d, Res r, int count, int amount);

public:
    MapGen(World& world, uint64_t s) : w(world), seed(s) {}
};

}  // namespace fen
