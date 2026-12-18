// ViceMenu's Animations page: the game's scenarios by category (menu/scenariolist.h). Included by menu.cpp before
// build(), and built as part of it: it uses the menu's state and helpers above that point.

// Who plays what the page starts: you (0), or the nearest person (1: the one you aim at, else the nearest within 30 m)
int g_animWho = 0;
Ped g_animPed;  // the last one given an animation, for Stop
Ped animTarget() {
    if (g_animWho == 0) {
        if (myVehicle().valid()) return notify("Get out of the vehicle first"), Ped{};
        return me();
    }
    const Ped p = nearestPed();
    if (!p.valid()) notify("No one near you");
    return p;
}

// A scenario where the ped stands, facing the way it faces. Stop ends it.
bool playScenario(uint32_t hash) {
    const Ped p = animTarget();
    if (!p.valid()) return false;
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    TASK::TASK_START_SCENARIO_IN_PLACE_HASH(p, hash, -1, TRUE, 0, ENTITY::GET_ENTITY_HEADING(p), FALSE);
    g_animPed = p;
    return true;
}
void stopScenario() {
    TASK::CLEAR_PED_TASKS(me(), TRUE, FALSE);
    if (g_animPed.valid() && !sameEntity(g_animPed, me()) && ENTITY::DOES_ENTITY_EXIST(g_animPed)) TASK::CLEAR_PED_TASKS(g_animPed, TRUE, FALSE);
}

// One clip of DICT on PED with PLAY_ENTITY_SCRIPTED_ANIM, as the game's scripts call it: the ped and a settings block
// a script helper fills (dictionary +0, clip +4, 1.0 at +12 and +16, blend in +24 and out +28, duration +32, -1.0 at
// +72, and the helper's other values), after the struct's 8-byte header (the native reads from the pointer + 8).
// LOOP plays it again and again. False when the dictionary didn't load within 3 s.
bool playClip(Ped ped, const char* dict, const char* clip, bool loop) {
    const int d = static_cast<int>(vm::joaat(dict)), c = static_cast<int>(vm::joaat(clip));
    STREAMING::REQUEST_ANIM_DICT(d);
    for (int k = 0; k < 30 && !STREAMING::HAS_ANIM_DICT_LOADED(d); k++) WAIT(100);
    if (!STREAMING::HAS_ANIM_DICT_LOADED(d)) return false;
    alignas(16) uint8_t b[0x100] = {};
    auto put = [&](int at, const void* v, size_t n) { memcpy(b + 8 + at, v, n); };
    const uint32_t ids[] = {static_cast<uint32_t>(d), static_cast<uint32_t>(c)};
    const float one = 1.f, blend = 0.125f, minusOne = -1.f;
    const int32_t forever = -1;
    const uint64_t flags[] = {loop ? 1u : 0u, 1, 0x8000};
    put(0, ids, 8), put(12, &one, 4), put(16, &one, 4), put(24, &blend, 4), put(28, &blend, 4), put(32, &forever, 4);
    put(48, flags, 24), put(72, &minusOne, 4);
    TASK::CLEAR_PED_TASKS(ped, TRUE, FALSE);
    TASK::PLAY_ENTITY_SCRIPTED_ANIM(ped, reinterpret_cast<Any>(b));
    return true;
}

// Animations > Clips: a group's dictionaries, and one shared page that holds the clips of the dictionary picked
int g_clipsPage = -1;
std::pair<const char*, const char*> g_clipPlaying;  // the dictionary and clip Stop ends
// A clip row: CLIP of DICT on whoever "Who plays it" names. False, with a note, when no one or the game said no.
bool playPicked(const char* dict, const std::string& clip) {
    const Ped who = animTarget();
    if (!who.valid()) return false;
    if (!playClip(who, dict, clip.c_str(), true)) return notify("The game didn't load that animation"), false;
    static std::string keep;
    keep = clip;
    g_clipPlaying = {dict, keep.c_str()};
    g_animPed = who;
    return true;
}
void showClips(const ClipDict* cd) {
    Page& p = g_pages[g_clipsPage];
    p.title = cd->dict;
    p.items.clear();
    std::string all = cd->clips;
    for (size_t at = 0; at <= all.size();) {
        const size_t bar = std::min(all.find('|', at), all.size());
        auto name = std::make_shared<std::string>(all.substr(at, bar - at));
        p.items.push_back(named(action(*name, [cd, name] { playPicked(cd->dict, *name); }), ""));
        at = bar + 1;
    }
    g_stack.push_back(g_clipsPage);
    g_cursor[g_clipsPage] = 0;
}
void stopClip() {
    if (!g_clipPlaying.first) return;
    const Ped who = g_animPed.valid() && ENTITY::DOES_ENTITY_EXIST(g_animPed) ? g_animPed : me();
    TASK::STOP_ANIM_TASK(who, static_cast<int>(vm::joaat(g_clipPlaying.first)), static_cast<int>(vm::joaat(g_clipPlaying.second)), 1.f);
    g_clipPlaying = {};
}

// No hotkey ids and no favourites for the 1,212 rows: the names are the game's, not ours to keep.
int animationsPage() {
    Page top{tr("Animations"), {
        choice("Who plays it", &g_animWho, {tr("You"), tr("The nearest person")}),
        action("Stop the animation", [] { stopClip(), stopScenario(); }),
        info("The animal ones play when you are that animal (Change model)"),
    }};
    for (const ScenarioGroup& g : kScenarioGroups) {
        Page group{tr(g.title), {}};
        for (int i = 0; i < g.count; i++) {
            const Scenario* s = &g.items[i];
            group.items.push_back(named(action(s->name, [s] { playScenario(s->hash); }), ""));
        }
        top.items.push_back(link(g.title, addPage(std::move(group))));
    }
    // Clips: the game's animations one by one (menu/cliplist.h), by group, then dictionary
    g_clipsPage = addPage(Page{"", {}});
    Page clips{tr("Clips"), {}};
    for (const ClipGroup& g : kClipGroups) {
        Page group{tr(g.title), {}};
        for (int i = 0; i < g.count; i++) {
            const ClipDict* cd = &g.dicts[i];
            group.items.push_back(named(action(cd->dict, [cd] { showClips(cd); }), ""));
        }
        clips.items.push_back(link(g.title, addPage(std::move(group))));
    }
    top.items.push_back(link("Clips", addPage(std::move(clips))));
    return addPage(std::move(top));
}
