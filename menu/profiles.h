// ViceMenu's profiles: named sets of every saved setting, kept in ViceMenu.ini as [profile: Name] sections with the
// same keys and values as [menu]. Pure helpers: settingstest checks them without the game.
#pragma once

#include <map>

#include "places.h"

namespace vm {

constexpr size_t kMaxProfiles = 8;
constexpr const char* kProfileSection = "profile: ";

struct Profile {
    std::string name;
    std::map<std::string, std::string> values;  // [menu]'s key=value pairs
};

// Every [profile: Name] section, in file order; one with no name or a name taken before is skipped and counted in BAD.
inline std::vector<Profile> readProfiles(const Ini& ini, int* bad) {
    std::vector<Profile> out;
    const size_t n = strlen(kProfileSection) - 1;  // "profile:": the ini trims "[profile: ]" to that
    for (auto& r : ini.rows) {
        if (r.section.compare(0, n, kProfileSection, n) != 0) continue;
        const std::string name = cleanName(r.section.substr(n));
        auto it = std::find_if(out.begin(), out.end(), [&](const Profile& p) { return p.name == name; });
        if (it == out.end()) {
            if (name.empty() || out.size() >= kMaxProfiles) { (*bad)++; continue; }
            out.push_back({name, {}});
            it = out.end() - 1;
        }
        it->values[r.key] = r.value;
    }
    return out;
}

inline void writeProfiles(Ini& ini, const std::vector<Profile>& profiles) {
    for (auto& p : profiles)
        for (auto& [k, v] : p.values) ini.set(kProfileSection + p.name, k, v);
}

// Puts VALUES in a profile called NAME (a new one, or the one with that name); false when there are kMaxProfiles.
inline bool keepProfile(std::vector<Profile>& profiles, const std::string& name, std::map<std::string, std::string> values) {
    for (auto& p : profiles)
        if (p.name == name) return p.values = std::move(values), true;
    if (profiles.size() >= kMaxProfiles) return false;
    profiles.push_back({name, std::move(values)});
    return true;
}

// "Profile 1", "Profile 2", ...: the first one not taken.
inline std::string nextProfileName(const std::vector<Profile>& profiles) {
    for (int i = 1;; i++) {
        std::string n = "Profile " + std::to_string(i);
        if (std::none_of(profiles.begin(), profiles.end(), [&](const Profile& p) { return p.name == n; })) return n;
    }
}

}  // namespace vm
