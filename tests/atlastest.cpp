// src/gameatlas.h on its own: a small movie made here (a font of two glyphs, a shape, a sprite placing it twice, an
// export) is read and drawn, and the places checked. With the two game movies given (gfxfontlib_efigs.gfx and
// input_icons.gfx, from the player's own files), it builds the real atlas and writes it to atlastest.png to look at.
// build/Release/atlastest.exe [fonts.gfx icons.gfx]
#include "../src/gameatlas.h"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace {
int g_fail;
void check(const char* what, bool ok) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_fail++;
}

struct BitW {
    std::vector<uint8_t> b;
    int bit = 0;
    void u(uint32_t v, int k) {
        for (int i = k - 1; i >= 0; i--) {
            if (!bit) b.push_back(0);
            b.back() |= ((v >> i) & 1) << (7 - bit);
            bit = (bit + 1) & 7;
        }
    }
    void s(int32_t v, int k) { u(static_cast<uint32_t>(v) & ((1u << k) - 1), k); }
    void align() { bit = 0; }
    void u8(int v) { align(); b.push_back(static_cast<uint8_t>(v)); }
    void u16(int v) { u8(v & 255); u8(v >> 8 & 255); }
    void bytes(const std::vector<uint8_t>& o) { align(); b.insert(b.end(), o.begin(), o.end()); }
};
// A closed box from (x0,y0) to (x1,y1), twips, filled with style F on its left (fill1), as shape records.
void box(BitW& w, int x0, int y0, int x1, int y1, int fillBits, int f) {
    w.u(0, 1); w.u(0x01 | 0x04, 5);  // a style change: move to, fill1
    w.u(15, 5); w.s(x0, 15); w.s(y0, 15);
    w.u(f, fillBits);
    const int pts[4][2] = {{x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}};
    int x = x0, y = y0;
    for (auto& p : pts) {
        w.u(1, 1); w.u(1, 1); w.u(13, 4);  // edge, straight, 15 bits
        w.u(1, 1); w.s(p[0] - x, 15); w.s(p[1] - y, 15);
        x = p[0], y = p[1];
    }
}
void tag(std::vector<uint8_t>& out, int code, const std::vector<uint8_t>& body) {
    const uint16_t h = static_cast<uint16_t>(code << 6 | 0x3F);
    out.push_back(h & 255), out.push_back(h >> 8);
    for (int i = 0; i < 4; i++) out.push_back(static_cast<uint8_t>(body.size() >> (8 * i)));
    out.insert(out.end(), body.begin(), body.end());
}
std::vector<uint8_t> movie(const std::vector<uint8_t>& tags) {
    std::vector<uint8_t> m = {'G', 'F', 'X', 10, 0, 0, 0, 0};
    BitW r;
    r.u(1, 5); r.u(0, 4);  // an empty RECT of 1-bit fields
    m.insert(m.end(), r.b.begin(), r.b.end());
    m.push_back(0), m.push_back(24), m.push_back(1), m.push_back(0);  // frame rate, frames
    m.insert(m.end(), tags.begin(), tags.end());
    m.push_back(0), m.push_back(0);  // End
    return m;
}

