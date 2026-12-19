// The game's font glyphs and button icons as one picture with their places (gameAtlas, docs/PLUGINS.md). The glyphs
// and icons are vector outlines in two Scaleform movies of the player's own game files (gfxfontlib_efigs.gfx:
// DefineFont3 fonts; input_icons.gfx: shapes and sprites exported as Main_Button_<n>). This reads those movies (the
// SWF format, uncompressed "GFX") and draws them into one picture with our own code, so nothing of the game ships.
// No Windows types here, so it is tested on its own (tests/atlastest.cpp).
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace gameatlas {

struct Place {
    int x = 0, y = 0, w = 0, h = 0;  // in the picture, pixels
    float originX = 0, originY = 0;  // a glyph's pen point (on the baseline) from the place's top left, pixels
    float advance = 0;               // a glyph's advance, pixels
};
struct Font {
    std::string name;
    float ascent = 0, descent = 0, leading = 0;  // pixels at the atlas' size
    std::map<uint32_t, Place> glyphs;            // by character code
};
struct Atlas {
    int w = 0, h = 0;
    std::vector<uint32_t> px;  // premultiplied BGRA, 0xAARRGGBB
    float em = 0;              // the glyphs' em size, pixels
    float spread = 0;          // a distance field's reach, pixels (0: coverage, not a field)
    std::vector<Font> fonts;
    std::map<std::string, Place> icons;  // by export name without its path ("Main_Button_23")
};

namespace detail {

struct Bits {
    const uint8_t* d;
    size_t n, p;  // p counts bits
    bool ok = true;
    Bits(const uint8_t* d_, size_t n_, size_t at) : d(d_), n(n_), p(at * 8) {}
    uint32_t u(int k) {
        uint32_t v = 0;
        for (int i = 0; i < k; i++, p++) {
            if ((p >> 3) >= n) { ok = false; return 0; }
            v = v << 1 | ((d[p >> 3] >> (7 - (p & 7))) & 1);
        }
        return v;
    }
    int32_t s(int k) {
        const uint32_t v = u(k);
        return k && (v >> (k - 1)) & 1 ? static_cast<int32_t>(v | ~((1u << k) - 1) * (k < 32)) : static_cast<int32_t>(v);
    }
    void align() { p = (p + 7) & ~size_t(7); }
    size_t byte() { align(); return p >> 3; }
    uint8_t u8() { align(); return static_cast<uint8_t>(u(8)); }
    uint16_t u16() { const uint16_t lo = u8(); return static_cast<uint16_t>(lo | u8() << 8); }
    uint32_t u32() { const uint32_t lo = u16(); return lo | uint32_t(u16()) << 16; }
};

struct Matrix {
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;  // x' = a x + c y + tx, y' = b x + d y + ty
    Matrix then(const Matrix& o) const {  // this, then O
        return {o.a * a + o.c * b, o.b * a + o.d * b, o.a * c + o.c * d, o.b * c + o.d * d, o.a * tx + o.c * ty + o.tx,
                o.b * tx + o.d * ty + o.ty};
    }
    void apply(float x, float y, float* ox, float* oy) const { *ox = a * x + c * y + tx, *oy = b * x + d * y + ty; }
};
inline Matrix readMatrix(Bits& r) {
    r.align();
    Matrix m;
    if (r.u(1)) { const int k = r.u(5); m.a = r.s(k) / 65536.f; m.d = r.s(k) / 65536.f; }
    if (r.u(1)) { const int k = r.u(5); m.b = r.s(k) / 65536.f; m.c = r.s(k) / 65536.f; }
    const int k = r.u(5);
    m.tx = static_cast<float>(r.s(k));
    m.ty = static_cast<float>(r.s(k));
    r.align();
    return m;
}
struct Cx {  // a colour transform with alpha: channel * mul / 256 + add
    int mul[4] = {256, 256, 256, 256}, add[4] = {0, 0, 0, 0};
    Cx then(const Cx& o) const {
        Cx c;
        for (int i = 0; i < 4; i++) c.mul[i] = mul[i] * o.mul[i] / 256, c.add[i] = add[i] * o.mul[i] / 256 + o.add[i];
        return c;
    }
    uint32_t apply(uint32_t rgba) const {  // RGBA as 0xRRGGBBAA, straight
        int ch[4] = {int(rgba >> 24), int(rgba >> 16 & 255), int(rgba >> 8 & 255), int(rgba & 255)};
        for (int i = 0; i < 4; i++) ch[i] = std::clamp(ch[i] * mul[i] / 256 + add[i], 0, 255);
        return uint32_t(ch[0]) << 24 | uint32_t(ch[1]) << 16 | uint32_t(ch[2]) << 8 | uint32_t(ch[3]);
    }
};
inline Cx readCx(Bits& r) {
    r.align();
    Cx c;
    const bool hasAdd = r.u(1), hasMul = r.u(1);
    const int k = r.u(4);
    if (hasMul) for (int i = 0; i < 4; i++) c.mul[i] = r.s(k);
    if (hasAdd) for (int i = 0; i < 4; i++) c.add[i] = r.s(k);
    r.align();
    return c;
}

struct Seg { float x0, y0, x1, y1; int fill0, fill1, line; };  // twips; style numbers from 1 (0 none), shape-wide
struct Shape {
    std::vector<uint32_t> fills;                      // RGBA, straight; 0 for a fill we don't draw (bitmaps)
    std::vector<std::pair<float, uint32_t>> lines;    // width in twips, RGBA
    std::vector<Seg> segs;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;             // bounds, twips
};

inline void readStyles(Bits& r, int version, Shape& sh) {
    auto colour = [&](bool alpha) {
        const uint32_t c = uint32_t(r.u8()) << 24 | uint32_t(r.u8()) << 16 | uint32_t(r.u8()) << 8;
        return c | (alpha ? r.u8() : 255u);
    };
    const bool alpha = version >= 3;
    unsigned n = r.u8();
    if (n == 0xFF && version >= 2) n = r.u16();
    for (unsigned i = 0; i < n && r.ok; i++) {
        const uint8_t type = r.u8();
        if (type == 0) {
            sh.fills.push_back(colour(alpha));
        } else if (type == 0x10 || type == 0x12 || type == 0x13) {  // a gradient: drawn in the mean of its colours
            readMatrix(r);
            const int stops = r.u8() & 15;
            unsigned sum[4] = {0, 0, 0, 0};
            for (int k = 0; k < stops; k++) {
                r.u8();
                const uint32_t c = colour(alpha);
                for (int j = 0; j < 4; j++) sum[j] += c >> (24 - 8 * j) & 255;
            }
            if (type == 0x13) r.u16();
            uint32_t c = 0;
            for (int j = 0; j < 4 && stops; j++) c |= (sum[j] / stops) << (24 - 8 * j);
            sh.fills.push_back(c);
        } else if (type >= 0x40 && type <= 0x43) {  // a bitmap fill: these movies' pictures aren't read
            r.u16();
            readMatrix(r);
            sh.fills.push_back(0);
        } else {
            r.ok = false;
        }
    }
    n = r.u8();
    if (n == 0xFF) n = r.u16();
    for (unsigned i = 0; i < n && r.ok; i++) {
        const float w = r.u16();
        sh.lines.push_back({w, colour(alpha)});
    }
}

// Shape records from the reader's place; with STYLES (DefineShape), new style lists may come part way.
inline void readRecords(Bits& r, int version, bool styles, Shape& sh) {
    int fillBits = r.u(4), lineBits = r.u(4);
    int fillBase = 0, lineBase = 0, f0 = 0, f1 = 0, ln = 0;
    float x = 0, y = 0;
    auto style = [](int v, int base) { return v ? v + base : 0; };
    while (r.ok) {
        if (r.u(1)) {  // an edge
            const bool straight = r.u(1);
            const int k = r.u(4) + 2;
            float nx, ny;
            if (straight) {
                if (r.u(1)) { nx = x + r.s(k); ny = y + r.s(k); }
                else if (r.u(1)) { nx = x; ny = y + r.s(k); }
                else { nx = x + r.s(k); ny = y; }
                sh.segs.push_back({x, y, nx, ny, f0, f1, ln});
            } else {  // a quadratic curve, flattened
                const float cx = x + r.s(k), cy = y + r.s(k);
                nx = cx + r.s(k), ny = cy + r.s(k);
                const float len = std::hypot(cx - x, cy - y) + std::hypot(nx - cx, ny - cy);
                const int parts = std::clamp(static_cast<int>(len / 40.f), 2, 16);  // about one per 2 px at 1:1
                float px = x, py = y;
                for (int i = 1; i <= parts; i++) {
                    const float t = float(i) / parts, u = 1 - t;
                    const float qx = u * u * x + 2 * u * t * cx + t * t * nx, qy = u * u * y + 2 * u * t * cy + t * t * ny;
                    sh.segs.push_back({px, py, qx, qy, f0, f1, ln});
                    px = qx, py = qy;
                }
            }
            x = nx, y = ny;
            continue;
        }
        const uint32_t flags = r.u(5);
        if (!flags) break;
        if (flags & 1) { const int k = r.u(5); x = static_cast<float>(r.s(k)); y = static_cast<float>(r.s(k)); }
        if (flags & 2) f0 = style(r.u(fillBits), fillBase);
        if (flags & 4) f1 = style(r.u(fillBits), fillBase);
        if (flags & 8) ln = style(r.u(lineBits), lineBase);
        if (flags & 16) {
            if (!styles) { r.ok = false; break; }
            fillBase = static_cast<int>(sh.fills.size());
            lineBase = static_cast<int>(sh.lines.size());
            readStyles(r, version, sh);
            fillBits = r.u(4), lineBits = r.u(4);
            f0 = f1 = ln = 0;
        }
    }
}

// Coverage of the segments' fill (nonzero winding) in a W x H grid; the segments in pixels, with a winding sign each.
struct Edge { float x0, y0, x1, y1; int dir; };
inline void cover(const std::vector<Edge>& edges, int w, int h, std::vector<float>& out) {
    out.assign(static_cast<size_t>(w) * h, 0.f);
    constexpr int kSub = 4;
    std::vector<std::pair<float, int>> xs;
    for (int row = 0; row < h; row++)
        for (int s = 0; s < kSub; s++) {
            const float y = row + (s + 0.5f) / kSub;
            xs.clear();
            for (const Edge& e : edges) {
                if (e.y0 == e.y1) continue;
                const bool down = e.y1 > e.y0;
                const float ya = down ? e.y0 : e.y1, yb = down ? e.y1 : e.y0;
                if (y < ya || y >= yb) continue;
                xs.push_back({e.x0 + (y - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0), down ? e.dir : -e.dir});
            }
            std::sort(xs.begin(), xs.end());
            int wind = 0;
            for (size_t i = 0; i + 1 < xs.size(); i++) {
                wind += xs[i].second;
                if (!wind) continue;
                const float a = std::max(xs[i].first, 0.f), b = std::min(xs[i + 1].first, float(w));
                for (int c = static_cast<int>(a); c < w && c < b; c++) {
                    const float l = std::max(a, float(c)), r = std::min(b, float(c + 1));
                    if (r > l) out[static_cast<size_t>(row) * w + c] += (r - l) / kSub;
                }
            }
        }
}

// RGBA (straight) at COVERAGE over a premultiplied BGRA picture.
inline void blend(std::vector<uint32_t>& px, const std::vector<float>& cov, uint32_t rgba) {
    const float a = (rgba & 255) / 255.f;
    const float rgb[3] = {float(rgba >> 24), float(rgba >> 16 & 255), float(rgba >> 8 & 255)};
    for (size_t i = 0; i < px.size(); i++) {
        const float k = std::min(cov[i], 1.f) * a;
        if (k <= 0) continue;
        const uint32_t d = px[i];
        const float keep = 1 - k;
        auto ch = [&](int shift, float src) { return static_cast<uint32_t>(std::lround(src * k + ((d >> shift) & 255) * keep)) & 255; };
        px[i] = ch(24, 255.f) << 24 | ch(16, rgb[0]) << 16 | ch(8, rgb[1]) << 8 | ch(0, rgb[2]);
    }
}

// One shape placed into a picture: TO maps the shape's twips to the picture's pixels.
inline void draw(const Shape& sh, const Matrix& to, const Cx& cx, int w, int h, std::vector<uint32_t>& px) {
    std::vector<Edge> edges;
    std::vector<float> cov;
    auto pt = [&](float x, float y, float* ox, float* oy) { to.apply(x, y, ox, oy); };
    for (size_t f = 1; f <= sh.fills.size(); f++) {
        if (!sh.fills[f - 1]) continue;
        edges.clear();
        for (const Seg& s : sh.segs) {
            if (s.fill0 != int(f) && s.fill1 != int(f)) continue;
            if (s.fill0 == s.fill1) continue;
            Edge e;
            pt(s.x0, s.y0, &e.x0, &e.y0);
            pt(s.x1, s.y1, &e.x1, &e.y1);
            e.dir = s.fill1 == int(f) ? 1 : -1;
            edges.push_back(e);
        }
        if (edges.empty()) continue;
        cover(edges, w, h, cov);
        blend(px, cov, cx.apply(sh.fills[f - 1]));
    }
    const float scale = std::sqrt(std::fabs(to.a * to.d - to.b * to.c));
    for (size_t l = 1; l <= sh.lines.size(); l++) {
        edges.clear();
        const float half = std::max(sh.lines[l - 1].first * scale, 1.f) / 2;  // a hairline (width 0) draws 1 px
        auto poly = [&](const std::vector<std::pair<float, float>>& p) {  // counter-clockwise, so they add up
            float area = 0;
            for (size_t i = 0; i < p.size(); i++) {
                const auto& a = p[i];
                const auto& b = p[(i + 1) % p.size()];
                area += a.first * b.second - b.first * a.second;
            }
            for (size_t i = 0; i < p.size(); i++) {
                const auto& a = p[i];
                const auto& b = p[(i + 1) % p.size()];
                edges.push_back(area >= 0 ? Edge{a.first, a.second, b.first, b.second, 1} : Edge{b.first, b.second, a.first, a.second, 1});
            }
        };
        auto dot = [&](float x, float y) {
            std::vector<std::pair<float, float>> p;
            for (int i = 0; i < 8; i++) p.push_back({x + half * std::cos(i * 0.785398f), y + half * std::sin(i * 0.785398f)});
            poly(p);
        };
        for (const Seg& s : sh.segs) {
            if (s.line != int(l)) continue;
            float x0, y0, x1, y1;
            pt(s.x0, s.y0, &x0, &y0);
            pt(s.x1, s.y1, &x1, &y1);
            const float len = std::hypot(x1 - x0, y1 - y0);
            if (len > 0) {
                const float nx = -(y1 - y0) / len * half, ny = (x1 - x0) / len * half;
                poly({{x0 + nx, y0 + ny}, {x1 + nx, y1 + ny}, {x1 - nx, y1 - ny}, {x0 - nx, y0 - ny}});
            }
            dot(x0, y0);
            dot(x1, y1);
        }
        if (edges.empty()) continue;
        cover(edges, w, h, cov);
        blend(px, cov, cx.apply(sh.lines[l - 1].second));
    }
}

// A glyph's signed distance field (W17): each pixel holds 0.5 at the outline, up to 1 inside and down to 0 outside,
// SPREAD pixels out; stored as premultiplied white (the field in every channel). Inside is the glyph's coverage
// (nonzero, sampled as draw does); the distance is to the nearest flattened edge, worked out only within SPREAD of each.
inline void sdf(const Shape& sh, const Matrix& to, int w, int h, float spread, std::vector<uint32_t>& px) {
    std::vector<Edge> edges;
    for (const Seg& s : sh.segs) {
        if (s.fill0 == s.fill1) continue;
        Edge e;
        to.apply(s.x0, s.y0, &e.x0, &e.y0);
        to.apply(s.x1, s.y1, &e.x1, &e.y1);
        e.dir = s.fill1 ? 1 : -1;
        edges.push_back(e);
    }
    auto winding = [&](float x, float y) {  // nonzero winding at a point: the edges crossed going right from it
        int wind = 0;
        for (const Edge& e : edges) {
            if (e.y0 == e.y1) continue;
            const bool down = e.y1 > e.y0;
            if (y < (down ? e.y0 : e.y1) || y >= (down ? e.y1 : e.y0)) continue;
            if (e.x0 + (y - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0) > x) wind += down ? e.dir : -e.dir;
        }
        return wind;
    };
    // the distance is to the outline only: an edge inside the filled shape (where two strokes of a glyph overlap)
    // has the shape on both sides and is left out
    std::vector<float> dist(static_cast<size_t>(w) * h, spread);
    for (const Edge& e : edges) {
        const float dx = e.x1 - e.x0, dy = e.y1 - e.y0, len2 = dx * dx + dy * dy;
        if (len2 <= 0) continue;
        const float len = std::sqrt(len2), nx = -dy / len * 0.25f, ny = dx / len * 0.25f;
        const float mx = (e.x0 + e.x1) / 2, my = (e.y0 + e.y1) / 2;
        if ((winding(mx + nx, my + ny) != 0) == (winding(mx - nx, my - ny) != 0)) continue;
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min(e.x0, e.x1) - spread))),
                  x1 = std::min(w - 1, static_cast<int>(std::ceil(std::max(e.x0, e.x1) + spread)));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min(e.y0, e.y1) - spread))),
                  y1 = std::min(h - 1, static_cast<int>(std::ceil(std::max(e.y0, e.y1) + spread)));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const float px0 = x + 0.5f - e.x0, py0 = y + 0.5f - e.y0;
                const float t = std::clamp((px0 * dx + py0 * dy) / len2, 0.f, 1.f);
                const float ex = px0 - t * dx, ey = py0 - t * dy;
                float& d = dist[static_cast<size_t>(y) * w + x];
                d = std::min(d, std::sqrt(ex * ex + ey * ey));
            }
    }
    // inside or out at each pixel's centre (nonzero winding along the row through it), so the sign matches the
    // distance, which is measured from the centre too
    std::vector<uint8_t> in(static_cast<size_t>(w) * h, 0);
    std::vector<std::pair<float, int>> xs;
    for (int row = 0; row < h; row++) {
        const float y = row + 0.5f;
        xs.clear();
        for (const Edge& e : edges) {
            if (e.y0 == e.y1) continue;
            const bool down = e.y1 > e.y0;
            if (y < (down ? e.y0 : e.y1) || y >= (down ? e.y1 : e.y0)) continue;
            xs.push_back({e.x0 + (y - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0), down ? e.dir : -e.dir});
        }
        std::sort(xs.begin(), xs.end());
        int wind = 0;
        size_t k = 0;
        for (int col = 0; col < w; col++) {
            const float x = col + 0.5f;
            while (k < xs.size() && xs[k].first <= x) wind += xs[k++].second;
            in[static_cast<size_t>(row) * w + col] = wind != 0;
        }
    }
    px.assign(static_cast<size_t>(w) * h, 0);
    for (size_t i = 0; i < px.size(); i++) {
        const float sd = in[i] ? dist[i] : -dist[i];
        const uint32_t v = static_cast<uint32_t>(std::lround(std::clamp(0.5f + sd / (2 * spread), 0.f, 1.f) * 255.f));
        px[i] = v << 24 | v << 16 | v << 8 | v;
    }
}

