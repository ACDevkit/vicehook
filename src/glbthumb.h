// A small picture of a model from a .glb file (the glTF that `vicerpf convert` and `vicerpf catalog ... --glb` write
// from the player's own game files), drawn on the CPU: every triangle of every mesh, its base colour texture (or
// factor), lit from the upper left, seen three-quarter from the front, fitted to the picture, on a clear background.
// Header-only, so tests/thumbtest.cpp checks it without the game. Skins and animations are ignored: vicerpf writes
// meshes in their rest pose. A texture is decoded by the caller's DECODE (ViceHook uses WIC); without one, or when it
// fails, the base colour factor is used.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace glbthumb {

// ---- a minimal JSON reader, enough for glTF
struct Json {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json& operator[](const char* k) const {
        static const Json none;
        for (auto& [n, v] : obj)
            if (n == k) return v;
        return none;
    }
    const Json& operator[](int i) const {
        static const Json none;
        return i >= 0 && static_cast<size_t>(i) < arr.size() ? arr[i] : none;
    }
    double n(double d = 0) const { return kind == Num ? num : d; }
    int i(int d = -1) const { return kind == Num ? static_cast<int>(num) : d; }
};

class Parser {
    const char *p, *e;
    int depth = 0;
    void ws() {
        while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    }
    bool str(std::string& out) {
        if (p >= e || *p != '"') return false;
        for (p++; p < e && *p != '"'; p++) {
            if (*p != '\\') {
                out += *p;
                continue;
            }
            if (++p >= e) return false;
            switch (*p) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':  // kept as '?': names only, never used as text
                    if (e - p < 5) return false;
                    p += 4, out += '?';
                    break;
                default: out += *p;
            }
        }
        if (p >= e) return false;
        p++;
        return true;
    }

public:
    Parser(const char* b, size_t n) : p(b), e(b + n) {}
    bool value(Json& v) {
        if (++depth > 64) return false;
        ws();
        if (p >= e) return false;
        bool ok = true;
        if (*p == '{') {
            v.kind = Json::Obj, p++;
            ws();
            if (p < e && *p == '}') p++;
            else
                for (;;) {
                    std::string k;
                    ws();
                    if (!str(k)) return false;
                    ws();
                    if (p >= e || *p++ != ':') return false;
                    v.obj.emplace_back(std::move(k), Json{});
                    if (!value(v.obj.back().second)) return false;
                    ws();
                    if (p < e && *p == ',') { p++; continue; }
                    if (p < e && *p == '}') { p++; break; }
                    return false;
                }
        } else if (*p == '[') {
            v.kind = Json::Arr, p++;
            ws();
            if (p < e && *p == ']') p++;
            else
                for (;;) {
                    v.arr.emplace_back();
                    if (!value(v.arr.back())) return false;
                    ws();
                    if (p < e && *p == ',') { p++; continue; }
                    if (p < e && *p == ']') { p++; break; }
                    return false;
                }
        } else if (*p == '"') {
            v.kind = Json::Str, ok = str(v.str);
        } else if (e - p >= 4 && !memcmp(p, "true", 4)) {
            v.kind = Json::Bool, v.num = 1, p += 4;
        } else if (e - p >= 5 && !memcmp(p, "false", 5)) {
            v.kind = Json::Bool, p += 5;
        } else if (e - p >= 4 && !memcmp(p, "null", 4)) {
            p += 4;
        } else {
            char* end = nullptr;
            std::string s(p, std::min<size_t>(e - p, 64));
            v.num = strtod(s.c_str(), &end);
            if (end == s.c_str()) return false;
            v.kind = Json::Num, p += end - s.c_str();
        }
        depth--;
        return ok;
    }
};

// ---- the picture
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> bgra;  // 0xAARRGGBB, straight alpha
};
// DECODE turns an embedded image (PNG or JPEG bytes) into BGRA pixels; false when it can't.
using Decode = std::function<bool(const uint8_t* bytes, size_t n, Image* out)>;

struct V3 {
    float x, y, z;
};
inline V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 norm(V3 a) {
    const float l = std::sqrt(dot(a, a));
    return l > 0 ? V3{a.x / l, a.y / l, a.z / l} : V3{0, 0, 1};
}

struct Mesh {  // one primitive, in model space
    std::vector<V3> pos, nrm;
    std::vector<float> uv;  // 2 per vertex, may be empty
    std::vector<uint32_t> idx;
    int texture = -1;  // index into Model::textures
    float colour[4] = {0.8f, 0.8f, 0.8f, 1};
    bool blend = false;
};
struct Model {
    std::vector<Mesh> meshes;
    std::vector<Image> textures;
};