// The font: "A" a box 0..10240 wide, -14336..0 tall (above the baseline), advance 12288; " " empty, advance 6144.
std::vector<uint8_t> fontMovie() {
    std::vector<BitW> glyphs(2);
    glyphs[0].u(1, 4); glyphs[0].u(0, 4);
    box(glyphs[0], 0, -14336, 10240, 0, 1, 1);
    glyphs[0].u(0, 1); glyphs[0].u(0, 5);
    glyphs[1].u(1, 4); glyphs[1].u(0, 4); glyphs[1].u(0, 1); glyphs[1].u(0, 5);
    BitW f;
    f.u16(1); f.u8(0x80 | 0x04); f.u8(1);
    const char name[] = "testfont";
    f.u8(sizeof(name));
    for (char c : name) f.u8(c);
    f.u16(2);
    const int table = 2 * 3;  // three 16-bit offsets: two glyphs and the code table
    f.u16(table);
    f.u16(table + static_cast<int>(glyphs[0].b.size()));
    f.u16(table + static_cast<int>(glyphs[0].b.size() + glyphs[1].b.size()));
    f.bytes(glyphs[0].b);
    f.bytes(glyphs[1].b);
    f.u16('A'); f.u16(' ');
    f.u16(18432); f.u16(4096); f.u16(0);  // ascent, descent, leading
    f.u16(12288); f.u16(6144);
    f.u16(0);  // no bounds read: an empty kerning count stands in
    std::vector<uint8_t> tags;
    tag(tags, 75, f.b);
    return movie(tags);
}
// The icons: shape 1 a red box 0..400 x 0..200 twips (20 x 10 px); sprite 2 places it at depth 1 and again at depth 2
// moved 400 twips right; exported as "pkg.Main_Button_1".
std::vector<uint8_t> iconMovie() {
    BitW s;
    s.u16(1);
    s.u(15, 5); s.s(0, 15); s.s(400, 15); s.s(0, 15); s.s(200, 15);
    s.u8(1); s.u8(0); s.u8(255); s.u8(0); s.u8(0); s.u8(255);  // one solid fill, RGBA red
    s.u8(0);                                                   // no lines
    s.align(); s.u(1, 4); s.u(0, 4);
    box(s, 0, 0, 400, 200, 1, 1);
    s.u(0, 1); s.u(0, 5);
    BitW sp;
    sp.u16(2); sp.u16(1);
    std::vector<uint8_t> inner;
    BitW p1; p1.u8(0x02); p1.u16(1); p1.u16(1);
    tag(inner, 26, p1.b);
    BitW p2; p2.u8(0x02 | 0x04); p2.u16(2); p2.u16(1);
    p2.align(); p2.u(0, 1); p2.u(0, 1); p2.u(10, 5); p2.s(400, 10); p2.s(0, 10);
    tag(inner, 26, p2.b);
    inner.push_back(0x40), inner.push_back(0);  // ShowFrame
    inner.push_back(0), inner.push_back(0);     // End
    sp.bytes(inner);
    BitW ex;
    ex.u16(1); ex.u16(2);
    for (char c : std::string("pkg.Main_Button_1")) ex.u8(c);
    ex.u8(0);
    std::vector<uint8_t> tags;
    tag(tags, 32, s.b);
    tag(tags, 39, sp.b);
    tag(tags, 56, ex.b);
    return movie(tags);
}

