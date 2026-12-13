#include <string>
#include <cstring>
#include <cstdint>
#include <cassert>
#include <set>
#include "vehicle_catalog.inc"
int main() {
    std::set<uint64_t> unique;
    for (auto &c : catalog)
        assert(c.key && unique.insert(c.key).second);
    assert(unique.size() == 327);
    assert(roadModel(modelKey("tempesta")) && !roadModel(modelKey("cargobob")));
    assert(modelKey("coquette4") == 0x96F79E5E3405B7E9ull);
    assert(modelKey("tempesta") == 0xC5DFEB180225A12Aull);
    assert(modelKey("stockade") == 0xBD6121AD56729DC4ull);
    assert(modelKey("apc") == 0x3E44C05A19E2EBBDull);
    assert(modelKey("bison1800") == 0x090032E09079F6FEull);
    assert(modelKey("blast") == 0xFDA9BEA1D416F987ull);
    assert(modelKey("brigade") == 0x813B4B530E463889ull);
    assert(modelKey("buffalo6") == 0x006FB8715D528CAEull);
    assert(modelKey("buffalo") == 0x4A107770FE63D53Aull);
    assert(modelKey("buzzard") == 0x964E35F77D2E6F77ull);
    assert(modelKey("gauntlet4") == 0x1E4C5B339626C217ull);
    assert(modelKey("granger") == 0x1226EFAFEE3CCE80ull);
    assert(modelKey("landstalker2") == 0x0969E976D376E60Bull);
    assert(modelKey("lowline") == 0xE72C86983FEF4C16ull);
    assert(modelKey("lurepredator") == 0x4788466D317AC90Cull);
    assert(modelKey("montagne") == 0xAB8A9425D879B1C4ull);
    assert(modelKey("riot") == 0x0BB9FDEFC4BDE3DBull);
    assert(modelKey("stanierg2") == 0xBF0A70C52349C98Full);
    assert(modelKey("granger3600lx") == 0xEAA63C6E490A96D5ull);
    assert(modelKey("patriot3") == 0x4F973E5E23201EB3ull);
    assert(modelKey("minivan") == 0xAFB9906D03F76A66ull);
}
