// Minimal binary archives. One io() function per type serves both saving and loading,
// so the two can never drift apart.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace fen {

struct Writer {
    static constexpr bool loading = false;
    std::vector<uint8_t> out;
    bool ok = true;
    void raw(void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }
    size_t left() const { return size_t(-1); }
};

struct Reader {
    static constexpr bool loading = true;
    const uint8_t* at;
    const uint8_t* end;
    bool ok = true;
    Reader(const uint8_t* p, size_t n) : at(p), end(p + n) {}
    void raw(void* p, size_t n) {
        if (!ok || left() < n) { ok = false; std::memset(p, 0, n); return; }
        std::memcpy(p, at, n);
        at += n;
    }
    size_t left() const { return size_t(end - at); }
};

template <class Ar, class T>
    requires(std::is_arithmetic_v<T> || std::is_enum_v<T>)
void io(Ar& ar, T& v) {
    if constexpr (std::is_same_v<T, bool>) {
        uint8_t b = v;
        ar.raw(&b, 1);
        v = b != 0;
    } else ar.raw(&v, sizeof v);
}

// Reads an element count, refusing any that could not fit in what is left of the file.
template <class Ar>
size_t ioCount(Ar& ar, size_t have) {
    uint32_t n = uint32_t(have);
    io(ar, n);
    if (n > ar.left()) { ar.ok = false; n = 0; }
    return n;
}

template <class Ar>
void io(Ar& ar, std::string& s) {
    s.resize(ioCount(ar, s.size()));
    if (!s.empty()) ar.raw(s.data(), s.size());
}

template <class Ar, class T, size_t N>
void io(Ar& ar, std::array<T, N>& a) {
    for (T& v : a) io(ar, v);
}

template <class Ar, class T>
void io(Ar& ar, std::vector<T>& v) {
    v.resize(ioCount(ar, v.size()));
    for (T& e : v) io(ar, e);
}

}  // namespace fen