struct Placed { uint16_t id; Matrix m; Cx cx; };
struct Movie {
    std::map<uint16_t, Shape> shapes;
    std::map<uint16_t, std::vector<Placed>> sprites;  // the first frame's display list, by depth
    std::map<std::string, uint16_t> exports;
    struct Glyphs { std::string name; float ascent = 0, descent = 0, leading = 0; std::vector<Shape> shapes;
                    std::vector<uint32_t> codes; std::vector<float> advances; };
    std::vector<Glyphs> fonts;
};

inline void bounds(Shape& sh) {
    if (sh.segs.empty()) return;
    sh.x0 = sh.x1 = sh.segs[0].x0, sh.y0 = sh.y1 = sh.segs[0].y0;
    for (const Seg& s : sh.segs) {
        const float half = s.line && s.line <= int(sh.lines.size()) ? sh.lines[s.line - 1].first / 2 : 0;
        sh.x0 = std::min({sh.x0, s.x0 - half, s.x1 - half}), sh.x1 = std::max({sh.x1, s.x0 + half, s.x1 + half});
        sh.y0 = std::min({sh.y0, s.y0 - half, s.y1 - half}), sh.y1 = std::max({sh.y1, s.y0 + half, s.y1 + half});
    }
}

inline std::vector<Placed> readSprite(const uint8_t* d, size_t n);
// Walks a tag list (a movie's or a sprite's); ON gets each tag's code and body.
template <class On> bool tags(const uint8_t* d, size_t n, size_t at, On on) {
    while (at + 2 <= n) {
        const uint16_t h = static_cast<uint16_t>(d[at] | d[at + 1] << 8);
        at += 2;
        size_t len = h & 0x3F;
        if (len == 0x3F) {
            if (at + 4 > n) return false;
            len = d[at] | d[at + 1] << 8 | d[at + 2] << 16 | size_t(d[at + 3]) << 24;
            at += 4;
        }
        if (len > n - at) return false;
        if (!on(h >> 6, d + at, len)) return true;
        at += len;
        if ((h >> 6) == 0) return true;
    }
    return false;
}

