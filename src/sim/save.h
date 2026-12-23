// Packs a whole match, computer players included, so that a loaded match carries on
// exactly as the original would have.
#pragma once
#include <memory>

#include "ai.h"
#include "archive.h"
#include "world.h"

namespace fen {

template <class Ar>
void io(Ar& ar, Vec2& v) { io(ar, v.x); io(ar, v.y); }

std::vector<uint8_t> packMatch(const World& w, const std::vector<Ai>& ais);
// Returns false, leaving the outputs alone, if the data does not describe a sound match.
bool unpackMatch(const std::vector<uint8_t>& data, std::unique_ptr<World>& w, std::vector<Ai>& ais);

}  // namespace fen
