// The campaign: linked chapters, each with its own ground, goals and events. A Mission
// watches a World from outside and decides when the chapter is won or lost. It works only
// from its own state and the world, so a reloaded chapter carries on exactly.
#pragma once
#include <memory>
#include <string>

#include "ai.h"
#include "world.h"

namespace fen {

struct Chapter {
    const char* title;
    const char* brief;   // the story so far and what to do
    const char* advice;
    const char* won;
    const char* lost;
    int players;         // seats on the map, ours included
    int size;
    uint64_t seed;
    float dry, wet;      // seconds the tide stays out and in
    uint8_t campers;     // bit p set = player p has no Moothall to lose
};

struct Goal { std::string text; bool done = false; };
struct Marker { Vec2 pos; float radius; };
struct Word { std::string text; Vec2 pos; bool hasPos, grave; };

class Mission {
public:
    static constexpr int kChapters = 6;
    static const Chapter& chapter(int i);

    Mission() = default;
    Mission(int chapter, Skill skill, std::unique_ptr<World>& w, std::vector<Ai>& ais);  // sets the stage
    bool resume(World& w);  // after loading; false if this state does not fit the world
    void tick(World& w);    // call after every World::tick

    int index() const { return chapter_; }
    Skill skill() const { return skill_; }
    const Chapter& about() const { return chapter(chapter_); }
    int outcome() const { return outcome_; }  // 1 won, -1 lost, 0 undecided
    const std::vector<Goal>& goals() const { return goals_; }
    const std::vector<Marker>& markers() const { return markers_; }
    std::vector<Word> words;  // news for the player, drained by the front end

    template <class Ar> friend void io(Ar& ar, Mission& m);

private:
    using Party = std::vector<std::pair<Kind, int>>;
    void judge(World& w);
    void raid(World& w, Vec2 from, const Party& who, const char* news);
    void drive(World& w);
    void goal(int i, const std::string& text, bool now);  // once met, a goal stays met
    bool all() const;
    int some(int n) const;  // scales a number of enemies by skill
    void say(const std::string& s, bool grave = false) { words.push_back({s, {}, false, grave}); }
    void say(const std::string& s, Vec2 at, bool grave) { words.push_back({s, at, true, grave}); }

    int chapter_ = 0;
    Skill skill_ = Skill::Steady;
    int outcome_ = 0;
    uint32_t met_ = 0;               // bit per goal
    int stage_ = 0;                  // raids sent, or families found (bits)
    std::vector<EntityId> raiders_;  // sent against us, as opposed to standing guard
    std::vector<EntityId> marks_;    // buildings the goals speak of
    std::vector<Vec2> places_;
    std::vector<Goal> goals_;        // worked out afresh
    std::vector<Marker> markers_;
};

}  // namespace fen