inline std::vector<Placed> readSprite(const uint8_t* d, size_t n) {
    std::map<uint16_t, Placed> byDepth;
    if (n < 4) return {};
    tags(d, n, 4, [&](int code, const uint8_t* b, size_t len) {
        if (code == 1) return false;  // the first frame only
        if (code != 26 && code != 70) return true;
        Bits r(b, len, 0);
        const uint8_t f = r.u8();
        uint8_t f2 = 0;
        if (code == 70) f2 = r.u8();
        const uint16_t depth = r.u16();
        if (code == 70 && (f2 & 0x08 || (f2 & 0x10 && f & 0x02))) {  // a class name: skipped
            while (r.ok && r.u8()) {}
        }
        Placed& p = byDepth[depth];
        if (f & 0x02) p.id = r.u16();
        if (f & 0x04) p.m = readMatrix(r);
        if (f & 0x08) p.cx = readCx(r);
        return true;
    });
    std::vector<Placed> out;
    for (auto& [depth, p] : byDepth)
        if (p.id) out.push_back(p);
    return out;
}

inline bool readFont3(const uint8_t* b, size_t len, Movie::Glyphs& g) {
    Bits r(b, len, 0);
    r.u16();
    const uint8_t flags = r.u8();
    r.u8();
    const int nameLen = r.u8();
    for (int i = 0; i < nameLen && r.ok; i++) {
        const char c = static_cast<char>(r.u8());
        if (c) g.name += c;
    }
    const unsigned count = r.u16();
    const size_t table = r.byte();
    const bool wideOffsets = flags & 0x08, wideCodes = flags & 0x04;
    std::vector<uint32_t> offs(count + 1);
    for (unsigned i = 0; i <= count && r.ok; i++) offs[i] = wideOffsets ? r.u32() : r.u16();
    if (!r.ok) return false;
    for (unsigned i = 0; i < count; i++) {
        Shape sh;
        sh.fills.push_back(0xFFFFFFFFu);  // fill style 1: white
        Bits s(b, len, table + offs[i]);
        readRecords(s, 1, false, sh);
        if (!s.ok) return false;
        bounds(sh);
        g.shapes.push_back(std::move(sh));
    }
    r = Bits(b, len, table + offs[count]);
    for (unsigned i = 0; i < count && r.ok; i++) g.codes.push_back(wideCodes ? r.u16() : r.u8());
    if (flags & 0x80) {
        g.ascent = r.u16(), g.descent = r.u16(), g.leading = static_cast<int16_t>(r.u16());
        for (unsigned i = 0; i < count && r.ok; i++) g.advances.push_back(static_cast<int16_t>(r.u16()));
    }
    g.advances.resize(count, 0);
    return r.ok;
}

