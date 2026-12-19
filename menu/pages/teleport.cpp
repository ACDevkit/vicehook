// ViceMenu's Teleport page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

void buildInteriors();  // below
// Places: the map's own regions and activity spots (menu/placelist.h), by kind, and the larger kinds' places by the region they lie in.
const char* const kPlaceKindTitles[] = {"State", "Counties", "Districts", "Cities and towns", "Neighbourhoods",
                                        "Smaller areas", "Water", "Stunt jumps", "Base jumps", "Bridges to fly under",
                                        "Knife flights", "Drone races", "Photo spots", "Discoverables", "Puzzles",
                                        "Secrets", "Activities and strangers", "Points of interest", "Shops",
                                        "Gas stations", "Properties", "Sports"};
static_assert(std::size(kPlaceKindTitles) == std::size(kPlaceKinds), "a title for each kind in menu/placelist.h");
Item placeItem(const MapPlace& p) {
    Item it = named(action(p.name, [&p] { teleportToward(vec(p.x, p.y, 0.f), p.name, 20000); }), "");  // far ground streams in slowly
    it.label = p.name;  // the game's own name, not a menu text
    return it;
}
int placesPage() {
    Page top{tr("Places (the map's regions)"), {
        action("Back to where I was", [] {
            if (g_undo.empty()) return notify("No teleport to undo");
            Vector3 v = g_undo.back();
            g_undo.pop_back();
            teleport(mover(), v);  // not remembered itself: only teleportToward is
        }),
        action("Go to coordinates (type x y z)", [] { startNaming(NAME_COORDS, ""); }),
        link("Nearest places", PLACES_NEAR_P),
        action("Interiors (the game's own)", [] { buildInteriors(); g_stack.push_back(INTERIORS_P); }),
    }};
    const auto titles = names(kPlaceKindTitles, std::size(kPlaceKindTitles));
    for (int k = 0; k < static_cast<int>(std::size(kPlaceKindTitles)); k++) {
        Page kind{titles[k], {}};
        std::vector<std::string> regions;  // in the order of first use
        for (const MapPlace& p : kPlaces)
            if (p.kind == k && std::find(regions.begin(), regions.end(), p.in ? p.in : "") == regions.end())
                regions.push_back(p.in ? p.in : "");
        int count = 0;
        for (const MapPlace& p : kPlaces) count += p.kind == k;
        if (count <= 40) {
            for (const MapPlace& p : kPlaces)
                if (p.kind == k) kind.items.push_back(placeItem(p));
        } else {
            std::sort(regions.begin(), regions.end());
            for (const std::string& r : regions) {
                Page sub{r.empty() ? "Leonida" : r, {}};
                for (const MapPlace& p : kPlaces)
                    if (p.kind == k && r == (p.in ? p.in : "")) sub.items.push_back(placeItem(p));
                Item l = link(r.empty() ? "Leonida" : r, addPage(std::move(sub)));
                l.label = r.empty() ? "Leonida" : r;
                l.id.clear();
                kind.items.push_back(std::move(l));
            }
        }
        if (!kind.items.empty()) top.items.push_back(link(kPlaceKindTitles[k], addPage(std::move(kind))));
    }
    return addPage(std::move(top));
}

