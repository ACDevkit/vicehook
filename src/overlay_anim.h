// Animated pictures (a GIF of several frames): each frame as it shows on screen, and which one is up at a given time.
// No Windows types here, so the logic is tested on its own (tests/animtest.cpp); src/overlay.cpp reads the file with WIC.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace anim {

// A GIF gives each frame's delay in hundredths of a second. Browsers show a delay under 2 (0 is common, meaning "as
// fast as you like") as 100 ms, and files are made for browsers: the same here.
inline int delayMs(int centiseconds) { return centiseconds < 2 ? 100 : centiseconds * 10; }

// What a picture plays: its size, each frame's delay, and how many times it plays (0: forever). A still picture has
// one frame and no duration.
struct Info {
    int w = 0, h = 0;
    int loops = 0;
    std::vector<int> delays;    // ms, one per frame
    std::vector<long long> ends;  // ms from the start where each frame ends (finish() fills it)
    int frames() const { return static_cast<int>(delays.size()); }
    long long duration() const { return frames() > 1 && !ends.empty() ? ends.back() : 0; }
    void finish() {
        ends.clear();
        long long t = 0;
        for (int d : delays) ends.push_back(t += std::max(1, d));
    }
};

// The frame shown `elapsed` ms after the picture started. One that plays a set number of times stays on its last frame
// after that.
inline int frameAt(const Info& info, unsigned long long elapsed) {
    const int n = info.frames();
    if (n <= 1 || static_cast<int>(info.ends.size()) != n) return 0;
    const unsigned long long total = static_cast<unsigned long long>(info.ends.back());
    if (info.loops > 0 && elapsed / total >= static_cast<unsigned long long>(info.loops)) return n - 1;
    const long long t = static_cast<long long>(elapsed % total);
    return static_cast<int>(std::upper_bound(info.ends.begin(), info.ends.end(), t) - info.ends.begin());
}

// One frame as a GIF stores it: its rectangle on the picture, its pixels (premultiplied BGRA, w x h, row after row;
// transparent ones 0), and what happens to it before the next frame: 0 and 1 leave it, 2 clears its rectangle, 3 puts
// back what was under it. Any other value leaves it, as browsers do.
struct Patch {
    int x = 0, y = 0, w = 0, h = 0;
    int disposal = 0;
    const uint32_t* px = nullptr;
};

// Builds the frames of a GIF one after another, as a browser shows them: each frame is drawn over what the ones before
// it left.
class Canvas {
public:
    Canvas(int w, int h) : w_(std::max(0, w)), h_(std::max(0, h)), px_(static_cast<size_t>(w_) * h_, 0u) {}

    // Draws the patch over the picture and returns the picture as it then shows; then disposes of the patch, for the
    // next frame. A patch reaching past the picture is cut to it.
    std::vector<uint32_t> add(const Patch& p) {
        const int x0 = std::max(0, p.x), y0 = std::max(0, p.y);
        const int x1 = std::min(w_, p.x + std::max(0, p.w)), y1 = std::min(h_, p.y + std::max(0, p.h));
        if (p.disposal == 3) saved_ = px_;
        if (p.px)
            for (int y = y0; y < y1; ++y) {
                const uint32_t* src = p.px + static_cast<size_t>(y - p.y) * p.w + (x0 - p.x);
                uint32_t* dst = px_.data() + static_cast<size_t>(y) * w_ + x0;
                for (int x = x0; x < x1; ++x, ++src, ++dst) *dst = over(*src, *dst);
            }
        std::vector<uint32_t> shown = px_;
        if (p.disposal == 2) {
            for (int y = y0; y < y1; ++y) std::fill_n(px_.data() + static_cast<size_t>(y) * w_ + x0, x1 - x0, 0u);
        } else if (p.disposal == 3) {
            px_.swap(saved_);
        }
        return shown;
    }

    // Premultiplied source over destination, channel by channel.
    static uint32_t over(uint32_t s, uint32_t d) {
        const uint32_t sa = s >> 24;
        if (sa == 255) return s;
        if (sa == 0 && (s & 0xFFFFFFu) == 0) return d;
        uint32_t out = 0;
        for (int sh = 0; sh < 32; sh += 8) {
            const uint32_t c = ((s >> sh) & 0xFF) + (((d >> sh) & 0xFF) * (255 - sa) + 127) / 255;
            out |= std::min<uint32_t>(c, 255) << sh;
        }
        return out;
    }

private:
    int w_, h_;
    std::vector<uint32_t> px_, saved_;
};

}  // namespace anim
