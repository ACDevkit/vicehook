// Checks animated pictures' frames and timing (src/overlay_anim.h) and font files' names (src/fontfile.h) on their own:
// GIF frames drawn over each other with each way of disposing of one, which frame is up at a time with and without a
// set number of plays, and a font file's names and style from a font made here, from a collection of it, and from
// broken copies of it. Any font files named on the command line are read and their names printed too.
//   g++ -std=c++17 -O2 tests/animtest.cpp -o animtest && ./animtest [font files]     (or cl /std:c++17 /O2 /EHsc)
#include "../src/fontfile.h"
#include "../src/overlay_anim.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

int failed = 0, passed = 0;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    (ok ? passed : failed)++;
}

constexpr uint32_t R = 0xFFFF0000u, G = 0xFF00FF00u, B = 0xFF0000FFu, O = 0;

void timing() {
    expect(anim::delayMs(0) == 100 && anim::delayMs(1) == 100 && anim::delayMs(2) == 20 && anim::delayMs(7) == 70,
           "a delay under 2 hundredths shows as 100 ms, as browsers show it; others as given");
    anim::Info still;
    still.delays = {0};
    still.finish();
    expect(anim::frameAt(still, 0) == 0 && anim::frameAt(still, 123456) == 0 && still.duration() == 0,
           "a still picture is always frame 0, with no duration");
    anim::Info a;
    a.delays = {100, 200, 300};
    a.finish();
    expect(a.duration() == 600, "three frames of 100, 200 and 300 ms play 600 ms");
    expect(anim::frameAt(a, 0) == 0 && anim::frameAt(a, 99) == 0 && anim::frameAt(a, 100) == 1 &&
               anim::frameAt(a, 299) == 1 && anim::frameAt(a, 300) == 2 && anim::frameAt(a, 599) == 2,
           "each frame is up for its own delay");
    expect(anim::frameAt(a, 600) == 0 && anim::frameAt(a, 750) == 1 && anim::frameAt(a, 600ull * 1000000 + 350) == 2,
           "playing forever, it starts again after the last frame (also after days)");
    a.loops = 2;
    expect(anim::frameAt(a, 650) == 0 && anim::frameAt(a, 1199) == 2 && anim::frameAt(a, 1200) == 2 &&
               anim::frameAt(a, 99999) == 2,
           "played twice, it stays on its last frame");
    anim::Info bad;
    bad.delays = {100, 100};  // finish() not called: no ends
    expect(anim::frameAt(bad, 150) == 0, "an Info without its ends worked out is frame 0, never out of range");
    anim::Info zero;
    zero.delays = {0, 0};
    zero.finish();
    expect(zero.duration() == 2 && anim::frameAt(zero, 1) == 1, "a delay of 0 still lasts 1 ms (no division by 0)");
}