inline bool readMovie(const uint8_t* d, size_t n, Movie& mv, std::string* why) {
    if (n < 12 || std::memcmp(d, "GFX", 3) != 0 && std::memcmp(d, "FWS", 3) != 0) {
        if (why) *why = "not an uncompressed GFX or SWF movie";
        return false;
    }
    Bits r(d, n, 8);
    const int k = r.u(5);
    r.u(k * 4);
    const size_t at = r.byte() + 4;
    bool bad = false;
    const bool ended = tags(d, n, at, [&](int code, const uint8_t* b, size_t len) {
        if (code == 2 || code == 22 || code == 32) {  // DefineShape, 2, 3
            const int version = code == 2 ? 1 : code == 22 ? 2 : 3;
            Bits s(b, len, 0);
            const uint16_t id = s.u16();
            const int kb = s.u(5);
            s.u(kb * 4);
            Shape sh;
            readStyles(s, version, sh);
            readRecords(s, version, true, sh);
            if (!s.ok) return bad = true, false;
            bounds(sh);
            mv.shapes[id] = std::move(sh);
        } else if (code == 39 && len >= 4) {
            mv.sprites[static_cast<uint16_t>(b[0] | b[1] << 8)] = readSprite(b, len);
        } else if (code == 56 && len >= 2) {
            Bits s(b, len, 0);
            const unsigned count = s.u16();
            for (unsigned i = 0; i < count && s.ok; i++) {
                const uint16_t id = s.u16();
                std::string name;
                for (char c; s.ok && (c = static_cast<char>(s.u8()));) name += c;
                mv.exports[name] = id;
            }
        } else if (code == 75) {
            Movie::Glyphs g;
            if (!readFont3(b, len, g)) return bad = true, false;
            mv.fonts.push_back(std::move(g));
        }
        return true;
    });
    if (bad || !ended) {
        if (why) *why = bad ? "a shape or font that doesn't read" : "the movie's tags run past its end";
        return false;
    }
    return true;
}

