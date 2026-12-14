// The part of the overlay that changed between two draw lists (0.3.4): only that part is painted again and handed to
// Windows, instead of the whole window. No Windows types here, so the logic is tested on its own
// (tests/dirtytest.cpp).
//
// Why it is right: a pixel's colour is the items covering it, drawn in list order. Every item that differs, old or
// new, has its box inside the changed area, so outside it the same items cover each pixel in the same order and the
// old picture is already the new one. Inside it, the area is cleared and every item of the new list that meets it is
// drawn again, in order.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace dirty {

// A box in pixels; empty when it has no area (an item that draws nothing).
struct Box {
    float l = 0, t = 0, r = 0, b = 0;
    bool empty() const { return !(r > l && b > t); }
    float area() const { return empty() ? 0.f : (r - l) * (b - t); }
};

inline Box unite(const Box& a, const Box& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return {std::min(a.l, b.l), std::min(a.t, b.t), std::max(a.r, b.r), std::max(a.b, b.b)};
}

inline bool meets(const Box& a, const Box& b) {
    return !a.empty() && !b.empty() && a.l < b.r && b.l < a.r && a.t < b.b && b.t < a.b;
}

// The area that changed from `old` (boxes `oldBoxes`) to `now`; fills `nowBoxes` (one per item of `now`), working out
// only the boxes of items that changed (`boxOf(item)`) and taking the rest from `oldBoxes`.
// Same length: item by item, so a few changes far apart don't take in everything between them. Otherwise (items came
// or went): the items the two lists share at the start and at the end are the same, the rest changed.
template <class Item, class BoxOf>
Box changed(const std::vector<Item>& old, const std::vector<Box>& oldBoxes, const std::vector<Item>& now,
            std::vector<Box>& nowBoxes, BoxOf boxOf) {
    nowBoxes.resize(now.size());
    Box area;
    if (old.size() == now.size()) {
        for (size_t i = 0; i < now.size(); ++i) {
            if (now[i] == old[i]) {
                nowBoxes[i] = oldBoxes[i];
                continue;
            }
            nowBoxes[i] = boxOf(now[i]);
            area = unite(area, unite(oldBoxes[i], nowBoxes[i]));
        }
        return area;
    }
    const size_t most = std::min(old.size(), now.size());
    size_t head = 0;
    while (head < most && now[head] == old[head]) ++head;
    size_t tail = 0;
    while (tail < most - head && now[now.size() - 1 - tail] == old[old.size() - 1 - tail]) ++tail;
    for (size_t i = 0; i < head; ++i) nowBoxes[i] = oldBoxes[i];
    for (size_t i = 0; i < tail; ++i) nowBoxes[now.size() - 1 - i] = oldBoxes[old.size() - 1 - i];
    for (size_t i = head; i < old.size() - tail; ++i) area = unite(area, oldBoxes[i]);
    for (size_t i = head; i < now.size() - tail; ++i) {
        nowBoxes[i] = boxOf(now[i]);
        area = unite(area, nowBoxes[i]);
    }
    return area;
}

// A changed area made whole pixels, grown to a `grid`-pixel grid (so the drawing surface keeps a handful of sizes),
// and kept inside the w x h window.
inline Box snap(const Box& a, int w, int h, int grid = 32) {
    if (a.empty()) return {};
    const float g = static_cast<float>(grid);
    Box s{std::floor(a.l / g) * g, std::floor(a.t / g) * g, std::ceil(a.r / g) * g, std::ceil(a.b / g) * g};
    s.l = std::max(s.l, 0.f);
    s.t = std::max(s.t, 0.f);
    s.r = std::min(s.r, static_cast<float>(w));
    s.b = std::min(s.b, static_cast<float>(h));
    return s.empty() ? Box{} : s;
}

}  // namespace dirty
