// ViceMenu: saved positions, the prop editor and its prop sets, and the name page. Included by menu.cpp at this point
// of it and built as part of it: it uses the state and helpers above that point, and the code after it uses what it
// defines.

// ---------------------------------------------------------------------------
// Saved positions, the prop editor and its sets, performance parts (0.8.0)
// ---------------------------------------------------------------------------
std::wstring besideMe(const wchar_t* file);

void savePlace(const std::string& name, Vector3 at, float heading) {
    g_places.push_back({name, at.x, at.y, at.z, heading});
    notifyf("Saved position: %s", name.c_str());
    g_dirtyPages = true;
}

void savePlaceHere(const std::string& name) {
    Entity e = mover();
    savePlace(name, ENTITY::GET_ENTITY_COORDS(e, FALSE), ENTITY::GET_ENTITY_HEADING(e));
}

void goToPlace(size_t i) {
    if (i >= g_places.size()) return;
    const vm::Place& p = g_places[i];
    Entity e = mover();
    teleport(e, vec(p.x, p.y, p.z));
    ENTITY::SET_ENTITY_HEADING(e, p.heading);
}

// A name typed on the Name page, for a position (saved where the player was when the page opened) or a prop set.
enum { NAME_PLACE, NAME_SET, NAME_LUA, NAME_PROFILE, NAME_COORDS, NAME_SPAWN };
std::vector<vm::Profile> g_profiles;  // Misc > Profiles
std::map<std::string, std::string> fieldValues();  // below, with ViceMenu.ini
int g_nameFor;
std::string g_name;
std::string g_nameTitle;  // NAME_LUA: the title a mod gave (vh.ask_text)
Vector3 g_namePos;
float g_nameHeading;
int g_propShelf;  // Spawn > Props
int g_modelShelf;  // Player > Change model

void startNaming(int what, const std::string& start) {
    g_nameFor = what;
    g_name = start;
    if (what == NAME_PLACE) {
        Entity e = mover();
        g_namePos = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        g_nameHeading = ENTITY::GET_ENTITY_HEADING(e);
    }
    g_dirtyPages = true;
    g_stack.push_back(NAME_P);
    if (g_cursor.size() > NAME_P) g_cursor[NAME_P] = 1;  // on "Save"
}

void pruneProps() {
    for (size_t i = g_props.size(); i-- > 0;)
        if (!ENTITY::DOES_ENTITY_EXIST(g_props[i].e)) {
            g_props.erase(g_props.begin() + static_cast<ptrdiff_t>(i));
            if (g_sel == static_cast<int>(i)) g_sel = -1;
            else if (g_sel > static_cast<int>(i)) g_sel--;
        }
}

LiveProp* selectedProp() {
    if (g_sel >= 0 && g_sel < static_cast<int>(g_props.size()) && ENTITY::DOES_ENTITY_EXIST(g_props[g_sel].e)) return &g_props[g_sel];
    notify("That prop is gone");
    g_dirtyPages = true;
    return nullptr;
}

// World axes: 0 x (east), 1 y (north), 2 z (up). The prop is frozen, so it stays where it is put.
void moveProp(int axis, int dir) {
    LiveProp* p = selectedProp();
    if (!p) return;
    Vector3 c = ENTITY::GET_ENTITY_COORDS(p->e, FALSE);
    float d = kMoveSteps[g_moveStep] * static_cast<float>(dir);
    (axis == 0 ? c.x : axis == 1 ? c.y : c.z) += d;
    ENTITY::FREEZE_ENTITY_POSITION(p->e, TRUE);
    teleport(p->e, c);
}

// Rotation order 2, as flipVehicle uses it: 0 pitch, 1 roll, 2 yaw (heading); radians.
void turnProp(int axis, int dir) {
    LiveProp* p = selectedProp();
    if (!p) return;
    Vector3 r = ENTITY::GET_ENTITY_ROTATION(p->e, 2);
    float d = kTurnSteps[g_turnStep] * kRad * static_cast<float>(dir);
    (axis == 0 ? r.x : axis == 1 ? r.y : r.z) += d;
    ENTITY::FREEZE_ENTITY_POSITION(p->e, TRUE);
    ENTITY::SET_ENTITY_ROTATION(p->e, r, 2, TRUE);
}

// DELETE_ENTITY's one cell is a pointer to the 16-byte entity (its handler passes [cell 0] on), as in GTA V.
void deleteProp(size_t i) {
    if (i >= g_props.size()) return;
    Entity e = g_props[i].e;
    if (ENTITY::DOES_ENTITY_EXIST(e)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    g_props.erase(g_props.begin() + static_cast<ptrdiff_t>(i));
    if (g_sel == static_cast<int>(i)) g_sel = -1;
    else if (g_sel > static_cast<int>(i)) g_sel--;
    g_dirtyPages = true;
}

std::wstring setsDir() { return besideMe(L"ViceMenu props"); }

std::string readFileText(const std::wstring& path, bool* ok) {
    std::string text;
    *ok = false;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0 && text.size() < (1u << 20);) text.append(b, n);
        fclose(f);
        *ok = true;
    }
    return text;
}