namespace detail {
inline void mul(const float a[16], const float b[16], float o[16]) {  // column-major, o = a * b
    float t[16];
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) t[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
    memcpy(o, t, sizeof(t));
}
inline void local(const Json& node, float m[16]) {
    static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    memcpy(m, id, sizeof(id));
    const Json& mat = node["matrix"];
    if (mat.arr.size() == 16) {
        for (int i = 0; i < 16; i++) m[i] = static_cast<float>(mat[i].n());
        return;
    }
    const Json &t = node["translation"], &r = node["rotation"], &s = node["scale"];
    const float qx = static_cast<float>(r[0].n()), qy = static_cast<float>(r[1].n()), qz = static_cast<float>(r[2].n()),
                qw = static_cast<float>(r[3].n(1));
    const float sx = static_cast<float>(s[0].n(1)), sy = static_cast<float>(s[1].n(1)), sz = static_cast<float>(s[2].n(1));
    m[0] = (1 - 2 * (qy * qy + qz * qz)) * sx, m[1] = 2 * (qx * qy + qz * qw) * sx, m[2] = 2 * (qx * qz - qy * qw) * sx;
    m[4] = 2 * (qx * qy - qz * qw) * sy, m[5] = (1 - 2 * (qx * qx + qz * qz)) * sy, m[6] = 2 * (qy * qz + qx * qw) * sy;
    m[8] = 2 * (qx * qz + qy * qw) * sz, m[9] = 2 * (qy * qz - qx * qw) * sz, m[10] = (1 - 2 * (qx * qx + qy * qy)) * sz;
    m[12] = static_cast<float>(t[0].n()), m[13] = static_cast<float>(t[1].n()), m[14] = static_cast<float>(t[2].n());
}
}  // namespace detail

