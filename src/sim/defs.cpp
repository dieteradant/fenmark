#include "defs.h"

namespace fen {

const char* resName(Res r) {
    static const char* n[] = {"Food", "Timber", "Clay", "Iron", "-"};
    return n[int(r)];
}

const char* eraName(int era) {
    static const char* n[] = {"Reed Era", "Oak Era", "Brick Era"};
    return n[std::clamp(era, 0, 2)];
}

using A = Armor;
using K = Kind;

// name, blurb, {food,timber,clay,iron}, time, era, hp, speed, atk, range, cooldown,
// armor, shotArmor, sight, class, bonusVs, bonus, size, popGive, trainedAt
static const Def kDefs[kKindCount] = {
    {"Fenner", "Gathers, builds and repairs", {50, 0, 0, 0}, 15, 0, 40, 1.55f, 3, 0, 1.6f, 0, 0, 6, A::Light, A::Light, 0, 0, 0, K::Moothall},
    {"Spearhand", "Cheap foot, strong against riders", {45, 25, 0, 0}, 14, 0, 58, 1.5f, 5, 0, 1.4f, 0, 0, 6, A::Foot, A::Mounted, 13, 0, 0, K::MusterYard},
    {"Slinger", "Clay shot from range, weak up close", {30, 0, 30, 0}, 15, 0, 34, 1.55f, 5, 5.0f, 1.7f, 0, 0, 7.5f, A::Light, A::Foot, 2, 0, 0, K::SlingGreen},
    {"Marsh Rider", "Fast raider, runs down slingers", {75, 0, 0, 35}, 19, 1, 95, 2.6f, 9, 0, 1.5f, 1, 2, 8, A::Mounted, A::Light, 3, 0, 0, K::Stable},
    {"Warden", "Heavy foot in iron and quilt", {60, 0, 0, 45}, 18, 2, 105, 1.35f, 11, 0, 1.5f, 3, 2, 6, A::Foot, A::Building, 4, 0, 0, K::MusterYard},
    {"Log Ram", "Breaks buildings, helpless against foot", {0, 140, 0, 50}, 26, 1, 190, 0.95f, 4, 0, 2.6f, 0, 9, 5, A::Siege, A::Building, 62, 0, 0, K::Workshop},
    {"Firepot", "Lobs burning clay pots, splash damage", {0, 120, 110, 40}, 30, 2, 65, 0.9f, 24, 8.0f, 4.2f, 0, 3, 9, A::Siege, A::Building, 30, 0, 0, K::Workshop},

    {"Moothall", "Heart of a hold. Lose them all and you are out", {0, 300, 220, 0}, 80, 1, 1800, 0, 7, 6.5f, 1.3f, 3, 8, 10, A::Building, A::Light, 0, 4, 8, K::Count},
    {"Cottage", "Houses 6 more people", {0, 35, 0, 0}, 16, 0, 420, 0, 0, 0, 1, 1, 7, 4, A::Building, A::Light, 0, 2, 6, K::Count},
    {"Storehouse", "Drop-off point. Place beside resources", {0, 80, 0, 0}, 18, 0, 480, 0, 0, 0, 1, 1, 7, 5, A::Building, A::Light, 0, 2, 0, K::Count},
    {"Barley Plot", "Steady food for one Fenner. Richer beside fen", {0, 50, 0, 0}, 9, 0, 160, 0, 0, 0, 1, 0, 3, 3, A::Building, A::Light, 0, 2, 0, K::Count},
    {"Muster Yard", "Trains Spearhands, later Wardens", {0, 140, 0, 0}, 30, 0, 950, 0, 0, 0, 1, 1, 7, 6, A::Building, A::Light, 0, 3, 0, K::Count},
    {"Sling Green", "Trains Slingers", {0, 120, 30, 0}, 30, 0, 850, 0, 0, 0, 1, 1, 7, 6, A::Building, A::Light, 0, 3, 0, K::Count},
    {"Stable", "Trains Marsh Riders", {0, 160, 0, 0}, 32, 1, 950, 0, 0, 0, 1, 1, 7, 6, A::Building, A::Light, 0, 3, 0, K::Count},
    {"Workshop", "Builds Log Rams, later Firepots", {0, 180, 40, 0}, 34, 1, 900, 0, 0, 0, 1, 1, 7, 6, A::Building, A::Light, 0, 3, 0, K::Count},
    {"Smithy", "Better arms, coats and tools", {0, 120, 60, 0}, 28, 1, 850, 0, 0, 0, 1, 1, 7, 6, A::Building, A::Light, 0, 3, 0, K::Count},
    {"Watchtower", "Shoots at enemies in range", {0, 50, 120, 0}, 30, 1, 800, 0, 8, 7.5f, 1.4f, 3, 9, 10, A::Building, A::Light, 0, 2, 0, K::Count},
    {"Wall", "Drag to lay a line", {0, 4, 2, 0}, 4, 0, 420, 0, 0, 0, 1, 4, 9, 2, A::Building, A::Light, 0, 1, 0, K::Count},
    {"Gate", "Opens only for your own people", {0, 25, 10, 0}, 8, 0, 520, 0, 0, 0, 1, 4, 9, 3, A::Building, A::Light, 0, 1, 0, K::Count},
};

static const TechDef kTechs[kTechCount] = {
    {"Oak Era", "Stable, Smithy, Workshop, Watchtower, new Moothalls", {400, 100, 0, 0}, 45, 0, 1, K::Moothall},
    {"Brick Era", "Wardens, Firepots and second-level smithing", {700, 0, 200, 250}, 60, 1, 1, K::Moothall},
    {"Keen Edges", "+2 attack for foot and riders", {120, 0, 0, 90}, 28, 1, 2, K::Smithy},
    {"Fired Shot", "+1 attack and range for slingers and towers", {80, 0, 120, 30}, 28, 1, 2, K::Smithy},
    {"Quilted Coats", "+1 armor for all soldiers", {140, 0, 0, 80}, 30, 1, 2, K::Smithy},
    {"Broad Axes", "Timber gathered 20% faster", {80, 60, 0, 0}, 22, 0, 2, K::Storehouse},
    {"Threshing Flails", "Food gathered 20% faster", {60, 90, 0, 0}, 22, 0, 2, K::Storehouse},
    {"Iron Picks", "Clay and iron gathered 20% faster", {90, 60, 0, 0}, 22, 0, 2, K::Storehouse},
    {"Fen Masonry", "+25% building health", {0, 100, 160, 0}, 32, 1, 2, K::Smithy},
};

const Def& def(Kind k) { return kDefs[int(k)]; }
const TechDef& techDef(Tech t) { return kTechs[int(t)]; }

}  // namespace fen
