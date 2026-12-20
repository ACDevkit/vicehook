// src/glbthumb.h on its own: a .glb made here (a red box, 2 x 1 x 0.5, two primitives, one through a node that moves
// it) is read and drawn, and the picture checked. With a .glb given (one vicerpf wrote from the game files), it is drawn
// too and written beside it as <name>.thumb.bmp to look at.
// build/Release/thumbtest.exe [model.glb]
#include "../src/glbthumb.h"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace {
int g_fail;
void check(const char* what, bool ok) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_fail++;
}

// A box of W x H x D as 12 triangles, positions and indices in one BIN chunk.
std::vector<uint8_t> boxGlb(float w, float h, float d, bool moved) {
    const float x = w / 2, y = h / 2, z = d / 2;
    const float p[8][3] = {{-x, -y, -z}, {x, -y, -z}, {x, y, -z}, {-x, y, -z}, {-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}};
    const uint16_t idx[36] = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1, 3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    std::vector<uint8_t> bin(sizeof(p) + sizeof(idx));
    memcpy(bin.data(), p, sizeof(p));
    memcpy(bin.data() + sizeof(p), idx, sizeof(idx));
    char json[2048];
    snprintf(json, sizeof(json),
             "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
             "\"nodes\":[{\"mesh\":0%s}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],"
             "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,1]}}],"
             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\"},"
             "{\"bufferView\":1,\"componentType\":5123,\"count\":36,\"type\":\"SCALAR\"}],"
             "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
             "\"buffers\":[{\"byteLength\":%zu}]}",
             moved ? ",\"translation\":[100,0,0]" : "", sizeof(p), sizeof(p), sizeof(idx), bin.size());
    std::string js = json;
    while (js.size() % 4) js += ' ';
    while (bin.size() % 4) bin.push_back(0);
    std::vector<uint8_t> out;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; i++) out.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    u32(0x46546C67), u32(2), u32(static_cast<uint32_t>(12 + 8 + js.size() + 8 + bin.size()));
    u32(static_cast<uint32_t>(js.size())), u32(0x4E4F534A), out.insert(out.end(), js.begin(), js.end());
    u32(static_cast<uint32_t>(bin.size())), u32(0x004E4942), out.insert(out.end(), bin.begin(), bin.end());
    return out;
}

void writeBmp(const std::string& path, const glbthumb::Image& im) {
    std::ofstream f(path, std::ios::binary);
    const uint32_t row = im.w * 4, size = 54 + row * im.h;
    uint8_t h[54] = {'B', 'M'};
    memcpy(h + 2, &size, 4), h[10] = 54, h[14] = 40;
    memcpy(h + 18, &im.w, 4);
    const int32_t neg = -im.h;
    memcpy(h + 22, &neg, 4), h[26] = 1, h[28] = 32;
    f.write(reinterpret_cast<char*>(h), 54);
    for (uint32_t px : im.bgra) {  // on white, so the clear background shows
        const float a = (px >> 24) / 255.f;
        uint8_t c[4];
        for (int k = 0; k < 3; k++) c[k] = static_cast<uint8_t>(((px >> (8 * k)) & 255) * a + 255 * (1 - a));
        c[3] = 255;
        f.write(reinterpret_cast<char*>(c), 4);
    }
}
}  // namespace

int main(int argc, char** argv) {
    std::string why;
    {
        const auto g = boxGlb(2, 1, 0.5f, false);
        glbthumb::Model m;
        const bool ok = glbthumb::load(g.data(), g.size(), nullptr, &m, &why);
        check("a box's .glb reads: one mesh, 8 points, 36 indices", ok && m.meshes.size() == 1 && m.meshes[0].pos.size() == 8 && m.meshes[0].idx.size() == 36);
        const glbthumb::Image im = glbthumb::render(m, 64);
        int opaque = 0, red = 0;
        for (uint32_t px : im.bgra) {
            if ((px >> 24) > 200) opaque++;
            if ((px >> 24) > 200 && ((px >> 16) & 255) > 60 && ((px >> 8) & 255) < 20 && (px & 255) < 20) red++;
        }
        const uint32_t centre = im.bgra[32 * 64 + 32], corner = im.bgra[0];
        printf("  box: %d of 4096 pixels drawn, %d red; centre %08X, corner %08X\n", opaque, red, centre, corner);
        check("the box fills the middle of the picture, red and lit, and the corners stay clear",
              im.w == 64 && opaque > 600 && opaque < 3600 && red == opaque && (centre >> 24) == 255 && (corner >> 24) == 0);
        // fitted to the picture: 90% of it across, centred
        int minx = 64, maxx = -1;
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++)
                if ((im.bgra[y * 64 + x] >> 24) > 128) minx = std::min(minx, x), maxx = std::max(maxx, x);
        check("the box is fitted across the picture and centred", maxx - minx >= 52 && maxx - minx <= 60 && std::abs((minx + maxx) / 2 - 32) <= 2);
        const auto moved = boxGlb(2, 1, 0.5f, true);
        glbthumb::Model m2;
        glbthumb::load(moved.data(), moved.size(), nullptr, &m2, &why);
        check("a node's translation moves the mesh", !m2.meshes.empty() && std::fabs(m2.meshes[0].pos[0].x - 99.f) < 1e-4f);
        const glbthumb::Image im2 = glbthumb::render(m2, 64);
        check("and the picture is fitted to it all the same", im2.bgra == im.bgra);
    }
    {
        auto g = boxGlb(1, 1, 1, false);
        glbthumb::Model m;
        check("not a .glb: refused", !glbthumb::load(g.data(), 10, nullptr, &m, &why));
        g[20] = 'x';  // the JSON broken
        glbthumb::Model m1;
        check("a broken JSON chunk: refused", !glbthumb::load(g.data(), g.size(), nullptr, &m1, &why));
        auto h = boxGlb(1, 1, 1, false);
        // the BIN chunk cut short: the accessors point past it, so nothing is read and nothing drawn
        const auto cut = std::vector<uint8_t>(h.begin(), h.end() - 40);
        glbthumb::Model m2;
        check("an accessor past the end of the data: refused, no read out of bounds", !glbthumb::load(cut.data(), cut.size(), nullptr, &m2, &why));
    }
    if (argc > 1) {
        std::ifstream f(argv[1], std::ios::binary);
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        glbthumb::Model m;
        const bool ok = glbthumb::load(b.data(), b.size(), nullptr, &m, &why);
        size_t tris = 0;
        for (auto& me : m.meshes) tris += me.idx.size() / 3;
        printf("  %s: %s, %zu meshes, %zu triangles\n", argv[1], ok ? "read" : why.c_str(), m.meshes.size(), tris);
        check("the given .glb reads", ok);
        if (ok) writeBmp(std::string(argv[1]) + ".thumb.bmp", glbthumb::render(m, 256));
    }
    printf(g_fail ? "FAIL (%d)\n" : "PASS\n", g_fail);
    return g_fail ? 1 : 0;
}