uint32_t crc(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFF) {
    for (size_t i = 0; i < n; i++) {
        c ^= d[i];
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1;
    }
    return c;
}
// An RGBA PNG with stored (uncompressed) deflate blocks: big, but no zlib needed.
void writePng(const char* path, const gameatlas::Atlas& a) {
    std::vector<uint8_t> raw;
    for (int y = 0; y < a.h; y++) {
        raw.push_back(0);
        for (int x = 0; x < a.w; x++) {
            const uint32_t p = a.px[static_cast<size_t>(y) * a.w + x];
            const uint32_t al = p >> 24;
            auto un = [&](int sh) { return static_cast<uint8_t>(al ? std::min<uint32_t>(255, ((p >> sh) & 255) * 255 / al) : 0); };
            raw.push_back(un(16)), raw.push_back(un(8)), raw.push_back(un(0)), raw.push_back(static_cast<uint8_t>(al));
        }
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t s1 = 1, s2 = 0;
    for (uint8_t c : raw) s1 = (s1 + c) % 65521, s2 = (s2 + s1) % 65521;
    for (size_t at = 0; at < raw.size() || at == 0;) {
        const size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size()), z.push_back(n & 255), z.push_back(n >> 8 & 255);
        z.push_back(~n & 255), z.push_back(~n >> 8 & 255);
        z.insert(z.end(), raw.begin() + at, raw.begin() + at + n);
        at += n;
        if (at == raw.size()) break;
    }
    const uint32_t ad = s2 << 16 | s1;
    for (int i = 3; i >= 0; i--) z.push_back(static_cast<uint8_t>(ad >> (8 * i)));
    std::ofstream o(path, std::ios::binary);
    auto be = [&](uint32_t v) { for (int i = 3; i >= 0; i--) o.put(static_cast<char>(v >> (8 * i))); };
    auto chunk = [&](const char* t, const std::vector<uint8_t>& d) {
        be(static_cast<uint32_t>(d.size()));
        std::vector<uint8_t> td(t, t + 4);
        td.insert(td.end(), d.begin(), d.end());
        o.write(reinterpret_cast<const char*>(td.data()), td.size());
        be(crc(td.data(), td.size()) ^ 0xFFFFFFFF);
    };
    o.write("\x89PNG\r\n\x1a\n", 8);
    std::vector<uint8_t> ih;
    for (uint32_t v : {uint32_t(a.w), uint32_t(a.h)}) for (int i = 3; i >= 0; i--) ih.push_back(static_cast<uint8_t>(v >> (8 * i)));
    ih.insert(ih.end(), {8, 6, 0, 0, 0});
    chunk("IHDR", ih);
    chunk("IDAT", z);
    chunk("IEND", {});
}

std::vector<uint8_t> readAll(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
}  // namespace