// Every shape a character draws, with the matrix and colour transform to it (sprites in sprites, 8 deep at most).
inline void flatten(const Movie& mv, uint16_t id, const Matrix& m, const Cx& cx, std::vector<std::pair<const Shape*, Placed>>& out, int deep = 0) {
    if (deep > 8) return;
    if (auto s = mv.shapes.find(id); s != mv.shapes.end()) return out.push_back({&s->second, {id, m, cx}});
    if (auto sp = mv.sprites.find(id); sp != mv.sprites.end())
        for (const Placed& p : sp->second) flatten(mv, p.id, p.m.then(m), p.cx.then(cx), out, deep + 1);
}

// A picture of W x H to place, drawn by DRAW into its own pixels.
struct Item { int w, h; std::vector<uint32_t> px; Place place; int font = -1; uint32_t code = 0; std::string icon; };

// Shelf packing, tallest first, 2 px apart; the picture is WIDTH wide and as tall as it needs (false past 8192).
inline bool pack(std::vector<Item>& items, int width, Atlas& a) {
    std::vector<Item*> order;
    for (Item& it : items) order.push_back(&it);
    std::stable_sort(order.begin(), order.end(), [](const Item* x, const Item* y) { return x->h > y->h; });
    int x = 0, y = 0, shelf = 0;
    for (Item* it : order) {
        if (it->w + 2 > width) return false;
        if (x + it->w + 2 > width) x = 0, y += shelf, shelf = 0;
        it->place.x = x + 1, it->place.y = y + 1;
        x += it->w + 2;
        shelf = std::max(shelf, it->h + 2);
    }
    a.w = width, a.h = y + shelf;
    if (a.h > 8192) return false;
    a.px.assign(static_cast<size_t>(a.w) * a.h, 0);
    for (Item* it : order)
        for (int r = 0; r < it->h; r++)
            std::copy_n(&it->px[static_cast<size_t>(r) * it->w], it->w, &a.px[static_cast<size_t>(it->place.y + r) * a.w + it->place.x]);
    return true;
}

}  // namespace detail

