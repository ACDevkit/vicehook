// Weapons > Loadouts: sets of weapons saved by name in ViceMenu.ini, [loadouts] 1 = <keys> <name>, where <keys> is
// the weapons' keys (menu/weaponlist.h) as hex, joined by commas. Plain data, so settingstest checks it.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

#include "settings.h"

namespace vm {

constexpr size_t kMaxLoadouts = 20, kMaxLoadoutWeapons = 128;

struct Loadout {
    std::string name;
    std::vector<uint32_t> weapons;
};

inline std::string loadoutValue(const Loadout& l) {
    std::string keys;
    char b[12];
    for (uint32_t k : l.weapons) snprintf(b, sizeof(b), "%s%08X", keys.empty() ? "" : ",", k), keys += b;
    return (keys.empty() ? "-" : keys) + " " + l.name;
}

inline bool parseLoadout(const std::string& v, Loadout* out) {
    const size_t sp = v.find(' ');
    if (sp == std::string::npos) return false;
    Loadout l;
    l.name = v.substr(sp + 1);
    while (!l.name.empty() && l.name.back() == ' ') l.name.pop_back();
    if (l.name.empty()) return false;
    const std::string keys = v.substr(0, sp);
    if (keys != "-") {
        for (size_t at = 0; at <= keys.size() && l.weapons.size() < kMaxLoadoutWeapons;) {
            const size_t end = std::min(keys.find(',', at), keys.size());
            const std::string k = keys.substr(at, end - at);
            char* stop = nullptr;
            const unsigned long n = strtoul(k.c_str(), &stop, 16);
            if (k.empty() || k.size() > 8 || *stop) return false;
            l.weapons.push_back(static_cast<uint32_t>(n));
            at = end + 1;
        }
    }
    *out = std::move(l);
    return true;
}

// BAD counts rows that were not read.
inline std::vector<Loadout> readLoadouts(const Ini& ini, int* bad) {
    std::vector<Loadout> out;
    for (auto& r : ini.rows) {
        if (r.section != "loadouts" || out.size() >= kMaxLoadouts) continue;
        Loadout l;
        if (parseLoadout(r.value, &l)) out.push_back(std::move(l));
        else (*bad)++;
    }
    return out;
}

inline void writeLoadouts(Ini& ini, const std::vector<Loadout>& loadouts) {
    for (size_t i = 0; i < loadouts.size(); i++) ini.set("loadouts", std::to_string(i + 1), loadoutValue(loadouts[i]));
}

// The first free "Loadout N".
inline std::string nextLoadoutName(const std::vector<Loadout>& loadouts) {
    for (int n = 1;; n++) {
        const std::string s = "Loadout " + std::to_string(n);
        bool taken = false;
        for (auto& l : loadouts) taken |= l.name == s;
        if (!taken) return s;
    }
}

}  // namespace vm
