// ViceMenu's runtime lookup for the generated preview keys.
#pragma once
#include "settings.h"
#include "nativepictures.h"
#include <set>

namespace vm {
namespace native {
template <size_t N> inline uint64_t lookup(const Binding (&rows)[N], uint64_t id) {
    const auto* it = std::lower_bound(rows, rows + N, id, [](const Binding& b, uint64_t k) { return b.row < k; });
    return it != rows + N && it->row == id ? it->texture : 0;
}

inline uint64_t picture(const Preview& p) {
    switch (p.kind) {
    case Preview::Vehicle: return lookup(vehicles, p.key);
    case Preview::Prop: return lookup(props, p.key);
    case Preview::Weapon: return lookup(inventory, p.key);
    case Preview::Rim: return lookup(rims, p.key);
    default: return 0;
    }
}

// See createTexture in sdk/inc/main.h. Retry -2 on the next frame.
// An old host treats the request as a missing file, so remember misses.
class Requests {
    std::set<uint64_t> missing;
public:
    template<class Load> int get(const Preview& p, Load load) {
        const auto key = picture(p);
        if (!key || missing.count(key)) return -1;
        char name[48];
        snprintf(name, sizeof name, "game-preview:%c/%016llx", p.kind == Preview::Vehicle ? 'v' : 'i',
                 (unsigned long long)key);
        const int id = load(name);
        if (id == -1) missing.insert(key);
        return id;
    }
};
}  // namespace native
}  // namespace vm
