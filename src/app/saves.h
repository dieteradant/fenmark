// Save files on disk: one file per slot, checksummed, replaced atomically.
#pragma once
#include <string>
#include <vector>

#include "sim/save.h"

namespace fen {

constexpr uint32_t kSaveVersion = 1;  // raise when the saved layout changes

struct SaveInfo {
    int64_t savedAt = 0;  // unix seconds
    int64_t ticks = 0;
    int era = 0, pop = 0, rivals = 1, skill = 1;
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
    std::vector<SaveSlot> list() const;  // all slots in a fixed order

private:
    std::string path(const std::string& slot) const { return dir_ + slot + ".fenmark"; }
    std::string dir_;
};

}  // namespace fen
