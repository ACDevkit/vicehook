// What a Lua mod reaches of the game through ViceHook's exports alone (menu/luahost.h's Game). ViceMenu's MenuGame
// builds on it with what only the menu has; ViceLua.asi (lua/vicelua.cpp) runs mods with it as it is.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "../sdk/inc/natives.h"
#include "luahost.h"
#include "spawnlist.h"
#include "storylist.h"

// An export newer than ViceHook 0.10.0, from the ViceHook.dll this module bound to, or null. Imported, one a
// ViceHook.dll lacks would turn the whole module off (DllMain).
template <class F>
F* hookProc(const char* name) {
    HMODULE host = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&scriptRegister), &host);
    return host ? reinterpret_cast<F*>(GetProcAddress(host, name)) : nullptr;
}

struct HookGame : lh::Game {
    explicit HookGame(const char* who) : who_(who) {}

    // Every model of the spawn lists (menu/spawnlist.h), with the kind it spawns as.
    template <typename F> static void eachModel(F f) {
        auto shelf = [&](const SpawnShelf& s, lh::ModelKind kind) {
            for (int g = 0; g < s.count; g++)
                for (int i = 0; i < s.groups[g].count; i++) f(s.groups[g].models[i], kind);
        };
        shelf(kVehicles, lh::VEHICLE);
        shelf(kPeds, lh::PED);
        for (auto& s : kProps) shelf(s, lh::OBJECT);
    }

    bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) override {
        if (!nativeExists(id)) return *why = "not in this game", false;
        nativeInit(id);
        for (int i = 0; i < n; i++) nativePush64(cells[i]);
        memcpy(ret, nativeCall(), 4 * sizeof(uint64_t));
        return true;
    }
    void notify(const std::string& t) override {
        showNotification(t.c_str());
        log(t);
    }
    void log(const std::string& t) override { logLine((who_ + ": " + t).c_str()); }
    bool spawn(lh::ModelKind k, uint64_t model, Vector3 at, float h, Entity* out) override {
        return (k == lh::VEHICLE ? spawnVehicle(model, at, h, out) : k == lh::PED ? spawnPed(model, at, h, out)
                                                                                   : spawnObject(model, at, out)) != FALSE;
    }
    bool modelInfo(uint64_t key, std::string* name, lh::ModelKind* kind) override {
        bool found = false;
        eachModel([&](const SpawnModel& m, lh::ModelKind k) {
            if (!found && m.key == key) found = true, *name = m.name, *kind = k;
        });
        return found;
    }
    bool findModel(const std::string& name, uint64_t* key, lh::ModelKind* kind) override {
        bool found = false;
        eachModel([&](const SpawnModel& m, lh::ModelKind k) {
            if (!found && name == m.name) found = true, *key = m.key, *kind = k;
        });
        return found;
    }
    bool changeModel(uint64_t) override { return false; }  // ViceMenu's Change model only
    bool backToOwn() override { return false; }
    // Every part the vehicle has, read from the game (getVehicleParts).
    std::vector<uint32_t> parts(Entity v, bool* full) override {
        std::vector<uint32_t> ids(512);
        int n = v.valid() ? getVehicleParts(v, ids.data(), static_cast<int>(ids.size())) : -1;
        if (n > static_cast<int>(ids.size())) ids.resize(n), n = getVehicleParts(v, ids.data(), n);
        if (n >= 0 && n <= static_cast<int>(ids.size())) return *full = true, ids.resize(n), ids;
        *full = false;
        return {};
    }
    bool addPart(Entity v, uint32_t id) override { return v.valid() && addVehiclePart(v, id); }
    bool removePart(Entity v, uint32_t id) override {
        if (!v.valid() || !id) return false;
        if (!removeVehiclePart(v, id)) _UNNAMED::_0xBAF45734DD937C4E(v, static_cast<int>(id));
        return true;
    }
    // When the game process started: one value per run of the game.
    uint64_t session() override {
        FILETIME made, ended, kernel, user;
        if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) return GetCurrentProcessId();
        return (static_cast<uint64_t>(made.dwHighDateTime) << 32 | made.dwLowDateTime) ^ GetCurrentProcessId();
    }
    uint64_t ticks() override { return GetTickCount64(); }
    uint32_t version() override { return getHookVersion(); }
    // vh.draw. Line, polygon and fonts are ViceHook 0.11.0's: under an older ViceHook.dll they draw nothing.
    void drawRect(float x, float y, float w, float h, uint32_t rgba) override { ::drawRect(x, y, w, h, rgba); }
    void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba) override {
        static auto fn = hookProc<decltype(::drawLine)>("drawLine");
        if (fn) fn(x1, y1, x2, y2, width, rgba);
    }
    void drawPoly(const float* xy, int n, uint32_t rgba) override {
        static auto fn = hookProc<decltype(::drawPoly)>("drawPoly");
        if (fn) fn(xy, n, rgba);
    }
    void drawText(const std::string& s, float x, float y, float size, uint32_t rgba, int align, int font) override {
        static auto fn = hookProc<decltype(::drawTextFont)>("drawTextFont");
        if (font == 0) ::drawText(s.c_str(), x, y, size, rgba, align);
        else if (fn) fn(s.c_str(), x, y, size, rgba, align, font);
    }
    void drawImage(int id, float x, float y, float w, float h, float opacity) override {
        ::drawImage(id, x, y, w, h, opacity);
    }
    float textWidth(const std::string& s, float size) override { return getTextWidth(s.c_str(), size); }
    int texture(const std::wstring& path) override {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return -1;  // createTexture logs a missing file
        std::string u(WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr), '\0');
        WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, u.data(), static_cast<int>(u.size()), nullptr, nullptr);
        return createTexture(u.c_str());
    }
    int gameTexture(const std::string& name) override { return createTexture(name.c_str()); }
    bool pad(VhPad* out) override { return getPadState(out) != FALSE; }
    // The cursor over the game's window, while it is in front.
    bool mouse(float* x, float* y, bool* inside, int* buttons) override {
        VhMouse m{};
        m.size = sizeof(m);
        if (!getMouseState(&m)) return false;  // its buttons count clicks kept from the game too
        *x = m.x, *y = m.y, *inside = m.inside != FALSE, *buttons = static_cast<int>(m.buttons);
        return true;
    }
    void block(uint32_t what, int vk) override { what ? blockGameInput(what) : blockGameKey(vk); }
    int markerAdd(Vector3 p, uint32_t s) override { return mapMarkerAdd(p, s); }
    int markerAddFor(Entity e, uint32_t s) override { return mapMarkerAddForEntity(e, s); }
    bool markerMove(int id, Vector3 p) override { return mapMarkerMove(id, p) != FALSE; }
    bool markerRemove(int id) override { return mapMarkerRemove(id) != FALSE; }
    bool markerName(int id, uint32_t label) override { return mapMarkerName(id, label) != FALSE; }
    bool markerSprite(int id, uint32_t s) override { return mapMarkerSprite(id, s) != FALSE; }
    bool markerColour(int id, uint32_t c) override { return mapMarkerColour(id, c) != FALSE; }
    bool markerScale(int id, float s) override { return mapMarkerScale(id, s) != FALSE; }
    bool markerInfo(int id, VhMarkerInfo* out) override { return mapMarkerInfo(id, out) != FALSE; }
    bool phoneAdd(uint32_t id, uint64_t icon) override { return phoneAppAdd(id, icon) != FALSE; }
    bool phoneRemove(uint32_t id) override { return phoneAppRemove(id) != FALSE; }
    int phoneShown(uint32_t id) override { return phoneAppShown(id); }
    bool flowState(VhFlow* f) override { return getFlowState(f) != FALSE; }
    int flowActive(std::vector<uint32_t>* ids) override {
        ids->resize(512);
        const int n = getFlowActiveNodes(ids->data(), 512);
        ids->resize(static_cast<size_t>(std::clamp(n, 0, 512)));
        return n;
    }
    int flowRun(const std::string& line, std::string* out) override {
        std::string buf(8192, '\0');
        const int ok = ::flowRun(line.c_str(), buf.data(), static_cast<int>(buf.size()));
        buf.resize(strlen(buf.c_str()));
        *out = buf;
        return ok;
    }
    uint32_t holdSaves(uint32_t ms) override { return holdGameSaves(ms); }
    int autosaveRunning() override { return ::autosaveRunning(); }
    bool giveWeapon(Entity ped, uint32_t key) override { return ::giveWeapon(ped, key) != FALSE; }
    bool memRead(uint64_t at, void* out, size_t n) override {
        static auto fn = hookProc<decltype(::memRead)>("memRead");
        return fn && fn(reinterpret_cast<const void*>(at), out, n) != FALSE;
    }
    uint64_t gameBase() override { return reinterpret_cast<uint64_t>(getGameBase()); }
    int soundPlay(const std::wstring& path, float v, bool loop, const Vector3* at, float range, std::string* why) override {
        const int id = at ? audioPlayAt(path.c_str(), *at, range, v, loop) : audioPlay(path.c_str(), v, loop);
        if (!id) {
            char b[256];
            audioError(b, sizeof(b));
            *why = b;
        }
        return id;
    }
    bool soundStop(int id) override { return audioStop(id) != FALSE; }
    bool soundVolume(int id, float v) override { return audioVolume(id, v) != FALSE; }
    int soundPlaying(int id) override { return audioPlaying(id); }
    int hudShow(int kind, const std::string& title, const std::string& text, float s) override {
        switch (kind) {
        case 0: return hudObjective(text.c_str(), static_cast<int>(s * 1000)) ? 1 : 0;
        case 7: return ::hudHint(title.empty() ? nullptr : title.c_str(), text.c_str(), s);
        case 100: return static_cast<int>(::hudSubtitle(text.c_str(), static_cast<int>(s * 1000)));
        case 200: return ::hudPrompt(text.c_str());
        default: return hudNotice(kind, text.c_str(), s);
        }
    }
    void hudClear(int kind, int id) override {
        if (kind == 0) hudObjectiveClear();
        else if (kind == 7) hudHintClear(id);
        else if (kind == 100) hudSubtitleClear(static_cast<uint32_t>(id));
        else if (kind == 200) hudPromptDelete(id);
        else hudNoticeClear(kind, id);
    }
    bool hudPromptPressed(int id) override { return ::hudPromptPressed(id) != FALSE; }
    std::string hudObjectiveText() override {
        char b[300] = "";
        hudObjectiveGet(b, sizeof(b));
        return b;
    }
    int emit(const std::string& name, const std::string& json) override {
        static auto fn = hookProc<decltype(::eventEmit)>("eventEmit");
        return fn ? fn(name.c_str(), json.c_str()) != FALSE : -1;
    }
    bool soundMove(int id, Vector3 at) override {
        static auto fn = hookProc<decltype(::audioMove)>("audioMove");
        return fn && fn(id, at) != FALSE;
    }
    int padKind() override {
        static auto fn = hookProc<decltype(::getPadKind)>("getPadKind");
        return fn ? fn() : 0;
    }
    int font(const std::string& what, int weight, bool italic) override {
        static auto fn = hookProc<decltype(::createFont)>("createFont");
        return fn ? fn(what.c_str(), weight, italic) : -1;
    }
    int pixels(int texture, const uint32_t* bgra, int w, int h) override {
        static auto make = hookProc<decltype(::createTextureFromPixels)>("createTextureFromPixels");
        static auto set = hookProc<decltype(::setTexturePixels)>("setTexturePixels");
        if (texture < 0) return make ? make(bgra, w, h) : -1;
        return set && set(texture, bgra, w, h) ? texture : -1;
    }
    // The game's window: this process's biggest visible top-level window (the layer's).
    bool screen(int* w, int* h) override {
        struct Best { HWND hwnd = nullptr; long area = 0; } best;
        EnumWindows([](HWND hw, LPARAM p) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(hw, &pid);
            RECT r;
            if (pid != GetCurrentProcessId() || !IsWindowVisible(hw) || GetWindow(hw, GW_OWNER) || !GetClientRect(hw, &r))
                return TRUE;
            auto& b = *reinterpret_cast<Best*>(p);
            if (r.right * r.bottom > b.area) b.area = r.right * r.bottom, b.hwnd = hw;
            return TRUE;
        }, reinterpret_cast<LPARAM>(&best));
        RECT r;
        if (!best.hwnd || !GetClientRect(best.hwnd, &r)) return false;
        return *w = r.right, *h = r.bottom, true;
    }
    void mask(const uint8_t* alpha, int w, int h) override {
        static auto begin = hookProc<decltype(::beginMask)>("beginMask");
        static auto end = hookProc<decltype(::endMask)>("endMask");
        if (alpha && begin) begin(alpha, w, h);
        else if (!alpha && end) end();
    }
    int promptFor(const std::string& text, uint32_t action) override {
        static auto fn = hookProc<decltype(::hudPromptFor)>("hudPromptFor");
        return fn ? fn(text.c_str(), action) : 0;
    }
    bool labelSet(uint32_t label, const std::string& text) override {
        static auto fn = hookProc<decltype(::textLabelSet)>("textLabelSet");
        return fn && fn(label, text.c_str()) != FALSE;
    }
    void labelClear(uint32_t label) override {
        static auto fn = hookProc<decltype(::textLabelClear)>("textLabelClear");
        if (fn) fn(label);
    }
    bool labelGet(uint32_t label, std::string* out) override {
        static auto fn = hookProc<decltype(::textLabelGet)>("textLabelGet");
        char b[512] = "";
        if (!fn || fn(label, b, sizeof(b)) <= 0) return false;
        return *out = b, true;
    }
    bool timecycleVarGet(uint32_t var, float* v) override {
        static auto fn = hookProc<decltype(::timecycleVarGet)>("timecycleVarGet");
        return fn && fn(var, v) != FALSE;
    }
    bool timecycleVarSet(uint32_t var, float v) override {
        static auto fn = hookProc<decltype(::timecycleVarSet)>("timecycleVarSet");
        return fn && fn(var, v) != FALSE;
    }
    void timecycleVarClear(uint32_t var) override {
        static auto fn = hookProc<decltype(::timecycleVarClear)>("timecycleVarClear");
        if (fn) fn(var);
    }
    bool gameFieldGet(Entity e, const char* name, double* v) override {
        static auto fn = hookProc<decltype(::gameFieldGet)>("gameFieldGet");
        return fn && fn(e, name, v);
    }
    bool gameFieldSet(Entity e, const char* name, double v) override {
        static auto fn = hookProc<decltype(::gameFieldSet)>("gameFieldSet");
        return fn && fn(e, name, v);
    }
    int gameFieldInfo(const char* name, std::string* text) override {
        static auto fn = hookProc<decltype(::gameFieldInfo)>("gameFieldInfo");
        if (!fn) return *text = "unavailable: this ViceHook is older than game fields", 0;
        char buf[200] = "";
        const int r = fn(name, buf, sizeof(buf));
        return *text = buf, r;
    }
    int boneSet(Entity ped, int tag, float x, float y, float z) override {
        static auto fn = hookProc<decltype(::pedBoneRotationSet)>("pedBoneRotationSet");
        return fn ? fn(ped, tag, x, y, z) != FALSE : -1;
    }
    void boneClear(Entity ped, int tag) override {
        static auto fn = hookProc<decltype(::pedBoneRotationClear)>("pedBoneRotationClear");
        if (fn) fn(ped, tag);
    }
    int plateGet(Entity v, std::string* text) override {
        static auto fn = hookProc<decltype(::vehiclePlateGet)>("vehiclePlateGet");
        if (!fn) return -1;
        char buf[16] = "";
        if (!fn(v, buf, sizeof(buf))) return 0;
        return *text = buf, 1;
    }
    int plateSet(Entity v, const std::string& text) override {
        static auto fn = hookProc<decltype(::vehiclePlateSet)>("vehiclePlateSet");
        return fn ? fn(v, text.c_str()) != FALSE : -1;
    }
    int paintNearest(bool apply, Entity v, int slot, uint32_t rgb, PaintPick* out) override {
        static auto look = hookProc<decltype(::paintNearest)>("paintNearest");
        static auto put = hookProc<decltype(::vehiclePaintNearest)>("vehiclePaintNearest");
        if (apply ? !put : !look) return -1;
        const BOOL ok = apply ? put(v, slot, rgb, &out->part, &out->colour, &out->distance) : look(slot, rgb, &out->part, &out->colour, &out->distance);
        return ok != FALSE;
    }
    int phoneShow(int layer) override {
        static auto fn = hookProc<decltype(::phoneScreenShow)>("phoneScreenShow");
        return fn ? fn(layer) != FALSE : -1;
    }
    int phoneOpen() override {
        static auto fn = hookProc<decltype(::phoneScreenOpen)>("phoneScreenOpen");
        return fn ? fn() != FALSE : -1;
    }
    int phoneHome(std::vector<uint32_t>* ids) override {
        static auto fn = hookProc<decltype(::phoneHomeApps)>("phoneHomeApps");
        if (!fn) return -1;
        ids->clear();
        int n = fn(nullptr, 0);  // the count first; the list may grow between the two calls, so read again when it did
        for (int tries = 0; tries < 3 && n > static_cast<int>(ids->size()); tries++) {
            ids->resize(static_cast<size_t>(n));
            n = fn(ids->data(), n);
        }
        ids->resize(n > 0 ? std::min(static_cast<size_t>(n), ids->size()) : 0);
        return ids->empty() ? 0 : 1;  // an export that can't tell (a game build it doesn't know) says -1: nothing seen
    }
    int phoneStatus(std::vector<uint32_t>* ids, std::vector<uint32_t>* flags) override {
        static auto fn = hookProc<decltype(::phoneHomeStatus)>("phoneHomeStatus");
        if (!fn) return -1;
        ids->clear(), flags->clear();
        int n = fn(nullptr, nullptr, 0);  // the count first; the list may grow before the read, so read again when it did
        for (int tries = 0; tries < 3 && n > static_cast<int>(ids->size()); tries++) {
            ids->resize(static_cast<size_t>(n)), flags->resize(static_cast<size_t>(n));
            n = fn(ids->data(), flags->data(), n);  // both arrays from one pass: an id has its own flags
        }
        const size_t got = n > 0 ? std::min(static_cast<size_t>(n), ids->size()) : 0;
        ids->resize(got), flags->resize(got);
        return got ? 1 : 0;  // an export that can't tell (a game build it doesn't know) says -1: nothing seen
    }
    int phoneFocused(uint32_t* id) override {
        static auto fn = hookProc<decltype(::phoneFocusedApp)>("phoneFocusedApp");
        if (!fn) return -1;
        return (*id = fn()) != 0;
    }
    int thumb(const std::string& kind, const std::string& key, int size, std::string* why) override {
        static auto get = hookProc<decltype(::thumbGet)>("thumbGet");
        static auto error = hookProc<decltype(::thumbGetError)>("thumbGetError");
        if (!get) return -3;
        const int id = get(kind.c_str(), key.c_str(), size);
        if (id == -1) {
            char b[300] = "";
            if (error) error(b, sizeof(b));
            *why = b[0] ? b : "no picture";
        }
        return id;
    }
    int inputClaim(const std::string& owner, const std::vector<int>& keys, const std::string& label) override {
        static auto fn = hookProc<decltype(::inputClaim)>("inputClaim");
        return fn && !keys.empty() ? fn(nullptr, owner.c_str(), keys.data(), static_cast<int>(keys.size()), label.c_str()) : 0;
    }
    void inputRelease(int id) override {
        static auto fn = hookProc<decltype(::inputRelease)>("inputRelease");
        if (fn) fn(id);
    }
    int inputConflicts(int id, std::string* with) override {
        static auto fn = hookProc<decltype(::inputConflicts)>("inputConflicts");
        char b[600] = "";
        const int n = fn ? fn(id, b, sizeof(b)) : -1;
        return *with = b, n;
    }
    std::string inputClaimsText() override {
        static auto fn = hookProc<decltype(::inputClaimsText)>("inputClaimsText");
        if (!fn) return "";
        std::string s(static_cast<size_t>(fn(nullptr, 0)) + 1, '\0');
        fn(s.data(), static_cast<int>(s.size()));
        s.resize(strlen(s.c_str()));
        return s;
    }
    int itemCount(Entity ped, uint32_t item) override {
        static auto fn = hookProc<decltype(::itemCount)>("itemCount");
        return fn ? fn(ped, item) : -1;
    }
    uint32_t itemAward(uint32_t award) override {
        static auto fn = hookProc<decltype(::itemAwardGrant)>("itemAwardGrant");
        return fn ? fn(award) : 0;
    }
    int shopItems(uint32_t shop, std::vector<uint32_t>* out) override {
        static auto fn = hookProc<decltype(::shopItems)>("shopItems");
        if (!fn) return -1;
        const int n = fn(shop, nullptr, 0);
        if (n <= 0) return out->clear(), n;
        out->assign(static_cast<size_t>(n) * 2, 0);
        const int got = fn(shop, out->data(), n);
        out->resize(static_cast<size_t>(got < n ? (got < 0 ? 0 : got) : n) * 2);
        return got < 0 ? -1 : static_cast<int>(out->size() / 2);
    }
    bool shopAdd(uint32_t shop, uint32_t item, uint32_t category) override {
        static auto fn = hookProc<decltype(::shopItemAdd)>("shopItemAdd");
        return fn && fn(shop, item, category) != FALSE;
    }
    bool shopRemove(uint32_t shop, uint32_t item, uint32_t category) override {
        static auto fn = hookProc<decltype(::shopItemRemove)>("shopItemRemove");
        return fn && fn(shop, item, category) != FALSE;
    }
    int streamFiles(uint32_t type, VhStreamFile* out, int cap) override {
        static auto fn = hookProc<decltype(::streamFiles)>("streamFiles");
        return fn ? fn(type, out, cap) : -1;
    }
    int atlas(int* texture, int* w, int* h, float* em) override {
        static auto fn = hookProc<decltype(::gameAtlas)>("gameAtlas");
        return fn ? fn(texture, w, h, em) : -1;
    }
    std::string atlasError() override {
        static auto fn = hookProc<decltype(::gameAtlasError)>("gameAtlasError");
        char b[512] = "";
        if (!fn) return "this ViceHook has no gameAtlas";
        return fn(b, sizeof(b)), b;
    }
    bool atlasFont(int i, std::string* name, float* ascent, float* descent) override {
        static auto fn = hookProc<decltype(::gameAtlasFont)>("gameAtlasFont");
        char b[128] = "";
        if (!fn || !fn(i, b, sizeof(b), ascent, descent)) return false;
        return *name = b, true;
    }
    bool atlasGlyph(const std::string& font, uint32_t code, VhAtlasPlace* out) override {
        static auto fn = hookProc<decltype(::gameAtlasGlyph)>("gameAtlasGlyph");
        return fn && fn(font.c_str(), code, out) != FALSE;
    }
    bool atlasIcon(const std::string& name, VhAtlasPlace* out) override {
        static auto fn = hookProc<decltype(::gameAtlasIcon)>("gameAtlasIcon");
        return fn && fn(name.c_str(), out) != FALSE;
    }
    bool atlasIconName(int i, std::string* name) override {
        static auto fn = hookProc<decltype(::gameAtlasIconName)>("gameAtlasIconName");
        char b[128] = "";
        if (!fn || !fn(i, b, sizeof(b))) return false;
        return *name = b, true;
    }
    void drawImagePart(int t, float sx, float sy, float sw, float sh, float x, float y, float w, float h, float o) override {
        static auto fn = hookProc<decltype(::drawImagePart)>("drawImagePart");
        if (fn) fn(t, sx, sy, sw, sh, x, y, w, h, o);
    }
    bool imageSize(int t, int* w, int* h) override { return getImageInfo(t, w, h, nullptr, nullptr) != FALSE; }
    int pictureDictionaryLoad(const std::string& dictionary) override {
        static auto fn = hookProc<decltype(::pictureDictionaryLoad)>("pictureDictionaryLoad");
        return fn ? fn(dictionary.c_str()) : -2;
    }
    int64_t mapSpriteAdd(const std::string& dictionary, const std::string& texture) override {
        static auto fn = hookProc<decltype(::mapSpriteAdd)>("mapSpriteAdd");
        return fn ? static_cast<int64_t>(fn(dictionary.c_str(), texture.c_str())) : -1;
    }
    int mapSpriteSwap(uint32_t sprite, const std::string& dictionary, const std::string& texture) override {
        static auto fn = hookProc<decltype(::mapSpriteSwap)>("mapSpriteSwap");
        return fn ? fn(sprite, dictionary.c_str(), texture.c_str()) != FALSE : -1;
    }
    void mapSpriteRestore(uint32_t sprite) override {
        static auto fn = hookProc<decltype(::mapSpriteRestore)>("mapSpriteRestore");
        if (fn && sprite) fn(sprite);  // never 0: that is every sprite, other mods' too
    }
    int uiPictureSwap(uint64_t key, const std::string& dictionary, const std::string& texture) override {
        static auto fn = hookProc<decltype(::uiPictureSwap)>("uiPictureSwap");
        return fn ? fn(key, dictionary.c_str(), texture.c_str()) != FALSE : -1;
    }
    void uiPictureRestore(uint64_t key) override {
        static auto fn = hookProc<decltype(::uiPictureRestore)>("uiPictureRestore");
        if (fn && key) fn(key);
    }
    int atlasAt(const std::string& font, float em, int* texture, int* w, int* h) override {
        static auto fn = hookProc<decltype(::gameAtlasAt)>("gameAtlasAt");
        return fn ? fn(font.c_str(), em, texture, w, h) : -1;
    }
    std::string atlasAtError(const std::string& font, float em) override {
        static auto fn = hookProc<decltype(::gameAtlasAtError)>("gameAtlasAtError");
        char b[512] = "";
        if (!fn) return "this ViceHook has no gameAtlasAt";
        return fn(font.c_str(), em, b, sizeof(b)), b;
    }
    bool atlasAtGlyph(const std::string& atlasFont, float em, const std::string& font, uint32_t code, VhAtlasPlace* out) override {
        static auto fn = hookProc<decltype(::gameAtlasAtGlyph)>("gameAtlasAtGlyph");
        return fn && fn(atlasFont.c_str(), em, font.c_str(), code, out) != FALSE;
    }
    int atlasSdf(const std::string& font, int* texture, int* w, int* h, float* em, float* spread) override {
        static auto fn = hookProc<decltype(::gameAtlasSdf)>("gameAtlasSdf");
        return fn ? fn(font.c_str(), texture, w, h, em, spread) : -1;
    }
    std::string atlasSdfError(const std::string& font) override {
        static auto fn = hookProc<decltype(::gameAtlasSdfError)>("gameAtlasSdfError");
        char b[512] = "";
        if (!fn) return "this ViceHook has no gameAtlasSdf";
        return fn(font.c_str(), b, sizeof(b)), b;
    }
    bool atlasSdfGlyph(const std::string& atlasFont, const std::string& font, uint32_t code, VhAtlasPlace* out) override {
        static auto fn = hookProc<decltype(::gameAtlasSdfGlyph)>("gameAtlasSdfGlyph");
        return fn && fn(atlasFont.c_str(), font.c_str(), code, out) != FALSE;
    }
    void drawImagePartSdf(int t, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t rgba, float spread) override {
        static auto fn = hookProc<decltype(::drawImagePartSdf)>("drawImagePartSdf");
        if (fn) fn(t, sx, sy, sw, sh, x, y, w, h, rgba, spread);
    }
    int entityOwnerSet(Entity e, const std::string& owner) override {
        static auto fn = hookProc<decltype(::entityOwnerSet)>("entityOwnerSet");
        return fn ? (fn(e, owner.c_str()) ? 1 : 0) : -2;
    }
    std::string entityOwnerGet(Entity e) override {
        static auto fn = hookProc<decltype(::entityOwnerGet)>("entityOwnerGet");
        char b[80] = "";
        return fn && fn(e, b, sizeof(b)) > 0 ? b : "";
    }
    std::vector<Entity> entitiesOwnedBy(const std::string& owner) override {
        static auto fn = hookProc<decltype(::entitiesOwnedBy)>("entitiesOwnedBy");
        std::vector<Entity> out(256);
        const int n = fn ? fn(owner.c_str(), out.data(), static_cast<int>(out.size())) : 0;
        out.resize(std::min(n, static_cast<int>(out.size())));
        return out;
    }
    int inputOwnerPush(const std::string& name, uint32_t block) override {
        static auto fn = hookProc<decltype(::inputOwnerPush)>("inputOwnerPush");
        HMODULE self = nullptr;  // the host's own plugin: its keyboard handler is the one ViceHook holds back
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&hookProc<decltype(::inputOwnerPush)>), &self);
        return fn ? fn(self, name.c_str(), block) : -2;
    }
    bool inputOwnerPop(int id) override {
        static auto fn = hookProc<decltype(::inputOwnerPop)>("inputOwnerPop");
        return fn && fn(id) != FALSE;
    }
    bool inputOwnerIsTop(int id) override {
        static auto fn = hookProc<decltype(::inputOwnerIsTop)>("inputOwnerIsTop");
        return !fn || fn(id) != FALSE;
    }
    int layerBegin(int layer) override {
        static auto fn = hookProc<decltype(::layerBegin)>("layerBegin");
        return fn ? fn(layer) : -2;
    }
    void layerEnd() override {
        static auto fn = hookProc<decltype(::layerEnd)>("layerEnd");
        if (fn) fn();
    }
    void layerDraw(int layer, float dx, float dy) override {
        static auto fn = hookProc<decltype(::layerDraw)>("layerDraw");
        if (fn) fn(layer, dx, dy);
    }
    void layerFree(int layer) override {
        static auto fn = hookProc<decltype(::layerFree)>("layerFree");
        if (fn) fn(layer);
    }
    bool drawGradient(float x, float y, float w, float h, uint32_t from, uint32_t to, int across, float radius,
                      float line) override {
        static auto fn = hookProc<decltype(::drawGradient)>("drawGradient");
        if (fn) fn(x, y, w, h, from, to, across, radius, line);
        return fn != nullptr;
    }
    bool clipBegin(float x, float y, float w, float h) override {
        static auto fn = hookProc<decltype(::clipBegin)>("clipBegin");
        if (fn) fn(x, y, w, h);
        return fn != nullptr;
    }
    void clipEnd() override {
        static auto fn = hookProc<decltype(::clipEnd)>("clipEnd");
        if (fn) fn();
    }
    void drawBlur(float x, float y, float w, float h, float strength, uint32_t tint) override {
        static auto fn = hookProc<decltype(::drawBlur)>("drawBlur");
        if (fn) fn(x, y, w, h, strength, tint);
    }
    int textStyle(const VhTextStyle& st) override {
        static auto fn = hookProc<decltype(::textStyleCreate)>("textStyleCreate");
        return fn ? fn(&st) : -2;
    }
    void drawTextStyled(const std::string& text, float x, float y, float w, float h, int style) override {
        static auto fn = hookProc<decltype(::drawTextStyled)>("drawTextStyled");
        if (fn) fn(text.c_str(), x, y, w, h, style);
    }
    void drawGameText(const std::string& font, const std::string& text, float x, float y, float w, float h, int style) override {
        static auto fn = hookProc<decltype(::drawGameText)>("drawGameText");
        if (fn) fn(font.c_str(), text.c_str(), x, y, w, h, style);
    }
    bool atlasAtIcon(float em, const std::string& name, VhAtlasPlace* out) override {
        static auto fn = hookProc<decltype(::gameAtlasAtIcon)>("gameAtlasAtIcon");
        return fn && fn(em, name.c_str(), out) != FALSE;
    }
    std::vector<Mission> missions() override {
        std::vector<Mission> out;
        for (const StoryMission& s : kStory) out.push_back({s.node, s.title, s.id, s.kind, s.chapter, s.order, s.selfStart});
        return out;
    }

private:
    std::string who_;  // the log lines' prefix
};