int main(int argc, char** argv) {
    using namespace gameatlas;
    Atlas a;
    std::string why;
    const bool ok = build(fontMovie(), iconMovie(), 20.48f, 1.f, a, &why);  // em 20.48 px: 1000 twips to 1 px
    check(("the made-up movies build: " + why).c_str(), ok);
    if (ok) {
        check("one font, named testfont, with A and space", a.fonts.size() == 1 && a.fonts[0].name == "testfont" &&
                                                              a.fonts[0].glyphs.count('A') && a.fonts[0].glyphs.count(' '));
        const Place& A = a.fonts[0].glyphs['A'];
        printf("  A: %d,%d %dx%d origin %.1f,%.1f advance %.2f; ascent %.2f\n", A.x, A.y, A.w, A.h, A.originX, A.originY,
               A.advance, a.fonts[0].ascent);
        check("A is about 10 x 14 px, its pen point at its bottom left, advance 12.3 px",
              A.w >= 10 && A.w <= 12 && A.h >= 14 && A.h <= 16 && A.originX == 0 && A.originY >= 14 && std::fabs(A.advance - 12.288f) < 0.01f &&
                  std::fabs(a.fonts[0].ascent - 18.432f) < 0.01f);
        const uint32_t mid = a.px[static_cast<size_t>(A.y + A.h / 2) * a.w + A.x + A.w / 2];
        check("A's middle is opaque white", mid == 0xFFFFFFFFu);
        check("space has no pixels and advances 6 px", a.fonts[0].glyphs[' '].w == 0 && std::fabs(a.fonts[0].glyphs[' '].advance - 6.144f) < 0.01f);
        const bool has = a.icons.count("Main_Button_1");
        check("the export is an icon by its short name", has);
        if (has) {
            const Place& I = a.icons["Main_Button_1"];
            printf("  icon: %d,%d %dx%d\n", I.x, I.y, I.w, I.h);
            check("the icon is the two placed boxes: about 40 x 10 px", I.w >= 40 && I.w <= 42 && I.h >= 10 && I.h <= 12);
            const uint32_t l = a.px[static_cast<size_t>(I.y + 5) * a.w + I.x + 5], r = a.px[static_cast<size_t>(I.y + 5) * a.w + I.x + 35];
            check("both halves are opaque red", l == 0xFFFF0000u && r == 0xFFFF0000u);
        }
    }
    {  // one font alone at twice the size: no icons, places twice as big
        Atlas one;
        std::string w;
        const bool okOne = build(fontMovie(), iconMovie(), 40.96f, 2.f, one, &w, "TESTFONT");
        const Place& A2 = okOne && one.fonts.size() == 1 ? one.fonts[0].glyphs['A'] : Place{};
        printf("  testfont alone at 40.96: A %dx%d advance %.2f; %zu icons\n", A2.w, A2.h, A2.advance, one.icons.size());
        check("one font alone (its name in any case): only it, no icons, glyphs twice the size at twice the em",
              okOne && one.fonts.size() == 1 && one.icons.empty() && A2.w >= 20 && A2.w <= 23 && fabsf(A2.advance - 24.576f) < 0.02f);
        check("a font the movie hasn't is refused", !build(fontMovie(), iconMovie(), 32.f, 1.f, one, &w, "nofont") && w.find("nofont") != std::string::npos);
    }
    {  // a distance field: inside 1, outside 0, 0.5 on the outline, SPREAD pixels of padding each side; no icons
        Atlas f;
        std::string w;
        const bool okF = build(fontMovie(), iconMovie(), 40.96f, 1.f, f, &w, nullptr, 4.f);  // A is 20 x 28 px here
        const Place& A = okF ? f.fonts[0].glyphs['A'] : Place{};
        auto at = [&](int x, int y) { return f.px[static_cast<size_t>(A.y + y) * f.w + A.x + x] >> 24; };
        const unsigned mid = at(A.w / 2, A.h / 2), corner = at(0, 0), edge = at(4, A.h / 2);  // x 4: the left outline
        printf("  field: A %dx%d origin %.0f,%.0f; middle %u, corner %u, on the left edge %u; %zu icons\n", A.w, A.h, A.originX, A.originY, mid, corner,
               edge, f.icons.size());
        check("a distance field: 255 well inside, 0 outside, about 128 on the outline, the pen point moved by the padding, no icons",
              okF && mid == 255 && corner == 0 && edge > 90 && edge < 170 && A.originX == 4 && f.icons.empty() && f.spread == 4.f);
    }
    std::vector<uint8_t> junk = {'G', 'F', 'X', 10, 0, 0};
    check("a cut-off movie is refused", !build(junk, iconMovie(), 20.f, 1.f, a, &why) && !why.empty());
    if (argc == 3) {
        Atlas g;
        const bool built = build(readAll(argv[1]), readAll(argv[2]), 32.f, 1.f, g, &why);
        check(("the game's movies build: " + why).c_str(), built);
        if (built) {
            size_t glyphs = 0;
            for (const Font& f : g.fonts) glyphs += f.glyphs.size();
            printf("  %d x %d, %zu fonts, %zu glyphs, %zu icons\n", g.w, g.h, g.fonts.size(), glyphs, g.icons.size());
            for (const auto& [n, p] : g.icons) printf("  %s %dx%d\n", n.c_str(), p.w, p.h);
            writePng("atlastest.png", g);
            Atlas big, all64;
            const bool b1 = build(readAll(argv[1]), readAll(argv[2]), 180.f, 1.f, big, &why, "pricedown");
            const bool b2 = build(readAll(argv[1]), readAll(argv[2]), 64.f, 2.f, all64, &why);
            printf("  pricedown alone at 180: %d x %d; every font at 64: %d x %d\n", big.w, big.h, all64.w, all64.h);
            check("the game's pricedown alone at 180 px and every font at 64 px build", b1 && b2);
            if (b1) writePng("atlastest-pricedown180.png", big);
            Atlas field;
            const bool b3 = build(readAll(argv[1]), readAll(argv[2]), 48.f, 1.f, field, &why, nullptr, 6.f);
            printf("  every font as a distance field at 48, spread 6: %d x %d\n", field.w, field.h);
            check("the game's fonts as distance fields build", b3);
            if (b3) writePng("atlastest-sdf.png", field);
        }
    }
    printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