void compositing() {
    // A 4 x 2 picture. Frame 1: all red. Frame 2: green at column 1, left (disposal 1). Frame 3: blue at column 2, then
    // cleared (2). Frame 4: blue at column 3, then put back (3). Frame 5: nothing new (a transparent pixel at 0,0).
    anim::Canvas c(4, 2);
    std::vector<uint32_t> red(8, R), green(2, G), blue(2, B), clear(1, O);
    const auto f1 = c.add({0, 0, 4, 2, 0, red.data()});
    const auto f2 = c.add({1, 0, 1, 2, 1, green.data()});
    const auto f3 = c.add({2, 0, 1, 2, 2, blue.data()});
    const auto f4 = c.add({3, 0, 1, 2, 3, blue.data()});
    const auto f5 = c.add({0, 0, 1, 1, 0, clear.data()});
    expect(f1 == std::vector<uint32_t>{R, R, R, R, R, R, R, R}, "frame 1 as drawn");
    expect(f2 == std::vector<uint32_t>{R, G, R, R, R, G, R, R}, "frame 2 drawn over frame 1");
    expect(f3 == std::vector<uint32_t>{R, G, B, R, R, G, B, R}, "frame 3 shows its blue");
    expect(f4 == std::vector<uint32_t>{R, G, O, B, R, G, O, B}, "disposal 2 cleared frame 3's rectangle for frame 4");
    expect(f5 == std::vector<uint32_t>{R, G, O, R, R, G, O, R},
           "disposal 3 put back what was under frame 4; a transparent pixel leaves what is under it");

    anim::Canvas edge(3, 3);
    std::vector<uint32_t> four(4, G);
    const auto e = edge.add({2, 2, 2, 2, 0, four.data()});
    const auto e2 = edge.add({-1, -1, 2, 2, 0, four.data()});
    expect(e[8] == G && std::count(e.begin(), e.end(), G) == 1 && e2[0] == G && std::count(e2.begin(), e2.end(), G) == 2,
           "a frame reaching past the picture is cut to it");
    anim::Canvas none(0, 0);
    expect(none.add({0, 0, 5, 5, 0, four.data()}).empty(), "an empty picture takes frames and stays empty");

    const uint32_t half = 0x80800000u;  // half-transparent red, premultiplied
    expect(anim::Canvas::over(half, B) == 0xFF80007Fu && anim::Canvas::over(R, B) == R && anim::Canvas::over(O, B) == B,
           "premultiplied over: half red over blue, opaque over anything, transparent over anything");
}

// A minimal TrueType file: the sfnt header, a 'name' table with names 1, 4 and 16 (Windows, US English), and an
// 'OS/2' table with its weight and italic bit.
std::vector<uint8_t> makeFont(const std::u16string& family, const std::u16string& full, const std::u16string& typo,
                              uint16_t weight, bool italic) {
    std::vector<uint8_t> b;
    auto p16 = [&](uint16_t v) { b.push_back(uint8_t(v >> 8)), b.push_back(uint8_t(v)); };
    auto p32 = [&](uint32_t v) { p16(uint16_t(v >> 16)), p16(uint16_t(v)); };
    auto at16 = [&](size_t at, uint16_t v) { b[at] = uint8_t(v >> 8), b[at + 1] = uint8_t(v); };
    auto at32 = [&](size_t at, uint32_t v) { at16(at, uint16_t(v >> 16)), at16(at + 2, uint16_t(v)); };
    p32(0x00010000), p16(2), p16(32), p16(1), p16(0);
    const size_t recName = b.size();
    p32(fontfile::detail::tag("name")), p32(0), p32(0), p32(0);
    const size_t recOs2 = b.size();
    p32(fontfile::detail::tag("OS/2")), p32(0), p32(0), p32(0);
    // name
    const size_t name = b.size();
    std::vector<std::pair<uint16_t, std::u16string>> strs = {{1, family}, {4, full}};
    if (!typo.empty()) strs.push_back({16, typo});
    p16(0), p16(uint16_t(strs.size() + 1)), p16(uint16_t(6 + 12 * (strs.size() + 1)));
    p16(1), p16(0), p16(0), p16(1), p16(2), p16(0);  // a Macintosh record first: skipped
    uint16_t off = 2;
    for (auto& s : strs) {
        p16(3), p16(1), p16(0x0409), p16(s.first), p16(uint16_t(s.second.size() * 2)), p16(off);
        off = uint16_t(off + s.second.size() * 2);
    }
    b.push_back('X'), b.push_back('Y');
    for (auto& s : strs)
        for (char16_t ch : s.second) p16(uint16_t(ch));
    at32(recName + 8, uint32_t(name)), at32(recName + 12, uint32_t(b.size() - name));
    // OS/2: 78 bytes, weight at 4, fsSelection at 62
    const size_t os2 = b.size();
    b.resize(b.size() + 78, 0);
    at16(os2 + 4, weight);
    at16(os2 + 62, italic ? 1 : 0);
    at32(recOs2 + 8, uint32_t(os2)), at32(recOs2 + 12, 78);
    return b;
}