// Reads a .glb (binary glTF 2.0). False with WHY for anything it can't read; it never reads outside the file.
inline bool load(const uint8_t* b, size_t n, const Decode& decode, Model* out, std::string* why) {
    auto u32 = [&](size_t at) { uint32_t v; memcpy(&v, b + at, 4); return v; };
    if (n < 20 || u32(0) != 0x46546C67 || u32(4) != 2) return *why = "not a glTF 2.0 binary", false;
    const size_t jlen = u32(12);
    if (u32(16) != 0x4E4F534A || 20 + jlen > n) return *why = "no JSON chunk", false;
    Json j;
    if (!Parser(reinterpret_cast<const char*>(b + 20), jlen).value(j) || j.kind != Json::Obj) return *why = "its JSON doesn't read", false;
    const uint8_t* bin = nullptr;
    size_t binLen = 0;
    const size_t at = 20 + ((jlen + 3) & ~size_t{3});
    if (at + 8 <= n && u32(at + 4) == 0x004E4942) binLen = std::min<size_t>(u32(at), n - at - 8), bin = b + at + 8;
    // a view's bytes, checked against the BIN chunk
    auto view = [&](int v, size_t* len, size_t* stride) -> const uint8_t* {
        const Json& bv = j["bufferViews"][static_cast<int>(v)];
        if (bv.kind != Json::Obj || bv["buffer"].i(0) != 0 || !bin) return nullptr;
        const size_t off = static_cast<size_t>(bv["byteOffset"].n()), l = static_cast<size_t>(bv["byteLength"].n());
        if (off > binLen || l > binLen - off) return nullptr;
        *len = l;
        if (stride) *stride = static_cast<size_t>(bv["byteStride"].n());
        return bin + off;
    };
    // an accessor as floats (COMPS each) or as indices
    auto floats = [&](int a, int comps, std::vector<float>& outv) -> bool {
        const Json& ac = j["accessors"][static_cast<int>(a)];
        size_t len = 0, stride = 0;
        const uint8_t* d = view(ac["bufferView"].i(), &len, &stride);
        const size_t count = static_cast<size_t>(ac["count"].n()), off = static_cast<size_t>(ac["byteOffset"].n());
        const int ct = ac["componentType"].i();
        const size_t cs = ct == 5126 ? 4 : ct == 5123 || ct == 5122 ? 2 : ct == 5121 || ct == 5120 ? 1 : 0;
        if (!d || !cs || count > 10000000) return false;
        if (!stride) stride = cs * comps;
        if (count && (off + (count - 1) * stride + cs * comps > len)) return false;
        const bool normalized = ac["normalized"].kind == Json::Bool && ac["normalized"].num != 0;
        outv.resize(count * comps);
        for (size_t i = 0; i < count; i++)
            for (int c = 0; c < comps; c++) {
                const uint8_t* q = d + off + i * stride + c * cs;
                float v;
                if (ct == 5126) memcpy(&v, q, 4);
                else if (ct == 5123) { uint16_t s; memcpy(&s, q, 2); v = normalized ? s / 65535.f : s; }
                else if (ct == 5122) { int16_t s; memcpy(&s, q, 2); v = normalized ? std::max(s / 32767.f, -1.f) : s; }
                else if (ct == 5121) v = normalized ? *q / 255.f : *q;
                else v = normalized ? std::max(static_cast<int8_t>(*q) / 127.f, -1.f) : static_cast<int8_t>(*q);
                outv[i * comps + c] = v;
            }
        return true;
    };
    auto indices = [&](int a, std::vector<uint32_t>& outv) -> bool {
        const Json& ac = j["accessors"][static_cast<int>(a)];
        size_t len = 0;
        const uint8_t* d = view(ac["bufferView"].i(), &len, nullptr);
        const size_t count = static_cast<size_t>(ac["count"].n()), off = static_cast<size_t>(ac["byteOffset"].n());
        const int ct = ac["componentType"].i();
        const size_t cs = ct == 5125 ? 4 : ct == 5123 ? 2 : ct == 5121 ? 1 : 0;
        if (!d || !cs || count > 30000000 || off + count * cs > len) return false;
        outv.resize(count);
        for (size_t i = 0; i < count; i++) {
            uint32_t v = 0;
            memcpy(&v, d + off + i * cs, cs);
            outv[i] = v;
        }
        return true;
    };
    // textures: decoded once each, by image
    std::map<int, int> imageAt;
    auto texture = [&](int t) -> int {
        const int img = j["textures"][static_cast<int>(t)]["source"].i();
        if (img < 0 || !decode) return -1;
        if (auto it = imageAt.find(img); it != imageAt.end()) return it->second;
        size_t len = 0;
        const uint8_t* d = view(j["images"][static_cast<int>(img)]["bufferView"].i(), &len, nullptr);
        Image im;
        int at2 = -1;
        if (d && decode(d, len, &im) && im.w > 0 && im.h > 0 && im.bgra.size() == static_cast<size_t>(im.w) * im.h)
            at2 = static_cast<int>(out->textures.size()), out->textures.push_back(std::move(im));
        return imageAt[img] = at2;
    };
    // the nodes' world matrices, from the scene's roots down; a mesh drawn by no node is drawn as it is
    std::vector<int> meshDrawn(j["meshes"].arr.size(), 0);
    std::function<void(int, const float*, int)> walk = [&](int node, const float* parent, int depthLeft) {
        const Json& nd = j["nodes"][static_cast<int>(node)];
        if (nd.kind != Json::Obj || depthLeft <= 0) return;
        float l[16], w[16];
        detail::local(nd, l);
        detail::mul(parent, l, w);
        const int m = nd["mesh"].i();
        if (m >= 0 && static_cast<size_t>(m) < meshDrawn.size()) {
            meshDrawn[m]++;
            // a skinned mesh is in its rest pose already, in model space
            const float* use = nd["skin"].kind == Json::Num ? parent : w;
            static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            if (nd["skin"].kind == Json::Num) use = id;
            for (auto& prim : j["meshes"][static_cast<int>(m)]["primitives"].arr) {
                if (prim["mode"].i(4) != 4) continue;  // triangles only
                Mesh me;
                std::vector<float> p, nn, uv;
                if (!floats(prim["attributes"]["POSITION"].i(), 3, p) || p.empty()) continue;
                if (prim["attributes"]["NORMAL"].kind == Json::Num) floats(prim["attributes"]["NORMAL"].i(), 3, nn);
                if (prim["attributes"]["TEXCOORD_0"].kind == Json::Num) floats(prim["attributes"]["TEXCOORD_0"].i(), 2, uv);
                const size_t vc = p.size() / 3;
                for (size_t i = 0; i < vc; i++) {
                    const float x = p[i * 3], y = p[i * 3 + 1], z = p[i * 3 + 2];
                    me.pos.push_back({use[0] * x + use[4] * y + use[8] * z + use[12], use[1] * x + use[5] * y + use[9] * z + use[13],
                                      use[2] * x + use[6] * y + use[10] * z + use[14]});
                    if (nn.size() == p.size()) {
                        const float a = nn[i * 3], bb = nn[i * 3 + 1], c = nn[i * 3 + 2];
                        me.nrm.push_back(norm({use[0] * a + use[4] * bb + use[8] * c, use[1] * a + use[5] * bb + use[9] * c, use[2] * a + use[6] * bb + use[10] * c}));
                    }
                }
                if (uv.size() == vc * 2) me.uv = std::move(uv);
                if (prim["indices"].kind == Json::Num) {
                    if (!indices(prim["indices"].i(), me.idx)) continue;
                } else
                    for (uint32_t i = 0; i < vc; i++) me.idx.push_back(i);
                me.idx.resize(me.idx.size() / 3 * 3);
                if (std::any_of(me.idx.begin(), me.idx.end(), [&](uint32_t v) { return v >= vc; })) continue;
                const Json& mat = j["materials"][static_cast<int>(prim["material"].i())];
                const Json& pbr = mat["pbrMetallicRoughness"];
                for (int c = 0; c < 4; c++) me.colour[c] = static_cast<float>(pbr["baseColorFactor"][c].n(c < 3 ? 1 : 1));
                if (pbr["baseColorFactor"].kind != Json::Arr) me.colour[0] = me.colour[1] = me.colour[2] = 0.8f, me.colour[3] = 1;
                if (pbr["baseColorTexture"].kind == Json::Obj && !me.uv.empty()) me.texture = texture(pbr["baseColorTexture"]["index"].i());
                me.blend = mat["alphaMode"].kind == Json::Str && mat["alphaMode"].str == "BLEND";
                out->meshes.push_back(std::move(me));
            }
        }
        for (auto& c : nd["children"].arr) walk(c.i(), w, depthLeft - 1);
    };
    static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const Json& scenes = j["scenes"];
    const int sc = j["scene"].i(0);
    if (scenes[static_cast<int>(sc)].kind == Json::Obj)
        for (auto& r : scenes[static_cast<int>(sc)]["nodes"].arr) walk(r.i(), id, 64);
    else
        for (size_t i = 0; i < j["nodes"].arr.size(); i++) walk(static_cast<int>(i), id, 1);
    if (out->meshes.empty()) return *why = "no triangles in it", false;
    return true;
}

