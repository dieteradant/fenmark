// Packs a whole match, computer players included, so that a loaded match carries on
// exactly as the original would have.
#pragma once
#include <memory>

#include "ai.h"
#include "archive.h"
#include "mission.h"
#include "world.h"

namespace fen {

template <class Ar>
void io(Ar& ar, Vec2& v) { io(ar, v.x); io(ar, v.y); }

std::vector<uint8_t> packMatch(const World& w, const std::vector<Ai>& ais);
// Returns false, leaving the outputs alone, if the data does not describe a sound match.
bool unpackMatch(const std::vector<uint8_t>& data, std::unique_ptr<World>& w, std::vector<Ai>& ais);

// A campaign chapter's own state, saved beside its match.
template <class Ar>
void io(Ar& ar, Mission& m) {
    io(ar, m.chapter_); io(ar, m.skill_); io(ar, m.outcome_); io(ar, m.met_); io(ar, m.stage_);
    io(ar, m.raiders_); io(ar, m.marks_); io(ar, m.places_);
}

}  // namespace fen
