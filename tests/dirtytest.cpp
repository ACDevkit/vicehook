// Checks the overlay's changed-area logic (src/overlay_dirty.h) against whole repaints: random draw lists of
// overlapping boxes are "painted" into a small picture where each pixel remembers every item over it in order, then
// changed at random (moved, recoloured, added, taken away, emptied, reordered). Painting only the changed area again
// over the old picture must give exactly the picture of the new list painted whole.
//   g++ -std=c++17 -O2 tests/dirtytest.cpp -o dirtytest && ./dirtytest     (or cl /std:c++17 /O2 /EHsc)
#include "../src/overlay_dirty.h"

#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace {

struct Item {
    int x, y, w, h;  // pixels; w or h 0: draws nothing
    uint32_t colour;
    bool operator==(const Item& o) const {
        return x == o.x && y == o.y && w == o.w && h == o.h && colour == o.colour;
    }
};

constexpr int W = 96, H = 64;

dirty::Box boxOf(const Item& it) {
    if (it.w <= 0 || it.h <= 0) return {};
    return {float(it.x), float(it.y), float(it.x + it.w), float(it.y + it.h)};
}

// Each pixel: a hash of the items over it, in order (so order and colour both count).
using Picture = std::vector<uint64_t>;
void paintInto(Picture& p, const std::vector<Item>& items, const dirty::Box& area) {
    const int l = int(area.l), t = int(area.t), r = int(area.r), b = int(area.b);
    for (int y = t; y < b; ++y)
        for (int x = l; x < r; ++x) p[size_t(y) * W + x] = 1469598103934665603ull;  // cleared
    for (const Item& it : items) {
        const dirty::Box bx = boxOf(it);
        if (!dirty::meets(bx, area)) continue;
        for (int y = std::max(t, it.y); y < std::min(b, it.y + it.h); ++y)
            for (int x = std::max(l, it.x); x < std::min(r, it.x + it.w); ++x) {
                uint64_t& v = p[size_t(y) * W + x];
                v = (v ^ it.colour) * 1099511628211ull;
            }
    }
}
Picture whole(const std::vector<Item>& items) {
    Picture p(size_t(W) * H);
    paintInto(p, items, {0, 0, float(W), float(H)});
    return p;
}

}  // namespace

int main() {
    std::mt19937 rng(12345);
    auto rnd = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    auto randomItem = [&]() {
        Item it{rnd(-10, W), rnd(-10, H), rnd(0, 40), rnd(0, 30), uint32_t(rnd(1, 6))};
        if (rnd(0, 9) == 0) it.w = 0;  // an item that draws nothing
        return it;
    };
    long trials = 0, partial = 0, failures = 0;
    for (int run = 0; run < 3000; ++run) {
        std::vector<Item> list;
        for (int n = rnd(0, 40); n > 0; --n) list.push_back(randomItem());
        std::vector<dirty::Box> boxes;
        for (auto& it : list) boxes.push_back(boxOf(it));
        Picture pic = whole(list);
        for (int step = 0; step < 60; ++step, ++trials) {
            std::vector<Item> next = list;
            const int changes = rnd(0, 3);
            for (int c = 0; c < changes; ++c) {
                const int kind = rnd(0, 6);
                if (kind <= 1 && !next.empty()) {  // moved or resized a little (the highlight, an ESP box)
                    Item& it = next[size_t(rnd(0, int(next.size()) - 1))];
                    it.x += rnd(-3, 3);
                    it.y += rnd(-3, 3);
                    if (kind == 1) it.w = std::max(0, it.w + rnd(-2, 2));
                } else if (kind == 2 && !next.empty()) {  // recoloured (a fade)
                    next[size_t(rnd(0, int(next.size()) - 1))].colour = uint32_t(rnd(1, 6));
                } else if (kind == 3) {  // added (a toast, a row)
                    next.insert(next.begin() + rnd(0, int(next.size())), randomItem());
                } else if (kind == 4 && !next.empty()) {  // taken away
                    next.erase(next.begin() + rnd(0, int(next.size()) - 1));
                } else if (kind == 5 && next.size() > 1) {  // two swapped (drawing order)
                    std::swap(next[size_t(rnd(0, int(next.size()) - 1))], next[size_t(rnd(0, int(next.size()) - 1))]);
                } else if (kind == 6 && !next.empty()) {  // emptied
                    next[size_t(rnd(0, int(next.size()) - 1))].h = 0;
                }
            }
            std::vector<dirty::Box> nextBoxes;
            const dirty::Box area = dirty::snap(dirty::changed(list, boxes, next, nextBoxes, boxOf), W, H, 8);
            // The boxes handed on must be the new list's own.
            for (size_t i = 0; i < next.size(); ++i) {
                const dirty::Box want = boxOf(next[i]), got = nextBoxes[i];
                if (want.empty() != got.empty() || (!want.empty() && (want.l != got.l || want.t != got.t ||
                                                                      want.r != got.r || want.b != got.b))) {
                    if (failures++ < 5) printf("FAIL run %d step %d: box %zu not the new item's\n", run, step, i);
                }
            }
            Picture inc = pic;
            if (!area.empty()) {
                ++partial;
                paintInto(inc, next, area);
            }
            const Picture want = whole(next);
            if (inc != want && failures++ < 5) printf("FAIL run %d step %d: the picture differs\n", run, step);
            list.swap(next);
            boxes.swap(nextBoxes);
            pic = want;
        }
    }
    printf("%s: %ld changes checked (%ld repainted in part, the rest unchanged on screen), %ld failure(s)\n",
           failures ? "FAIL" : "PASS", trials, partial, failures);
    return failures ? 1 : 0;
}