void fonts(int argc, char** argv) {
    fontfile::Names n;
    const auto f = makeFont(u"Vice Sans Medium", u"Vice Sans Medium Italic", u"Vice Sans", 500, true);
    expect(fontfile::read(f.data(), f.size(), &n) && n.family == u"Vice Sans Medium" && n.typographic == u"Vice Sans" &&
               n.full == u"Vice Sans Medium Italic" && n.weight == 500 && n.italic && n.faces == 1,
           "a font's family (Windows, US English), typographic family, full name, weight and italic");
    const auto plain = makeFont(u"Plain", u"Plain Regular", u"", 400, false);
    expect(fontfile::read(plain.data(), plain.size(), &n) && n.typographic == u"Plain" && n.weight == 400 && !n.italic,
           "no typographic family: the family stands in for it");

    // A collection of that font: its header, then the font moved along by the header's 16 bytes (its tables' offsets
    // count from the file's start, so they move too).
    std::vector<uint8_t> ttc = {'t', 't', 'c', 'f', 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 16};
    std::vector<uint8_t> moved = f;
    for (int i = 0; i < 2; ++i) {
        const size_t at = 12 + i * 16 + 8;
        uint32_t o = uint32_t(moved[at]) << 24 | uint32_t(moved[at + 1]) << 16 | uint32_t(moved[at + 2]) << 8 | moved[at + 3];
        o += 16;
        moved[at] = uint8_t(o >> 24), moved[at + 1] = uint8_t(o >> 16), moved[at + 2] = uint8_t(o >> 8), moved[at + 3] = uint8_t(o);
    }
    ttc.insert(ttc.end(), moved.begin(), moved.end());
    expect(fontfile::read(ttc.data(), ttc.size(), &n) && n.family == u"Vice Sans Medium" && n.faces == 1,
           "the first font of a collection (.ttc)");

    // Cut anywhere before its style table ends its name table too: not a font. Cut anywhere at all: nothing is read past
    // the end (animtest is also run under AddressSanitizer, every length below).
    bool none = true;
    for (size_t cut = 0; cut < f.size() - 78; ++cut) none = none && !fontfile::read(f.data(), cut, &n);
    for (size_t cut = 0; cut <= ttc.size(); ++cut) {
        std::vector<uint8_t> part(ttc.begin(), ttc.begin() + long(cut));  // exactly that long: a read past it is caught
        fontfile::read(part.data(), part.size(), &n);
    }
    const std::string png = "\x89PNG\r\n\x1a\n and more bytes after it, not a font at all";
    std::vector<uint8_t> zero(64, 0);
    expect(none && !fontfile::read(reinterpret_cast<const uint8_t*>(png.data()), png.size(), &n) &&
               !fontfile::read(zero.data(), zero.size(), &n) && !fontfile::read(nullptr, 10, &n),
           "a font cut off before its names end, a PNG, zeros and no data are not fonts");
    auto noFamily = makeFont(u"", u"Full", u"", 400, false);
    expect(!fontfile::read(noFamily.data(), noFamily.size(), &n), "a font without a family name is refused");

    for (int i = 1; i < argc; ++i) {
        std::ifstream in(argv[i], std::ios::binary);
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto ascii = [](const std::u16string& s) {
            std::string o;
            for (char16_t c : s) o.push_back(c < 128 ? char(c) : '?');
            return o;
        };
        const bool ok = fontfile::read(data.data(), data.size(), &n);
        printf("%s %s: family \"%s\", typographic \"%s\", full \"%s\", weight %d%s, %d face(s)\n", ok ? "pass" : "FAIL",
               argv[i], ascii(n.family).c_str(), ascii(n.typographic).c_str(), ascii(n.full).c_str(), n.weight,
               n.italic ? ", italic" : "", n.faces);
        (ok ? passed : failed)++;
    }
}

}  // namespace

int main(int argc, char** argv) {
    timing();
    compositing();
    fonts(argc, argv);
    printf("%s: %d passed, %d failed\n", failed ? "FAIL" : "PASS", passed, failed);
    return failed ? 1 : 0;
}
