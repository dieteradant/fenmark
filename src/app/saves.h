// Save files on disk: one file per slot, checksummed, replaced atomically.
#pragma once
#include <string>
#include <vector>

#include "sim/save.h"

namespace fen {

// Raise these when the saved layout changes. A file is marked with the oldest layout that
// holds it, so earlier Fenmarks open what they can and turn the rest away politely:
// 1.2 reads flat matches, 1.3 also flat chapters. Those with hills need 1.4.
constexpr uint32_t kSaveVersion = 1, kChapterVersion = 2, kHillyVersion = 3, kHillyChapterVersion = 4;

struct SaveInfo {
    int64_t savedAt = 0;  // unix seconds
    int64_t ticks = 0;
    int era = 0, pop = 0, rivals = 1, skill = 1;
    int chapter = -1;     // campaign chapter, or -1 for an ordinary match
    bool hilly = false;   // only needed when writing
};

struct SaveSlot {
    std::string slot;     // file stem
    std::string name;     // shown to the player
    bool used = false;
    const char* fault = nullptr;  // why a used slot cannot be loaded
    SaveInfo info;
};

class Saves {
public:
    void open(const std::string& dir) { dir_ = dir; }  // empty = saving is switched off
    bool enabled() const { return !dir_.empty(); }
    bool write(const std::string& slot, const SaveInfo& info, const std::vector<uint8_t>& body) const;
    // Returns nullptr on success, or the reason it could not be read.
    const char* read(const std::string& slot, SaveInfo& info, std::vector<uint8_t>& body) const;
    bool exists(const std::string& slot) const;
    std::vector<SaveSlot> list() const;  // all slots in a fixed order

private:
    std::string path(const std::string& slot) const { return dir_ + slot + ".fenmark"; }
    std::string dir_;
};

}  // namespace fen
