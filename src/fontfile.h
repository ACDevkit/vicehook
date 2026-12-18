// A font file's names and style, read from the file itself: the 'name' and 'OS/2' tables of a TrueType or OpenType
// font, or of the first font in a collection (.ttc, .otc). createFont needs the family name GDI knows the font by (the
// software path, under Wine) and checks with it that a file is a font at all. No Windows types here, so it is tested on
// its own (tests/animtest.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace fontfile {

struct Names {
    std::u16string family;       // name 1, as Windows lists it: the family GDI asks for ("Roboto Medium")
    std::u16string typographic;  // name 16 if there is one, else the family ("Roboto")
    std::u16string full;         // name 4 ("Roboto Medium Italic")
    int weight = 400;            // OS/2 usWeightClass, 1 to 1000
    bool italic = false;         // OS/2 fsSelection bit 0
    int faces = 1;               // fonts in the file (a collection holds several)
};

namespace detail {
inline uint16_t u16(const uint8_t* d, size_t n, size_t at, bool* ok) {
    if (at + 2 > n) return *ok = false, 0;
    return static_cast<uint16_t>(d[at] << 8 | d[at + 1]);
}
inline uint32_t u32(const uint8_t* d, size_t n, size_t at, bool* ok) {
    if (at + 4 > n) return *ok = false, 0;
    return uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3];
}
inline uint32_t tag(const char* t) {
    return uint32_t(uint8_t(t[0])) << 24 | uint32_t(uint8_t(t[1])) << 16 | uint32_t(uint8_t(t[2])) << 8 | uint8_t(t[3]);
}
}  // namespace detail

// Reads the file's names and style. False when it isn't a TrueType or OpenType font (or collection), or has no family
// name.
inline bool read(const uint8_t* d, size_t n, Names* out) {
    using detail::tag;
    bool ok = true;
    auto u16 = [&](size_t at) { return detail::u16(d, n, at, &ok); };
    auto u32 = [&](size_t at) { return detail::u32(d, n, at, &ok); };
    if (!d || !out) return false;
    *out = Names{};
    size_t base = 0;
    if (u32(0) == tag("ttcf")) {
        const uint32_t count = u32(8);
        if (!ok || count == 0 || count > 10000) return false;
        out->faces = static_cast<int>(count);
        base = u32(12);
    }
    const uint32_t version = u32(base);
    if (!ok || (version != 0x00010000u && version != tag("OTTO") && version != tag("true"))) return false;
    const uint16_t tables = u16(base + 4);
    if (!ok || tables == 0 || tables > 1000) return false;
    size_t nameAt = 0, nameLen = 0, os2At = 0, os2Len = 0;
    for (uint16_t i = 0; i < tables && ok; ++i) {
        const size_t rec = base + 12 + size_t(i) * 16;
        const uint32_t t = u32(rec), off = u32(rec + 8), len = u32(rec + 12);
        if (!ok || off > n || len > n - off) continue;  // a table past the file's end: not read
        if (t == tag("name")) nameAt = off, nameLen = len;
        if (t == tag("OS/2")) os2At = off, os2Len = len;
    }
    if (!ok || !nameLen) return false;

    // name: the Windows-platform Unicode string (US English first, then any language), else a Unicode-platform one.
    const size_t end = nameAt + nameLen;
    const uint16_t count = u16(nameAt + 2), strings = u16(nameAt + 4);
    if (!ok) return false;
    auto pick = [&](uint16_t id) {
        int best = -1;
        size_t at = 0, len = 0;
        for (uint16_t i = 0; i < count; ++i) {
            const size_t rec = nameAt + 6 + size_t(i) * 12;
            if (rec + 12 > end) break;
            bool rok = true;
            const uint16_t platform = detail::u16(d, n, rec, &rok), encoding = detail::u16(d, n, rec + 2, &rok);
            const uint16_t language = detail::u16(d, n, rec + 4, &rok), name = detail::u16(d, n, rec + 6, &rok);
            const uint16_t length = detail::u16(d, n, rec + 8, &rok), offset = detail::u16(d, n, rec + 10, &rok);
            if (!rok || name != id || length % 2) continue;
            int score = -1;
            if (platform == 3 && (encoding == 1 || encoding == 10)) score = language == 0x0409 ? 3 : 2;
            else if (platform == 0) score = 1;
            const size_t s = nameAt + strings + offset;
            if (score > best && s + length <= end) best = score, at = s, len = length;
        }
        std::u16string str;
        for (size_t i = 0; i + 1 < len; i += 2) str.push_back(static_cast<char16_t>(d[at + i] << 8 | d[at + i + 1]));
        while (!str.empty() && str.back() == 0) str.pop_back();
        return str;
    };
    out->family = pick(1);
    out->typographic = pick(16);
    if (out->typographic.empty()) out->typographic = out->family;
    out->full = pick(4);
    if (out->family.empty()) return false;

    if (os2Len >= 64) {
        bool sok = true;
        const uint16_t weight = detail::u16(d, n, os2At + 4, &sok), selection = detail::u16(d, n, os2At + 62, &sok);
        if (sok) {
            if (weight >= 1 && weight <= 1000) out->weight = weight;
            out->italic = (selection & 1) != 0;
        }
    }
    return true;
}

}  // namespace fontfile