// Draws MODEL into a SIZE x SIZE picture (3 x 3 samples a pixel). The model's longest side is upright when it is
// taller than wide (a ped), else it lies (a weapon, a car); seen from 35 degrees to the side and 20 above.
inline Image render(const Model& model, int size) {
    size = std::clamp(size, 16, 1024);
    const int ss = 3, W = size * ss;
    // the camera: glTF is Y up; the model turned 35 degrees about Y, then 20 about X
    const float yaw = 35.f * 3.14159265f / 180.f, pitch = 20.f * 3.14159265f / 180.f;
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    auto view = [&](V3 p) -> V3 {
        const float x = cy * p.x + sy * p.z, z = -sy * p.x + cy * p.z;
        return {x, cp * p.y - sp * z, sp * p.y + cp * z};  // z toward the viewer
    };
    V3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    for (auto& m : model.meshes)
        for (auto& p : m.pos) {
            const V3 v = view(p);
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
            hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
        }
    const float span = std::max({hi.x - lo.x, hi.y - lo.y, 1e-6f});
    const float scale = W * 0.9f / span, ox = W * 0.5f - (lo.x + hi.x) * 0.5f * scale, oy = W * 0.5f + (lo.y + hi.y) * 0.5f * scale;
    std::vector<float> depth(static_cast<size_t>(W) * W, -1e30f);
    std::vector<float> col(static_cast<size_t>(W) * W * 4, 0.f);
    const V3 light = norm({-0.4f, 0.7f, 0.6f});  // in view space: upper left, from the viewer's side
    for (int pass = 0; pass < 2; pass++)  // opaque first, then blended
        for (auto& m : model.meshes) {
            if (m.blend != (pass == 1)) continue;
            const Image* tex = m.texture >= 0 ? &model.textures[m.texture] : nullptr;
            std::vector<V3> sv(m.pos.size()), nv(m.nrm.size());
            for (size_t i = 0; i < m.pos.size(); i++) {
                const V3 v = view(m.pos[i]);
                sv[i] = {ox + v.x * scale, oy - v.y * scale, v.z};
            }
            for (size_t i = 0; i < m.nrm.size(); i++) nv[i] = view(m.nrm[i]);
            for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
                const uint32_t a = m.idx[t], b = m.idx[t + 1], c = m.idx[t + 2];
                const V3 A = sv[a], B = sv[b], C = sv[c];
                const float area = (B.x - A.x) * (C.y - A.y) - (B.y - A.y) * (C.x - A.x);
                if (std::fabs(area) < 1e-9f) continue;
                // the face's normal, for meshes without normals and to light both sides alike
                V3 fn = norm(cross(sub(view(m.pos[b]), view(m.pos[a])), sub(view(m.pos[c]), view(m.pos[a]))));
                const int x0 = std::max(0, static_cast<int>(std::floor(std::min({A.x, B.x, C.x})))),
                          x1 = std::min(W - 1, static_cast<int>(std::ceil(std::max({A.x, B.x, C.x})))),
                          y0 = std::max(0, static_cast<int>(std::floor(std::min({A.y, B.y, C.y})))),
                          y1 = std::min(W - 1, static_cast<int>(std::ceil(std::max({A.y, B.y, C.y}))));
                for (int y = y0; y <= y1; y++)
                    for (int x = x0; x <= x1; x++) {
                        const float px = x + 0.5f, py = y + 0.5f;
                        float w0 = (B.x - px) * (C.y - py) - (B.y - py) * (C.x - px), w1 = (C.x - px) * (A.y - py) - (C.y - py) * (A.x - px),
                              w2 = (A.x - px) * (B.y - py) - (A.y - py) * (B.x - px);
                        if (area < 0) w0 = -w0, w1 = -w1, w2 = -w2;
                        if (w0 < 0 || w1 < 0 || w2 < 0) continue;  // both windings drawn: vicerpf's materials are double-sided
                        const float s = std::fabs(area);
                        w0 /= s, w1 /= s, w2 /= s;
                        const float z = w0 * A.z + w1 * B.z + w2 * C.z;
                        float& dz = depth[static_cast<int>(y) * W + x];
                        if (z <= dz) continue;
                        float r = m.colour[0], g = m.colour[1], bl = m.colour[2], al = m.colour[3];
                        if (tex) {
                            float u = w0 * m.uv[a * 2] + w1 * m.uv[b * 2] + w2 * m.uv[c * 2], v = w0 * m.uv[a * 2 + 1] + w1 * m.uv[b * 2 + 1] + w2 * m.uv[c * 2 + 1];
                            u -= std::floor(u), v -= std::floor(v);
                            const int tx = std::min(tex->w - 1, static_cast<int>(u * tex->w)), ty = std::min(tex->h - 1, static_cast<int>(v * tex->h));
                            const uint32_t px2 = tex->bgra[static_cast<int>(ty) * tex->w + tx];
                            r *= ((px2 >> 16) & 255) / 255.f, g *= ((px2 >> 8) & 255) / 255.f, bl *= (px2 & 255) / 255.f, al *= (px2 >> 24) / 255.f;
                        }
                        if (al < 0.05f) continue;  // cut-out parts (straps, grilles) leave the background
                        V3 nn = fn;
                        if (!nv.empty()) nn = norm({w0 * nv[a].x + w1 * nv[b].x + w2 * nv[c].x, w0 * nv[a].y + w1 * nv[b].y + w2 * nv[c].y,
                                                    w0 * nv[a].z + w1 * nv[b].z + w2 * nv[c].z});
                        if (nn.z < 0) nn = {-nn.x, -nn.y, -nn.z};  // the side facing the viewer
                        const float lit = 0.35f + 0.65f * std::max(0.f, dot(nn, light));
                        float* o = &col[(static_cast<size_t>(y) * W + x) * 4];
                        if (m.blend) {
                            for (int k = 0; k < 3; k++) o[k] = o[k] * (1 - al) + (k == 0 ? r : k == 1 ? g : bl) * lit * al;
                            o[3] = std::max(o[3], al);
                        } else {
                            dz = z;
                            o[0] = r * lit, o[1] = g * lit, o[2] = bl * lit, o[3] = 1;
                        }
                    }
            }
        }
    Image im;
    im.w = im.h = size;
    im.bgra.resize(static_cast<size_t>(size) * size);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            float s[4] = {0, 0, 0, 0};
            for (int j = 0; j < ss; j++)
                for (int i = 0; i < ss; i++) {
                    const float* o = &col[((static_cast<size_t>(y) * ss + j) * W + x * ss + i) * 4];
                    for (int k = 0; k < 3; k++) s[k] += o[k] * o[3];
                    s[3] += o[3];
                }
            const float a = s[3] / (ss * ss);
            auto ch = [&](float v) { return static_cast<uint32_t>(std::clamp(s[3] > 0 ? v / s[3] : 0.f, 0.f, 1.f) * 255.f + 0.5f); };
            im.bgra[static_cast<int>(y) * size + x] = (static_cast<uint32_t>(a * 255.f + 0.5f) << 24) | (ch(s[0]) << 16) | (ch(s[1]) << 8) | ch(s[2]);
        }
    return im;
}

}  // namespace glbthumb
