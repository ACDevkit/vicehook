// ViceMenu's saved positions ([teleports] in ViceMenu.ini) and prop sets (files in "ViceMenu props"), and the names the
// user types for them: kept apart from menu.cpp so tests/settingstest.cpp can check the formats without the game.
#pragma once
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "settings.h"

namespace vm {

constexpr size_t kMaxName = 40;

// A name as the menu keeps it: printable ASCII and UTF-8 bytes, no control characters, trimmed, at most kMaxName bytes.
inline std::string cleanName(const std::string& raw) {
    std::string s;
    for (unsigned char c : raw)
        if (c >= 0x20 && c != 0x7F) s += static_cast<char>(c);
    s = Ini::trim(s);
    if (s.size() > kMaxName) {
        size_t cut = kMaxName;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) cut--;  // not inside a UTF-8 character
        s = Ini::trim(s.substr(0, cut));
    }
    return s;
}

// The character a key types into a name: letters (capitals with Shift), digits, space, - and _ (Shift -).
inline char nameChar(int vk, bool shift) {
    if (vk >= 'A' && vk <= 'Z') return static_cast<char>(shift ? vk : vk - 'A' + 'a');
    if (vk >= '0' && vk <= '9' && !shift) return static_cast<char>(vk);
    if (vk == VK_OEM_MINUS) return shift ? '_' : '-';
    if (vk == VK_SPACE) return ' ';
    return 0;
}

inline bool finite3(float x, float y, float z) { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }

// ---------------------------------------------------------------------------
// Saved positions: [teleports] rows "N=x y z heading name" in order (heading in radians, as the game gives it) (the key is only a row number). No limit but the
// ini's 1 MB. A 0.7 ini has [positions] p1..p3 = "x y z" instead: read as "Position 1".."Position 3".
// ---------------------------------------------------------------------------
struct Place { std::string name; float x, y, z, heading; };

inline std::string placeValue(const Place& p) {
    char b[96];
    snprintf(b, sizeof(b), "%.3f %.3f %.3f %.3f ", p.x, p.y, p.z, p.heading);
    return b + cleanName(p.name);
}

inline bool parsePlace(const std::string& v, Place* out) {
    Place p{};
    int used = 0;
    if (sscanf_s(v.c_str(), "%f %f %f %f %n", &p.x, &p.y, &p.z, &p.heading, &used) != 4 || !used) return false;
    p.name = cleanName(v.substr(static_cast<size_t>(used)));
    if (p.name.empty() || !finite3(p.x, p.y, p.z) || !std::isfinite(p.heading)) return false;
    *out = p;
    return true;
}

// BAD counts rows that were not read.
inline std::vector<Place> readPlaces(const Ini& ini, int* bad) {
    std::vector<Place> out;
    bool any = false;
    for (auto& r : ini.rows) {
        if (r.section != "teleports") continue;
        any = true;
        Place p;
        if (parsePlace(r.value, &p)) out.push_back(p);
        else (*bad)++;
    }
    if (any) return out;
    for (int i = 1; i <= 3; i++) {  // 0.7: three numbered slots
        const std::string* v = ini.get("positions", "p" + std::to_string(i));
        if (!v) continue;
        Place p{"Position " + std::to_string(i), 0, 0, 0, 0};
        if (sscanf_s(v->c_str(), "%f %f %f", &p.x, &p.y, &p.z) == 3 && finite3(p.x, p.y, p.z)) out.push_back(p);
        else (*bad)++;
    }
    return out;
}

inline void writePlaces(Ini& ini, const std::vector<Place>& places) {
    for (size_t i = 0; i < places.size(); i++) ini.set("teleports", std::to_string(i + 1), placeValue(places[i]));
}

// The first free "Position N" (for a quick save and an empty name).
inline std::string nextPlaceName(const std::vector<Place>& places) {
    for (int n = 1;; n++) {
        std::string s = "Position " + std::to_string(n);
        bool taken = false;
        for (auto& p : places) taken |= p.name == s;
        if (!taken) return s;
    }
}

// 0.7's hotkeys named its fixed slots: "Go to position 2" is now the place "Position 2" ("Go to Position 2"), and
// "Save position 2" the quick save.
inline std::string upgradeHotkeyId(const std::string& id) {
    int n = 0;
    char tail = 0;
    if (sscanf_s(id.c_str(), "Go to position %d%c", &n, &tail, 1u) == 1 && n >= 1 && n <= 3) return "Go to Position " + std::to_string(n);
    if (sscanf_s(id.c_str(), "Save position %d%c", &n, &tail, 1u) == 1 && n >= 1 && n <= 3) return "Save this position now";
    return id;
}

// ---------------------------------------------------------------------------
// Prop sets: one text file per set, one prop a line: "0xMODEL x y z pitch roll yaw" (degrees, the game's rotation
// order 2), # comments.
// ---------------------------------------------------------------------------
struct PropRec { uint64_t model; float x, y, z, pitch, roll, yaw; };

inline std::string propSetText(const std::vector<PropRec>& props) {
    std::string s = "# ViceMenu prop set: model x y z pitch roll yaw (README: \"Prop editor\")\n";
    for (auto& p : props) {
        char b[160];
        snprintf(b, sizeof(b), "%s %.3f %.3f %.3f %.2f %.2f %.2f\n", hex64(p.model).c_str(), p.x, p.y, p.z, p.pitch,
                 p.roll, p.yaw);
        s += b;
    }
    return s;
}

// BAD counts lines that were not read; they are skipped.
inline std::vector<PropRec> parsePropSet(const std::string& text, int* bad) {
    std::vector<PropRec> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t nl = text.find('\n', at);
        std::string line = Ini::trim(text.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
        at = nl == std::string::npos ? text.size() : nl + 1;
        if (line.empty() || line[0] == '#') continue;
        PropRec p{};
        char key[24] = "";
        int used = 0;
        bool ok = sscanf_s(line.c_str(), "%23s %f %f %f %f %f %f%n", key, static_cast<unsigned>(sizeof(key)), &p.x, &p.y, &p.z, &p.pitch, &p.roll, &p.yaw, &used) == 7 &&
                  used == static_cast<int>(line.size()) && parseU64(key, &p.model) && p.model &&
                  finite3(p.x, p.y, p.z) && finite3(p.pitch, p.roll, p.yaw);
        if (ok) out.push_back(p);
        else (*bad)++;
    }
    return out;
}

// A set's file name from its typed name: letters, digits, space, - and _ only; "" if nothing is left.
inline std::string setFileName(const std::string& name) {
    std::string s;
    for (unsigned char c : cleanName(name))
        if (isalnum(c) || c == ' ' || c == '-' || c == '_') s += static_cast<char>(c);
    s = Ini::trim(s);
    return s.empty() ? "" : s + ".txt";
}

}  // namespace vm
