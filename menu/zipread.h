// Zip files read in memory, for the Mods page's installer (menu/pages/modlist.cpp). Windows' tar.exe, which it used
// alone before, isn't there under Wine or Proton (#78). Reads the central directory's entries, stored or deflated (no
// ZIP64, no encryption), and checks each file's CRC-32. Header-only, so tests/settingstest.cpp checks it offline.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../src/ttpf.h"  // ttpf::inflateRaw

namespace vm {

inline uint32_t zipCrc32(const std::string& s) {
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : s) {
        c ^= b;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

inline uint16_t zipU16(const std::string& z, size_t at) {
    return static_cast<uint16_t>(static_cast<unsigned char>(z[at]) | static_cast<unsigned char>(z[at + 1]) << 8);
}
inline uint32_t zipU32(const std::string& z, size_t at) { return zipU16(z, at) | static_cast<uint32_t>(zipU16(z, at + 2)) << 16; }

struct ZipEntry {
    std::string name;  // '/' between parts; a folder ends in '/'
    uint16_t method = 0;
    uint32_t crc = 0, packed = 0, size = 0, local = 0;
};

// The entries of zip Z, from its central directory. False, with WHY, for a zip this can't read.
inline bool zipEntries(const std::string& z, std::vector<ZipEntry>* out, std::string* why) {
    out->clear();
    if (z.size() < 22) return *why = "too short to be a zip", false;
    size_t end = std::string::npos;  // the end record: the last one, after at most a 64 KB comment
    for (size_t i = z.size() - 22;; i--) {
        if (z.compare(i, 4, "PK\x05\x06", 4) == 0) { end = i; break; }
        if (i == 0 || z.size() - i >= 22 + 65535) break;
    }
    if (end == std::string::npos) return *why = "no zip end record", false;
    const uint16_t count = zipU16(z, end + 10);
    const uint32_t dirSize = zipU32(z, end + 12), dir = zipU32(z, end + 16);
    if (count == 0xFFFF || dir == 0xFFFFFFFFu) return *why = "a ZIP64 zip", false;
    if (static_cast<uint64_t>(dir) + dirSize > end) return *why = "a broken zip directory", false;
    size_t at = dir;
    for (unsigned i = 0; i < count; i++) {
        if (at + 46 > end || z.compare(at, 4, "PK\x01\x02", 4) != 0) return *why = "a broken zip directory", false;
        ZipEntry e;
        const uint16_t flags = zipU16(z, at + 8), nameLen = zipU16(z, at + 28), extra = zipU16(z, at + 30), note = zipU16(z, at + 32);
        e.method = zipU16(z, at + 10);
        e.crc = zipU32(z, at + 16), e.packed = zipU32(z, at + 20), e.size = zipU32(z, at + 24), e.local = zipU32(z, at + 42);
        if (at + 46 + nameLen > end) return *why = "a broken zip directory", false;
        e.name = z.substr(at + 46, nameLen);
        if (flags & 1) return *why = e.name + " is encrypted", false;
        out->push_back(e);
        at += 46 + static_cast<size_t>(nameLen) + extra + note;
    }
    return true;
}

// The bytes of entry E of zip Z. False, with WHY, when it can't be read or its CRC-32 is wrong.
inline bool zipRead(const std::string& z, const ZipEntry& e, std::string* data, std::string* why) {
    if (static_cast<uint64_t>(e.local) + 30 > z.size() || z.compare(e.local, 4, "PK\x03\x04", 4) != 0)
        return *why = e.name + ": a broken zip entry", false;
    const uint64_t start = static_cast<uint64_t>(e.local) + 30 + zipU16(z, e.local + 26) + zipU16(z, e.local + 28);
    if (start + e.packed > z.size()) return *why = e.name + ": a broken zip entry", false;
    if (e.size > (256u << 20)) return *why = e.name + " is over 256 MB", false;
    data->assign(e.size, '\0');
    const auto* src = reinterpret_cast<const uint8_t*>(z.data() + start);
    if (e.method == 0) {
        if (e.packed != e.size) return *why = e.name + ": a broken zip entry", false;
        if (e.size) std::memcpy(&(*data)[0], src, e.size);
    } else if (e.method == 8) {
        if (e.size && !ttpf::inflateRaw(src, e.packed, reinterpret_cast<uint8_t*>(&(*data)[0]), e.size, why))
            return *why = e.name + ": " + *why, false;
    } else {
        return *why = e.name + " is packed with zip method " + std::to_string(e.method) + ", which ViceMenu can't read", false;
    }
    if (zipCrc32(*data) != e.crc) return *why = e.name + ": its CRC-32 is wrong", false;
    return true;
}

// A zip of FILES (name with '/', bytes), stored, not packed: the self-test's own mod zip.
inline std::string zipStore(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string z, dir;
    auto u16 = [](std::string& s, uint32_t v) { s += static_cast<char>(v & 255), s += static_cast<char>(v >> 8 & 255); };
    auto u32 = [&](std::string& s, uint32_t v) { u16(s, v & 0xFFFF), u16(s, v >> 16); };
    for (auto& f : files) {
        const uint32_t at = static_cast<uint32_t>(z.size()), crc = zipCrc32(f.second), n = static_cast<uint32_t>(f.second.size());
        z += "PK\x03\x04", u16(z, 20), u16(z, 0), u16(z, 0), u16(z, 0), u16(z, 0x21);  // 1980-01-01
        u32(z, crc), u32(z, n), u32(z, n), u16(z, static_cast<uint32_t>(f.first.size())), u16(z, 0);
        z += f.first + f.second;
        dir += "PK\x01\x02", u16(dir, 20), u16(dir, 20), u16(dir, 0), u16(dir, 0), u16(dir, 0), u16(dir, 0x21);
        u32(dir, crc), u32(dir, n), u32(dir, n), u16(dir, static_cast<uint32_t>(f.first.size()));
        u16(dir, 0), u16(dir, 0), u16(dir, 0), u16(dir, 0), u32(dir, 0), u32(dir, at);
        dir += f.first;
    }
    const uint32_t dirAt = static_cast<uint32_t>(z.size());
    z += dir;
    z += "PK\x05\x06", u16(z, 0), u16(z, 0), u16(z, static_cast<uint32_t>(files.size())), u16(z, static_cast<uint32_t>(files.size()));
    u32(z, static_cast<uint32_t>(dir.size())), u32(z, dirAt), u16(z, 0);
    return z;
}

}  // namespace vm