// The atlas from the two movies' bytes: every glyph of every font at EM pixels to the em, and every exported icon at
// ICONSCALE times its own size; with ONLYFONT, that font's glyphs alone (case ignored) and no icons. False with WHY
// when a movie doesn't read, there is no such font, or the picture would be too big (8192 x 8192 at most).
// With SPREAD over 0 the glyphs are signed distance fields (sdf above), each SPREAD pixels bigger on every side, and
// there are no icons (they are pictures of several colours, not shapes of one).
inline bool build(const std::vector<uint8_t>& fonts, const std::vector<uint8_t>& icons, float em, float iconScale,
                  Atlas& out, std::string* why, const char* onlyFont = nullptr, float spread = 0) {
    using namespace detail;
    Movie fm, im;
    std::string w;
    if (!readMovie(fonts.data(), fonts.size(), fm, &w)) return why && (*why = "fonts: " + w, true), false;
    if (!readMovie(icons.data(), icons.size(), im, &w)) return why && (*why = "icons: " + w, true), false;
    std::vector<Item> items;
    out = Atlas{};
    out.em = em;
    out.spread = spread;
    const float k = em / 20480.f;  // DefineFont3: 1024 units to the em, in twips
    auto same = [](const std::string& a, const char* b) {
        if (a.size() != std::strlen(b)) return false;
        for (size_t i = 0; i < a.size(); i++)
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
        return true;
    };
    for (size_t f = 0; f < fm.fonts.size(); f++) {
        const Movie::Glyphs& g = fm.fonts[f];
        if (onlyFont && !same(g.name, onlyFont)) continue;
        Font font;
        font.name = g.name, font.ascent = g.ascent * k, font.descent = g.descent * k, font.leading = g.leading * k;
        out.fonts.push_back(font);
        const int fontIndex = static_cast<int>(out.fonts.size()) - 1;
        for (size_t i = 0; i < g.shapes.size() && i < g.codes.size(); i++) {
            const Shape& sh = g.shapes[i];
            Item it{};
            it.font = fontIndex, it.code = g.codes[i];
            it.place.advance = g.advances[i] * k;
            if (sh.segs.empty()) {  // a space: a place with no pixels
                it.w = it.h = 0;
                items.push_back(std::move(it));
                continue;
            }
            const int pad = static_cast<int>(std::ceil(spread));
            const int left = static_cast<int>(std::floor(sh.x0 * k)) - pad, top = static_cast<int>(std::floor(sh.y0 * k)) - pad;
            it.w = static_cast<int>(std::ceil(sh.x1 * k)) + pad - left + 1, it.h = static_cast<int>(std::ceil(sh.y1 * k)) + pad - top + 1;
            it.place.originX = float(-left), it.place.originY = float(-top);
            it.px.assign(static_cast<size_t>(it.w) * it.h, 0);
            if (spread > 0) sdf(sh, Matrix{k, 0, 0, k, -float(left), -float(top)}, it.w, it.h, spread, it.px);
            else draw(sh, Matrix{k, 0, 0, k, -float(left), -float(top)}, Cx{}, it.w, it.h, it.px);
            items.push_back(std::move(it));
        }
    }
    if (onlyFont && out.fonts.empty()) return why && (*why = std::string("no font ") + onlyFont + " in the game's font movie", true), false;
    const float s = iconScale / 20.f;
    for (const auto& [name, id] : im.exports) {
        if (onlyFont || spread > 0) break;
        std::vector<std::pair<const Shape*, Placed>> parts;
        flatten(im, id, Matrix{}, Cx{}, parts);
        if (parts.empty()) continue;
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (const auto& [sh, p] : parts)
            for (int c = 0; c < 4; c++) {
                float x, y;
                p.m.apply(c & 1 ? sh->x1 : sh->x0, c & 2 ? sh->y1 : sh->y0, &x, &y);
                x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
            }
        if (!(x1 > x0 && y1 > y0)) continue;
        Item it{};
        it.icon = name.substr(name.find_last_of('.') == std::string::npos ? 0 : name.find_last_of('.') + 1);
        const int left = static_cast<int>(std::floor(x0 * s)), top = static_cast<int>(std::floor(y0 * s));
        it.w = static_cast<int>(std::ceil(x1 * s)) - left + 1, it.h = static_cast<int>(std::ceil(y1 * s)) - top + 1;
        if (it.w > 1024 || it.h > 1024) continue;
        it.px.assign(static_cast<size_t>(it.w) * it.h, 0);
        for (const auto& [sh, p] : parts)
            draw(*sh, p.m.then(Matrix{s, 0, 0, s, -float(left), -float(top)}), p.cx, it.w, it.h, it.px);
        items.push_back(std::move(it));
    }
    // 2048 wide while that's under 8192 tall, else 4096, then 8192
    bool packed = false;
    for (int width : {2048, 4096, 8192})
        if ((packed = pack(items, width, out))) break;
    if (!packed) return why && (*why = "the picture would be over 8192 x 8192 pixels", true), false;
    for (Item& it : items) {
        it.place.w = it.w, it.place.h = it.h;
        if (it.font >= 0) out.fonts[it.font].glyphs[it.code] = it.place;
        else out.icons[it.icon] = it.place;
    }
    return true;
}

}  // namespace gameatlas