// Interiors: the game's own, read from its interior pool at run time, the way the game's own lookup
// (GET_INTERIOR_LOCATION_AND_NAMEHASH) reads it: header +0 entries, +8 entry size, +0x0C count, +0x28 a word per
// entry, +0x30 a mask; an entry is in use when every mask bit is set in its word, and its id is
// (index << 8) | (word >> 24 & 0x7F). Position at entry +0x20, name64 at +0x110 (menu/interiornames.h names them).
// The native itself is not called here: with an id the pool no longer holds it faults inside the game's native lock
// and hangs the game (seen twice 2026-12-16). Every read goes through memRead; with no pattern there is no list.
struct FoundInterior { int id; Vector3 at; uint64_t key; };
std::vector<FoundInterior> g_interiors;
const char* interiorName(uint64_t key) {
    auto it = std::lower_bound(std::begin(kInteriorNames), std::end(kInteriorNames), key,
                               [](const InteriorName& n, uint64_t k) { return n.key < k; });
    return it != std::end(kInteriorNames) && it->key == key ? it->name : nullptr;
}
void scanInteriors() {
    g_interiors.clear();
    auto find = hookProc<void*(const char*, int*)>("patternFind");
    auto read = hookProc<BOOL(const void*, void*, size_t)>("memRead");
    int n = 0;
    auto* code = find ? static_cast<uint8_t*>(find("C1 E8 08 4C 8B 0D ? ? ? ? 4D 8B 51 28 45 8B 14 82", &n)) : nullptr;
    struct { const uint8_t* entries; uint32_t entrySize, count; } head{};
    const uint8_t* pool = nullptr;
    const uint32_t* words = nullptr;
    uint32_t mask = 0;
    int32_t rel = 0;
    if (code && n == 1 && read) memcpy(&rel, code + 6, 4);
    if (!code || n != 1 || !read || !read(code + 10 + rel, &pool, sizeof(pool)) || !pool ||
        !read(pool, &head, sizeof(head)) || !read(pool + 0x28, &words, sizeof(words)) ||
        !read(pool + 0x30, &mask, sizeof(mask)) || !head.entries || !words || head.entrySize < 0x118 ||
        head.count > 65536) {
        logLine("ViceMenu: the interior pool was not found on this game build: no interiors to list");
        return;
    }
    for (uint32_t i = 0; i < head.count; i++) {
        uint32_t word = 0;
        float at[3];
        uint64_t key = 0;
        const uint8_t* e = head.entries + static_cast<size_t>(i) * head.entrySize;
        if (!read(words + i, &word, sizeof(word)) || (~word & mask) || !read(e + 0x20, at, sizeof(at)) ||
            !read(e + 0x110, &key, sizeof(key)) || !key)
            continue;
        // One entry with no name sits at 1300 1600 300, on whole hundreds, and never loads (M29 runs and a probe of all
        // 2,590, 2026-12-17: the only one of the 1,535 unnamed ones on whole hundreds): a placeholder, not a place
        if (!interiorName(key) && std::fmod(std::fabs(at[0]), 100.f) == 0.f && std::fmod(std::fabs(at[1]), 100.f) == 0.f) continue;
        g_interiors.push_back({static_cast<int>(i << 8 | (word >> 24 & 0x7F)), vec(at[0], at[1], at[2]), key});
    }
}
// Into an interior: held in memory until it is ready, then at its position, 1 m up, held still until the collision
// around it has loaded. An interior 93 m up (0x0493F7588B5ED292 at -457 -876, an M29 run, 2026-12-17) let the player
// fall to death before its floor came. A player who still falls goes back where they were.
bool goIntoInterior(const FoundInterior& in) {
    rememberSpot();
    const Vector3 from = g_undo.back(), at = vec(in.at.x, in.at.y, in.at.z + 1.f);
    INTERIOR::PIN_INTERIOR_IN_MEMORY(in.id);
    teleport(mover(), at);
    ENTITY::FREEZE_ENTITY_POSITION(mover(), TRUE);
    // a far interior can take more than 5 s to stream in (int_con_1_gfa in an M29 run, 2026-12-17)
    for (ULONGLONG end = GetTickCount64() + 15000; !INTERIOR::IS_INTERIOR_READY(in.id) && GetTickCount64() < end;) WAIT(0);
    teleport(mover(), at);
    for (ULONGLONG end = GetTickCount64() + 10000; !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(mover()) && GetTickCount64() < end; WAIT(0))
        STREAMING::REQUEST_COLLISION_AT_COORD(at);
    INTERIOR::UNPIN_INTERIOR(in.id);
    ENTITY::FREEZE_ENTITY_POSITION(mover(), FALSE);
    // Only a real drop counts: the player starts 1 m up, and that short drop alone read as falling (interior 528641
    // sent back from its floor in two M29 boots, 2026-12-18). With no floor, 1.5 s of falling is about 11 m.
    float z = at.z;
    for (ULONGLONG end = GetTickCount64() + 1500; z >= at.z - 4.f && GetTickCount64() < end; WAIT(0))
        z = ENTITY::GET_ENTITY_COORDS(mover(), FALSE).z;
    if (z < at.z - 4.f) {
        char l[180];
        snprintf(l, sizeof(l), "ViceMenu: no floor under interior %d at %.0f %.0f %.0f (fell to z %.0f): back where the player was", in.id, at.x, at.y, at.z, z);
        logLine(l);
        teleport(mover(), from);
        return false;
    }
    return INTERIOR::IS_INTERIOR_READY(in.id) != FALSE;
}
// The kind of an interior: the three letters before its number (nm04_clt_3_gf: clt, clothes). Kinds with no plain
// meaning known are shown by their letters.
const char* interiorKind(const std::string& n) {
    static const std::pair<const char*, const char*> kinds[] = {
        {"apt", "Apartments"}, {"bar", "Bars"}, {"bnk", "Banks"}, {"clb", "Clubs"}, {"clt", "Clothes shops"},
        {"cnv", "Convenience stores"}, {"ffd", "Fast food"}, {"gas", "Gas stations"}, {"gun", "Gun shops"},
        {"gym", "Gyms"}, {"hng", "Hangars"}, {"hot", "Hotels"}, {"hse", "Houses"}, {"hsp", "Hospitals"},
        {"jwl", "Jewellers"}, {"lqr", "Liquor stores"}, {"mod", "Mod shops"}, {"mot", "Motels"}, {"off", "Offices"},
        {"pol", "Police"}, {"pwn", "Pawn shops"}, {"str", "Stores"}, {"tat", "Tattoo parlours"}, {"whs", "Warehouses"}};
    static std::vector<std::string> codes;
    std::string code;  // the last "_abc_<digit>" in the name
    for (size_t i = 0; i + 5 < n.size(); i++)
        if (n[i] == '_' && n[i + 4] == '_' && isdigit(static_cast<unsigned char>(n[i + 5])) &&
            islower(static_cast<unsigned char>(n[i + 1])) && islower(static_cast<unsigned char>(n[i + 2])) &&
            islower(static_cast<unsigned char>(n[i + 3])))
            code = n.substr(i + 1, 3);
    for (auto& k : kinds)
        if (code == k.first) return k.second;
    if (std::find(codes.begin(), codes.end(), code) == codes.end()) codes.push_back(code);
    return std::find(codes.begin(), codes.end(), code)->c_str();
}
// The name the game shows for the interior at AT ("The Rusty Anchor"): the nearest of menu/interiorlabels.h within
// 30 m across and 10 m up or down, else none.
const char* interiorLabel(Vector3 at) {
    const char* best = nullptr;
    float bestD = 30.f * 30.f;
    for (const InteriorLabel& l : kInteriorLabels) {
        const float dx = l.x - at.x, dy = l.y - at.y, d = dx * dx + dy * dy;
        if (d < bestD && std::fabs(l.z - at.z) < 10.f) bestD = d, best = l.name;
    }
    return best;
}
void buildInteriors() {
    Page& p = g_pages[INTERIORS_P];
    p.title = tr("Interiors");
    if (!p.items.empty()) return;  // walked once: the game's interiors stay the same
    scanInteriors();
    std::map<std::string, Page> byKind;
    for (const FoundInterior& in : g_interiors) {
        const char* n = interiorName(in.key);
        const std::string file = n ? n : vm::hex64(in.key);
        const char* shown = interiorLabel(in.at);
        const std::string name = shown ? std::string(shown) + " (" + file + ")" : file;
        Page& k = byKind[n ? interiorKind(file) : "?"];
        Item it = named(action(name, [in] { goIntoInterior(in); }), "");
        it.label = name;
        k.items.push_back(std::move(it));
    }
    p.items.push_back(info(trf("%d interiors", static_cast<int>(g_interiors.size()))));
    for (auto& [kind, page] : byKind) {
        page.title = kind;
        Item l = link(kind, addPage(std::move(page)));
        l.label = kind;
        l.id.clear();
        p.items.push_back(std::move(l));
    }
}

