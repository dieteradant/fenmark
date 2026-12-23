// Computer opponent. It issues the same commands a person can and gets no free resources.
// Its one advantage: it knows where the rival holds stand.
#pragma once
#include "world.h"

namespace fen {

enum class Skill { Gentle, Steady, Fierce };

class Ai {
public:
    Ai(int player, Skill skill) : p_(player), skill_(skill) {}
    void think(World& w);  // call every tick; it paces itself
    Skill skill() const { return skill_; }
    int player() const { return p_; }

private:
    friend struct SaveIO;
    struct View {
        std::vector<Entity*> workers, army, buildings, sites;
        std::array<int, kKindCount> have{}, all{};  // complete / including foundations
        Entity* hall = nullptr;
    };
    View look(World& w) const;
    void economy(World& w, View& v);
    void assign(World& w, View& v);
    void war(World& w, View& v);
    bool place(World& w, View& v, Kind k, Vec2 near, int minR, int maxR);
    int foodTile(World& w, const View& v) const;

    int p_;
    Skill skill_;
    int wave_ = 0;
    int nextWaveAt_ = 0;
    int sent_ = 0;
    std::vector<EntityId> strike_;
    Rng rng_{77};
};

}  // namespace fen
