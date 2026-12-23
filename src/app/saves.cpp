#include "saves.h"

#include <SDL3/SDL.h>

namespace fen {

static const char kMagic[8] = {'F', 'E', 'N', 'M', 'A', 'R', 'K', '\n'};

static uint64_t checksum(const uint8_t* p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

template <class Ar> static void io(Ar& ar, SaveInfo& s) {
    fen::io(ar, s.savedAt); fen::io(ar, s.ticks); fen::io(ar, s.era); fen::io(ar, s.pop); fen::io(ar, s.rivals); fen::io(ar, s.skill);
}

bool Saves::write(const std::string& slot, const SaveInfo& info, const std::vector<uint8_t>& body) const {
    if (!enabled()) return false;
    Writer payload;
    SaveInfo i = info;
    io(payload, i);
    if (i.chapter >= 0) fen::io(payload, i.chapter);
    payload.out.insert(payload.out.end(), body.begin(), body.end());
    Writer file;
    char magic[8];
    std::memcpy(magic, kMagic, 8);
    file.raw(magic, 8);
    uint32_t version = i.hilly ? (i.chapter >= 0 ? kHillyChapterVersion : kHillyVersion) : i.chapter >= 0 ? kChapterVersion : kSaveVersion;
    uint64_t sum = checksum(payload.out.data(), payload.out.size());
    fen::io(file, version);
    fen::io(file, sum);
    file.out.insert(file.out.end(), payload.out.begin(), payload.out.end());
    // Write beside the old save and swap, so a full disk or a crash never costs the old one.
    std::string temp = path(slot) + ".part";
    if (!SDL_SaveFile(temp.c_str(), file.out.data(), file.out.size())) { SDL_RemovePath(temp.c_str()); return false; }
    return SDL_RenamePath(temp.c_str(), path(slot).c_str());
}

const char* Saves::read(const std::string& slot, SaveInfo& info, std::vector<uint8_t>& body) const {
    if (!enabled()) return "Saving is switched off";
    size_t n = 0;
    void* data = SDL_LoadFile(path(slot).c_str(), &n);
    if (!data) return "Nothing saved here";
    std::vector<uint8_t> file(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + n);
    SDL_free(data);
    Reader ar(file.data(), file.size());
    char magic[8];
    uint32_t version = 0;
    uint64_t sum = 0;
    ar.raw(magic, 8);
    fen::io(ar, version);
    fen::io(ar, sum);
    if (!ar.ok || std::memcmp(magic, kMagic, 8)) return "This save is damaged";
    if (version < kSaveVersion || version > kHillyChapterVersion) return "Saved by another version of Fenmark";
    if (checksum(ar.at, ar.left()) != sum) return "This save is damaged";
    io(ar, info);
    info.chapter = -1;
    if (version == kChapterVersion || version == kHillyChapterVersion) fen::io(ar, info.chapter);
    if (!ar.ok) return "This save is damaged";
    body.assign(ar.at, ar.end);
    return nullptr;
}

bool Saves::exists(const std::string& slot) const { return enabled() && SDL_GetPathInfo(path(slot).c_str(), nullptr); }

std::vector<SaveSlot> Saves::list() const {
    std::vector<SaveSlot> out = {{"auto", "Autosave", false, nullptr, {}}, {"quick", "Quick save", false, nullptr, {}}};
    for (int i = 1; i <= 5; i++) out.push_back({"slot" + std::to_string(i), "Slot " + std::to_string(i), false, nullptr, {}});
    for (SaveSlot& s : out) {
        if (!exists(s.slot)) continue;
        std::vector<uint8_t> body;
        s.used = true;
        s.fault = read(s.slot, s.info, body);
    }
    return out;
}

}  // namespace fen