// The 20 places nearest the player, built each time the menu's pages are (buildDynamic).
void buildNearest() {
    Page& p = g_pages[PLACES_NEAR_P];
    p.title = tr("Nearest places");
    p.items.clear();
    Vector3 at = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    std::vector<std::pair<float, const MapPlace*>> by;
    for (const MapPlace& pl : kPlaces)
        if (pl.kind >= 3) by.push_back({(pl.x - at.x) * (pl.x - at.x) + (pl.y - at.y) * (pl.y - at.y), &pl});
    std::partial_sort(by.begin(), by.begin() + std::min<size_t>(20, by.size()), by.end());
    for (size_t i = 0; i < by.size() && i < 20; i++) {
        Item it = placeItem(*by[i].second);
        it.label = trf("%s (%.0f m)", by[i].second->name, std::sqrt(by[i].first));
        p.items.push_back(std::move(it));
    }
}

// Teleport, and Landmarks.
void buildTeleportPage() {
    g_pages[TELEPORT_P] = {tr("Teleport"), {
        action("To map waypoint", [] { startWaypointTeleport(); }),
        link("Saved positions", PLACES_P),
        link("Landmarks (mission starts)", LANDMARKS_P),
        link("Places (the map's regions)", placesPage()),
        action("Into the nearest vehicle", [] { enterNearestVehicle(); }),
        action("To the other character", [] { goToOtherCharacter(); }),
        action("Forward 5 m", [] { step(5, 0); }),
        action("Up 5 m", [] { step(0, 5); }),
        action("Down 5 m", [] { step(0, -5); }),
        toggle("No-clip (W/S, Space/Ctrl, Shift)", &S.noclip, [](bool on) { if (!on) stopNoclip(); }),
    }};
    g_pages[LANDMARKS_P].title = tr("Landmarks (mission starts)");
    for (const Landmark& l : kLandmarks)  // held above, then lowered onto the ground once it loads, as the waypoint
        g_pages[LANDMARKS_P].items.push_back(action(l.name, [&l] { teleportToward(vec(l.x, l.y, l.z), l.name); }));
}