// Every prop in the editor, where it is now, to "ViceMenu props\<name>.txt" (replaced if it exists).
bool saveSet(const std::string& name) {
    std::string file = vm::setFileName(name);
    if (file.empty()) { notify("Name the set with letters or digits"); return false; }
    pruneProps();
    if (g_props.empty()) { notify("No props to save: spawn some first"); return false; }
    std::vector<vm::PropRec> recs;
    for (auto& p : g_props) {
        Vector3 c = ENTITY::GET_ENTITY_COORDS(p.e, FALSE), r = ENTITY::GET_ENTITY_ROTATION(p.e, 2);
        recs.push_back({p.key, c.x, c.y, c.z, r.x / kRad, r.y / kRad, r.z / kRad});
    }
    CreateDirectoryW(setsDir().c_str(), nullptr);
    std::wstring path = setsDir() + L"\\" + std::wstring(file.begin(), file.end());  // ASCII only (setFileName)
    std::string t = vm::propSetText(recs);
    FILE* f = _wfopen(path.c_str(), L"wb");
    bool ok = f && fwrite(t.data(), 1, t.size(), f) == t.size();
    if (f) ok = fclose(f) == 0 && ok;
    if (ok) notifyf("Saved %d props as %s", static_cast<int>(recs.size()), file.c_str());
    else notifyf("%s could not be written", file.c_str());
    g_dirtyPages = true;
    return ok;
}

// Spawns a set's props where they were saved, frozen there; only props in the spawn list's props are made.
int loadSet(const std::wstring& path, const std::string& label) {
    bool read = false;
    std::string text = readFileText(path, &read);
    if (!read) { notifyf("%s could not be read", label.c_str()); return 0; }
    int bad = 0, made = 0, unknown = 0;
    std::vector<vm::PropRec> recs = vm::parsePropSet(text, &bad);
    for (auto& r : recs) {
        int kind = -1;
        const SpawnModel* m = findByKey(r.model, &kind);
        if (!m || kind != SPAWN_OBJECT) { unknown++; continue; }
        Entity e{};
        if (!spawnObject(m->key, vec(r.x, r.y, r.z), &e)) continue;
        ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        teleport(e, vec(r.x, r.y, r.z));
        ENTITY::SET_ENTITY_ROTATION(e, vec(r.pitch * kRad, r.roll * kRad, r.yaw * kRad), 2, TRUE);
        g_props.push_back({e, m->key, m->name});
        made++;
    }
    notifyf("Loaded %s: %d of %d props", label.c_str(), made, static_cast<int>(recs.size()));
    if (bad || unknown)
        notifyf("%d lines not read, %d props not in the prop list", bad, unknown);
    g_dirtyPages = true;
    return made;
}

// What was typed on Spawn > Spawn by name or key: a model of the lists spawns as its kind; any other key is tried as
// an object, then a ped, then a vehicle (5 m ahead), and the notice says which took it.
bool spawnTyped(const std::string& typed) {
    const uint64_t key = vm::typedModelKey(typed);
    if (!key) return notify("Type a model name or its 16-digit key"), false;
    int kind = -1;
    if (const SpawnModel* m = findByKey(key, &kind)) return spawnModel(kind, *m).valid();
    const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 5, 0));
    Entity e{};
    if (spawnObject(key, at, &e)) return notifyf("Spawned %s as an object", typed.c_str()), true;
    if (spawnPed(key, at, ENTITY::GET_ENTITY_HEADING(me()) + 180.f, &e)) return notifyf("Spawned %s as a ped", typed.c_str()), true;
    if (spawnVehicle(key, at, ENTITY::GET_ENTITY_HEADING(me()), &e)) return notifyf("Spawned %s as a vehicle", typed.c_str()), true;
    notifyf("The game has no model %s (ViceHook.log says why)", typed.c_str());
    return false;
}

void commitName() {
    std::string n = vm::cleanName(g_name);
    if (g_nameFor == NAME_LUA) {
        if (g_stack.back() == NAME_P) g_stack.pop_back();
        return g_lua.answer(n);
    }
    if (g_nameFor == NAME_SPAWN) {  // M18: a model by its name or key, from the lists or not
        if (!spawnTyped(g_name)) return;  // stays on the page to fix it
        if (g_stack.back() == NAME_P) g_stack.pop_back();
        return;
    }
    if (g_nameFor == NAME_COORDS) {
        float x, y, z = 0.f;
        if (sscanf(g_name.c_str(), "%f %f %f", &x, &y, &z) < 2) return notify("Type two or three numbers: x y [z]");
        teleportToward(vec(x, y, z));
    } else if (g_nameFor == NAME_PLACE) savePlace(n.empty() ? vm::nextPlaceName(g_places) : n, g_namePos, g_nameHeading);
    else if (g_nameFor == NAME_PROFILE) {
        const std::string name = n.empty() ? vm::nextProfileName(g_profiles) : n;
        if (!vm::keepProfile(g_profiles, name, fieldValues())) return notify("8 profiles at most: delete one first");
        notifyf("Profile %s saved", name.c_str());
        g_dirtyPages = true;
    } else if (!saveSet(n)) return;  // stays on the page to fix the name
    if (g_stack.back() == NAME_P) g_stack.pop_back();
}

// Performance parts go on like looks: adding one replaces the slot's current part.
void applyPerf(int slot, int option) {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Get in a vehicle first");
    _UNNAMED::_0xF8D9720AB9633C40(v, static_cast<int>(kPerf[slot].ids[option]));
    noteVehicle(v);
    g_perfSet[slot] = option;
}
