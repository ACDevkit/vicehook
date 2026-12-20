// Lua mods for ViceMenu (docs/lua-api.md): each scripts\<mod>\main.lua beside ViceMenu.asi runs in its own Lua 5.4
// state with a sandbox (no os.execute, io, package, debug; files only in the mod's own folder). A mod that fails is
// turned off alone, with its file and line in ViceHook.log.
//
// The host knows nothing of the game: the game side (ViceMenu, or the stand-in in tests/luatest.cpp) is a Game.
// Script thread only.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../sdk/inc/main.h"  // VhPad, and types.h

struct lua_State;

namespace lh {

enum ModelKind { VEHICLE, PED, OBJECT };

struct Game {
    virtual ~Game() = default;
    // Calls native ID with CELLS; the first 4 result cells go to RET. False, with WHY, when the game hasn't it.
    virtual bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) = 0;
    virtual void notify(const std::string& text) = 0;
    virtual void log(const std::string& text) = 0;
    virtual bool spawn(ModelKind kind, uint64_t model, Vector3 at, float heading, Entity* out) = 0;
    virtual bool modelInfo(uint64_t key, std::string* name, ModelKind* kind) = 0;
    virtual bool findModel(const std::string& name, uint64_t* key, ModelKind* kind) = 0;
    // The vehicle's part ids. FULL: every part it has, read from the game; else only those set through ViceMenu.
    virtual std::vector<uint32_t> parts(Entity vehicle, bool* full) = 0;
    virtual bool addPart(Entity vehicle, uint32_t id) = 0;
    virtual bool removePart(Entity vehicle, uint32_t id) = 0;
    // ViceMenu's Change model: the player becomes a new ped of ped model KEY, or their own character again. False when
    // it can't (on foot only, KEY not a ped of the spawn lists, the game refused); ViceMenu says why in a notification.
    virtual bool changeModel(uint64_t key) = 0;
    virtual bool backToOwn() = 0;
    virtual uint64_t session() = 0;  // the same for one run of the game, across mod reloads
    virtual uint64_t ticks() = 0;    // milliseconds
    virtual uint32_t version() = 0;  // ViceHook's, 0xMMmmpp
    // vh.draw: ViceHook's overlay calls (sdk/inc/main.h), 0..1 of the window, rgba 0xRRGGBBAA. FONT 0 to 5 as
    // drawTextFont. Script thread; what is drawn shows for one frame.
    virtual void drawRect(float x, float y, float w, float h, uint32_t rgba) = 0;
    virtual void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba) = 0;
    virtual void drawPoly(const float* xy, int n, uint32_t rgba) = 0;
    virtual void drawText(const std::string& text, float x, float y, float size, uint32_t rgba, int align, int font) = 0;
    virtual void drawImage(int texture, float x, float y, float w, float h, float opacity) = 0;
    virtual float textWidth(const std::string& text, float size) = 0;
    // A picture file (PNG, JPEG, BMP, GIF) by its full path: a texture id for drawImage, or -1.
    virtual int texture(const std::wstring& path) = 0;
    // A picture of the game's UI store, "game-picture:<name>" or "game-picture:#<key>", as createTexture takes it: an id,
    // -2 while the store is opening (ask again on a later frame), -1 when there is none.
    virtual int gameTexture(const std::string&) { return -1; }
    // vh.pad, vh.mouse, vh.block_input. PAD: getPadState's layout; false without a pad. MOUSE: the cursor in 0..1 of
    // the game window (false when there is none), BUTTONS bit 0 left, 1 right, 2 middle. BLOCK: blockGameInput's
    // WHAT (VH_BLOCK_*), or with WHAT 0 the one key VK, for this frame.
    virtual bool pad(VhPad* out) = 0;
    virtual bool mouse(float* x, float* y, bool* inside, int* buttons) = 0;
    virtual void block(uint32_t what, int vk) = 0;
    // vh.emit: onto ViceHook's event bus (eventEmit). 1 sent, 0 refused, -1 no bus in this ViceHook (the host then
    // hands the event to its own mods). What the bus delivers comes back through Host::event.
    virtual int emit(const std::string& name, const std::string& json) = 0;
    // The game features of A10, each as ViceHook's export of the same name does it (sdk/inc/main.h). The defaults say
    // "not here": a stand-in game overrides what it tests.
    virtual int markerAdd(Vector3, uint32_t) { return 0; }
    virtual int markerAddFor(Entity, uint32_t) { return 0; }
    virtual bool markerMove(int, Vector3) { return false; }
    virtual bool markerRemove(int) { return false; }
    virtual bool markerName(int, uint32_t) { return false; }
    virtual bool markerSprite(int, uint32_t) { return false; }
    virtual bool markerColour(int, uint32_t) { return false; }
    virtual bool markerScale(int, float) { return false; }
    virtual bool markerInfo(int, VhMarkerInfo*) { return false; }
    virtual bool phoneAdd(uint32_t, uint64_t) { return false; }
    virtual bool phoneRemove(uint32_t) { return false; }
    virtual int phoneShown(uint32_t) { return -1; }
    virtual bool flowState(VhFlow*) { return false; }
    virtual int flowActive(std::vector<uint32_t>*) { return -1; }
    virtual int flowRun(const std::string&, std::string* out) { return *out = "flow: not in this ViceHook", 0; }
    virtual uint32_t holdSaves(uint32_t) { return 0xFFFFFFFF; }
    virtual int autosaveRunning() { return -1; }
    virtual bool giveWeapon(Entity, uint32_t) { return false; }
    virtual bool memRead(uint64_t, void*, size_t) { return false; }
    virtual uint64_t gameBase() { return 0; }
    // vh.audio: ViceHook's audioPlay (AT null) or audioPlayAt (sdk/inc/main.h). An id > 0, or 0 with WHY. The
    // defaults say "no sound here". soundPlaying: 1 playing (or still loading), 0 done, -1 no such sound.
    virtual int soundPlay(const std::wstring&, float, bool, const Vector3*, float, std::string* why) {
        return *why = "no sound in this ViceHook", 0;
    }
    virtual bool soundStop(int) { return false; }
    virtual bool soundVolume(int, float) { return false; }
    virtual int soundPlaying(int) { return -1; }
    // vh.hud: ViceHook's hud* exports (sdk/inc/main.h). KIND: 0 objective (ID 0), 7 hint, 4 tip, 11 toast, 100
    // subtitle, 200 prompt. hudShow returns an id (objective 1), or 0 when the game took none.
    virtual int hudShow(int kind, const std::string& title, const std::string& text, float seconds) { return 0; }
    virtual void hudClear(int kind, int id) {}
    virtual bool hudPromptPressed(int) { return false; }
    virtual std::string hudObjectiveText() { return ""; }
    // hudPromptFor: a prompt on the button whose action hash is ACTION; its handle, or 0. Cleared as a prompt (200).
    virtual int promptFor(const std::string&, uint32_t) { return 0; }
    // L2 (work/lua-gap.md), each as ViceHook's export of the same name: audioMove, getPadKind (VH_PAD_*), createFont
    // (a font number from 64, or -1), createTextureFromPixels with TEXTURE -1 or else setTexturePixels (the texture,
    // or -1), the game window's size in pixels, beginMask (null: endMask), and the story's missions.
    virtual bool soundMove(int, Vector3) { return false; }
    virtual int padKind() { return 0; }
    virtual int font(const std::string&, int, bool) { return -1; }
    virtual int pixels(int, const uint32_t*, int, int) { return -1; }
    virtual bool screen(int*, int*) { return false; }
    virtual void mask(const uint8_t*, int, int) {}
    // W2: textLabelSet, textLabelClear and textLabelGet (the text the game would show now).
    virtual bool labelSet(uint32_t, const std::string&) { return false; }
    virtual void labelClear(uint32_t) {}
    virtual bool labelGet(uint32_t, std::string*) { return false; }
    // W6: timecycleVarGet (this frame's value), timecycleVarSet (held every frame) and timecycleVarClear.
    virtual bool timecycleVarGet(uint32_t, float*) { return false; }
    virtual bool timecycleVarSet(uint32_t, float) { return false; }
    virtual void timecycleVarClear(uint32_t) {}
    // B25: a game field by name. gameFieldGet and gameFieldSet are script fiber only; gameFieldInfo is 1 confirmed,
    // 0 unavailable, -1 no such field, with what it is or why in the text.
    virtual bool gameFieldGet(Entity, const char*, double*) { return false; }
    virtual bool gameFieldSet(Entity, const char*, double) { return false; }
    virtual int gameFieldInfo(const char*, std::string* text) { return *text = "no game field of that name", -1; }
    // B26: key claims (inputClaim as OWNER; 0 refused), what else has a claim's keys, and the list for the page.
    virtual int inputClaim(const std::string&, const std::vector<int>&, const std::string&) { return 0; }
    virtual void inputRelease(int) {}
    virtual int inputConflicts(int, std::string*) { return -1; }
    virtual std::string inputClaimsText() { return ""; }
    // W5: itemCount (-1 when it can't be read) and itemAwardGrant (its transaction id, 0 when refused). Script fiber only.
    virtual int itemCount(Entity, uint32_t) { return -1; }
    virtual uint32_t itemAward(uint32_t) { return 0; }
    // W4: a shop's list of (item, category) pairs; -1 for no such shop. Script thread.
    virtual int shopItems(uint32_t, std::vector<uint32_t>*) { return -1; }
    virtual bool shopAdd(uint32_t, uint32_t, uint32_t) { return false; }
    virtual bool shopRemove(uint32_t, uint32_t, uint32_t) { return false; }
    // W15: the loose streamed files the mod loader registered, up to CAP into OUT; how many there are, -1 without it
    virtual int streamFiles(uint32_t, VhStreamFile*, int) { return -1; }
    // W13: the game's font glyphs and button icons as one picture (1 ready, 0 being made, -1 failed), their places, and
    // part of a picture drawn; imageSize is getImageInfo's width and height
    virtual int atlas(int*, int*, int*, float*) { return -1; }
    virtual std::string atlasError() { return ""; }
    virtual bool atlasFont(int, std::string*, float*, float*) { return false; }
    virtual bool atlasGlyph(const std::string&, uint32_t, VhAtlasPlace*) { return false; }
    virtual bool atlasIcon(const std::string&, VhAtlasPlace*) { return false; }
    virtual bool atlasIconName(int, std::string*) { return false; }
    virtual void drawImagePart(int, float, float, float, float, float, float, float, float, float) {}
    virtual bool imageSize(int, int*, int*) { return false; }
    // W16: gameAtlasAt (FONT "" every font and the icons, else that font alone, at EM px to the em) and its error,
    // glyph (the atlas named by its font and em, then the glyph's font and code) and icon places
    virtual int atlasAt(const std::string&, float, int*, int*, int*) { return -1; }
    virtual std::string atlasAtError(const std::string&, float) { return ""; }
    virtual bool atlasAtGlyph(const std::string&, float, const std::string&, uint32_t, VhAtlasPlace*) { return false; }
    virtual bool atlasAtIcon(float, const std::string&, VhAtlasPlace*) { return false; }
    // W17: gameAtlasSdf (FONT "" every font, else that font alone; its em and the distance field's reach come back),
    // its error, a glyph's place in it, and part of it drawn sharp in a colour
    virtual int atlasSdf(const std::string&, int*, int*, int*, float*, float*) { return -1; }
    virtual std::string atlasSdfError(const std::string&) { return ""; }
    virtual bool atlasSdfGlyph(const std::string&, const std::string&, uint32_t, VhAtlasPlace*) { return false; }
    virtual void drawImagePartSdf(int, float, float, float, float, float, float, float, float, uint32_t, float) {}
    // B28: textStyleCreate (-1 refused, -2 not in this ViceHook), drawTextStyled and drawGameText (FONT the game's)
    virtual int textStyle(const VhTextStyle&) { return -2; }
    virtual void drawTextStyled(const std::string&, float, float, float, float, int) {}
    virtual void drawGameText(const std::string&, const std::string&, float, float, float, float, int) {}
    // B32: entityOwnerSet (1 set, 0 refused, -2 not in this ViceHook), entityOwnerGet ("" for none) and entitiesOwnedBy
    virtual int entityOwnerSet(Entity, const std::string&) { return -2; }
    virtual std::string entityOwnerGet(Entity) { return ""; }
    virtual std::vector<Entity> entitiesOwnedBy(const std::string&) { return {}; }
    // B30: an input owner in the stack (inputOwnerPush as this host's plugin; -2 not in this ViceHook, 0 refused), taken
    // out, and whether it is on top
    virtual int inputOwnerPush(const std::string&, uint32_t) { return -2; }
    virtual bool inputOwnerPop(int) { return false; }
    virtual bool inputOwnerIsTop(int) { return true; }
    // B29: layerBegin (-1 refused, -2 not in this ViceHook), layerEnd, layerDraw, layerFree and drawBlur
    virtual int layerBegin(int) { return -2; }
    virtual void layerEnd() {}
    virtual void layerDraw(int, float, float) {}
    virtual void layerFree(int) {}
    virtual void drawBlur(float, float, float, float, float, uint32_t) {}
    // B36: drawGradient and clipBegin (false: not in this ViceHook, where vh.draw.clip falls back to a mask), clipEnd
    virtual bool drawGradient(float, float, float, float, uint32_t, uint32_t, int, float, float) { return false; }
    virtual bool clipBegin(float, float, float, float) { return false; }
    virtual void clipEnd() {}
    // W9: pedBoneRotationSet (X, Y, Z degrees on top of its animation, every frame): 1 set, 0 refused (no such ped
    // or bone), -1 not in this ViceHook. pedBoneRotationClear gives the bone back. Script thread.
    virtual int boneSet(Entity, int, float, float, float) { return -1; }
    virtual void boneClear(Entity, int) {}
    // W23: vehiclePlateGet: 1 read (the 8 characters, the blanks kept), 0 no plate yet, -1 not in this ViceHook.
    // vehiclePlateSet: 1 set, 0 refused (the text isn't 1 to 8 of A-Z 0-9 space, no such vehicle, or the plate is
    // drawn already), -1 not in this ViceHook. Script thread.
    virtual int plateGet(Entity, std::string*) { return -1; }
    virtual int plateSet(Entity, const std::string&) { return -1; }
    // W28: paintNearest (APPLY false, a lookup) and vehiclePaintNearest (APPLY true, on VEHICLE) for SLOT 1 to 5 and RGB 0xRRGGBB: 1 found (and
    // put on the car), 0 refused (the part would not go on), -1 not in this ViceHook.
    struct PaintPick { uint32_t part = 0, colour = 0; float distance = 0; };
    virtual int paintNearest(bool, Entity, int, uint32_t, PaintPick*) { return -1; }
    // W19: thumbGet (KIND "vehicle" or "weapon", KEY as catalogGet gives it, SIZE 16 to 1024): a texture id for drawImage (0
    // is one), -2 while it is made, -1 failed (*WHY is thumbGetError's text), -3 not in this ViceHook. The range is the export's to check.
    virtual int thumb(const std::string&, const std::string&, int, std::string*) { return -3; }
    // B14: phoneScreenShow (a recorded layer is the in-game phone's screen, 0 gives the game's own back): 1 done, 0 refused (no
    // such layer, or the phone can't be drawn on here), -1 not in this ViceHook. phoneScreenOpen: 1 open, 0 not, -1 not in this ViceHook.
    virtual int phoneShow(int) { return -1; }
    virtual int phoneOpen() { return -1; }
    // The ids of the game's tiles on the phone's home screen into IDS (1), none seen yet (0), not in this ViceHook (-1).
    virtual int phoneHome(std::vector<uint32_t>*) { return -1; }
    // The app that has focus on the phone's home screen into ID (1), none seen (0), not in this ViceHook (-1).
    virtual int phoneFocused(uint32_t*) { return -1; }
    // The game's tiles on the phone's home screen and their flags words (bit 0 is the badge), the same count and order, copied in one
    // pass: 1, none seen yet (0), not in this ViceHook (-1).
    virtual int phoneStatus(std::vector<uint32_t>*, std::vector<uint32_t>*) { return -1; }
    // W12: a mod's own pictures where the game shows its own. pictureDictionaryLoad: 1 loaded, 0 loading, -1 no such
    // dictionary, -2 not in this ViceHook. mapSpriteAdd: a sprite id, 0 refused, -1 not in this ViceHook. The swaps:
    // 1 done, 0 refused, -1 not in this ViceHook. The restores take one sprite or key (never 0, which is everyone's).
    virtual int pictureDictionaryLoad(const std::string&) { return -2; }
    virtual int64_t mapSpriteAdd(const std::string&, const std::string&) { return -1; }
    virtual int mapSpriteSwap(uint32_t, const std::string&, const std::string&) { return -1; }
    virtual void mapSpriteRestore(uint32_t) {}
    virtual int uiPictureSwap(uint64_t, const std::string&, const std::string&) { return -1; }
    virtual void uiPictureRestore(uint64_t) {}
    struct Mission { uint32_t node; std::string title, id, kind; int chapter, order; bool selfStart; };
    virtual std::vector<Mission> missions() { return {}; }
};

struct Item {
    enum Kind { ACTION, TOGGLE, CHOICE, LINK, INFO } kind = INFO;
    std::string label;
    int fn = -2;                  // a Lua function in the registry (LUA_NOREF: none)
    std::shared_ptr<bool> on;     // TOGGLE
    std::shared_ptr<int> value;   // CHOICE: 0-based here, 1-based in Lua
    std::vector<std::string> options;
    int page = -1;                // LINK: index into the mod's pages
};

struct Page {
    std::string title;
    std::vector<Item> items;
    int menu = -1;  // the menu's index for it: the menu keeps this
    bool settings = false;  // vh.page(title, "settings"): linked on the Lua mods page under the mod
};

struct Mod {
    std::string folder, name, version, author, minVersion;
    std::string repo;  // manifest.ini repo: owner/name on GitHub, whose latest release the Mods page compares
    bool switchedOff = false;  // switched off on the Mods page: listed, not run
    int minApi = 0;  // manifest.ini min_api: the vh.api level the mod needs
    uint64_t stamp = 0;  // its .lua files' names, sizes and times when it loaded: a change reloads it
    std::vector<int> markers;               // vh.marker_add: removed when the mod closes, reloads or is turned off
    std::vector<uint32_t> phoneApps;        // vh.phone_app_add: the same
    std::vector<int> sounds;                // vh.audio: stopped when the mod closes, reloads or is turned off
    std::vector<int> prompts;               // vh.hud.prompt: deleted the same way
    std::vector<uint32_t> labels;           // vh.text_label: given back to the game the same way
    std::vector<uint32_t> timecycleVars;    // vh.timecycle_var_set: given back the same way
    std::vector<int> keyClaims;             // vh.input_claim: released the same way
    std::vector<int> layers;                // vh.layer_begin: freed the same way
    bool recording = false;                 // between vh.layer_begin and vh.layer_end
    int clips = 0;                          // vh.draw.clip boxes still open: closed when the function returns
    bool maskClips = false;                 // they are masks (a ViceHook without clipBegin)
    std::vector<int> inputOwners;           // vh.input_owner: popped when the mod closes
    struct ShopChange { uint32_t shop, item, category; bool added; };
    std::vector<ShopChange> shopChanges;    // vh.shop_item_add/remove: only pairs this mod changed, undone the same way
    struct Bone { Entity ped; int tag; };
    std::vector<Bone> bones;                // vh.bone_rotation: one per (ped, tag), given back the same way
    struct Swap { bool ui; uint64_t key; };
    std::vector<Swap> swaps;                // vh.map_sprite*, vh.ui_picture_swap: one per (kind, key), given back the same way
    struct Choice { int id; std::vector<int> prompts; int hint; };  // vh.hud.choices: its prompts are in PROMPTS too
    std::vector<Choice> choices;
    int nextChoice = 1;
    bool trial = false;
    double frameMs = 0;                     // its Lua time in the frame being counted
    double avgMs = 0, maxMs = 0;            // per frame: an average over about a second, the most in the last 2 s
    uint64_t maxAt = 0;
    bool slowSaid = false;                  // the over-5-ms warning, once per load  // loading an edit while the last good version runs: a failure is not shown as "turned off"
    std::wstring dir;
    // Built into ViceMenu (addBuiltin): its manifest.ini and main.lua come from these; its folder holds only what it
    // saves (store.json), made on the first write.
    const char* builtinManifest = nullptr;
    const char* builtinMain = nullptr;
    bool builtin() const { return builtinMain != nullptr; }
    lua_State* L = nullptr;
    bool on = false;
    std::string error;  // why it is off
    std::vector<Page> pages;
    std::vector<int> frameFns;
    std::vector<std::pair<int, int>> keys;  // virtual-key code, function
    std::vector<int> keyFns;                // vh.on_key
    std::vector<int> unloadFns;             // vh.on_unload: run newest first before the mod closes for a reload
    int pixelTextures = 0;                  // made with vh.pixels (each a texture for good: at most 64)
    struct Timer { int id; uint64_t due, every; int fn; };  // vh.after (every 0), vh.every
    std::vector<Timer> timers;
    int nextTimer = 1;
    struct Wait { lua_State* co; int ref; uint64_t due; };   // a coroutine of the host in vh.wait
    std::vector<Wait> waits;
    std::vector<lua_State*> threads;        // the host's coroutines, running or waiting: vh.wait works in them
    struct EventSub { int id; std::string name; int fn; };  // vh.on ("*": every event)
    std::vector<EventSub> eventSubs;
    int store = -2;                         // vh.store: its table in the registry, read from store.json on first use
    int modules = -2;                       // require: what each module returned, by name (a table in the registry)
    std::vector<std::pair<std::string, int>> exports;  // vh.exports.<name> = function
    size_t mem = 0;
    int64_t budget = 0;
    class Host* host = nullptr;
};

class Host {
public:
    explicit Host(Game& game) : game_(game) {}
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // Loads every scripts\<mod>\main.lua under DIR, after closing the mods loaded before, and each mod built in with
    // addBuiltin unless DIR has a folder of its name (one of your own replaces it). Returns how many run.
    int loadAll(const std::wstring& dir);
    // A mod built into ViceMenu: FOLDER (its name under scripts\), its manifest.ini and main.lua texts (kept, not copied).
    void addBuiltin(const std::string& folder, const char* manifest, const char* main) { builtins_.push_back({folder, manifest, main}); }
    // The mods (folder names) the player switched off: loadAll lists them, reads their manifest, and runs none of them.
    void setOff(std::vector<std::string> folders) { off_ = std::move(folders); }
    // Every key going down or up (a virtual-key code, pad buttons too), as ViceMenu's keyboard handler gets it.
    // QUIET: the menu has the key (open, or typing), so vh.on_key is not told; key_down still sees it.
    void key(int vk, bool down, bool quiet);
    bool keyDown(int vk) const { return vk > 0 && vk < 256 && down_[vk]; }
    bool keyPressed(int vk) const { return vk > 0 && vk < 256 && pressed_[vk]; }
    // An event from the bus (or vh.emit without one), for vh.on handlers in the next frame.
    void event(const std::string& name, const std::string& json);
    // A running mod has a vh.on handler for NAME, or for "*".
    bool wantsEvent(const std::string& name) const;
    void frame();                         // events and keys since the last frame, timers, then every vh.on_frame
    // Reloads one mod from its files. While its last version runs, an edit that fails to load is dropped and that
    // version keeps running (false). Called by frame() when a mod's .lua files change (checked twice a second).
    bool reloadMod(size_t index);
    std::map<std::string, std::map<std::string, std::string>>& kept() { return kept_; }  // vh.keep, per mod, as JSON
    bool bound(int vk) const;             // a mod has a hotkey on VK
    bool hotkey(int vk);                  // runs them; false when none
    // A menu item was used: ACTION ran, TOGGLE flipped, CHOICE moved. GEN is generation() when the menu was built.
    void select(uint32_t gen, size_t mod, size_t page, size_t item);
    void answer(const std::string& text); // the reply to vh.ask_text
    void cancelAsk();

    std::vector<std::unique_ptr<Mod>>& mods() { return mods_; }
    Mod* find(const std::string& folder);
    const std::wstring& libDir() const { return libDir_; }  // scripts\lib: modules every mod can require
    Game& game() { return game_; }
    // Who swapped each picture last, by (ui picture, key): a map sprite is (false, sprite). A mod gives a picture back
    // only while it is still the one who swapped it.
    std::map<std::pair<bool, uint64_t>, const Mod*>& swapOwners() { return swapOwners_; }
    // The mod and its layer that are the phone's screen now (vh.phone.show; the last one wins), or no mod
    std::pair<const Mod*, int>& phoneOwner() { return phoneOwner_; }
    uint32_t generation() const { return gen_; }
    bool takeDirty() { bool d = dirty_; dirty_ = false; return d; }
    // page:open() and vh.back(): taken once by the menu. Open: mod and page index, -1 none.
    bool takeOpen(size_t* mod, size_t* page);
    bool takeBack() { bool b = back_; back_ = false; return b; }
    // ViceMenu.ini [lua] memory_mb: each mod's memory cap (8 to 1024 MB; 64 by default), from the next load.
    void setMemoryCap(size_t bytes) { memCap_ = bytes; }
    size_t memoryCap() const { return memCap_; }
    static constexpr double kSlowMs = 5.0;  // a mod above this per frame is named in the log and a notification
    // vh.ask_text: the menu shows its name page when this is set.
    bool takeAsk(std::string* title, std::string* start);

    // For the Lua functions (luahost.cpp).
    bool run(Mod& m, int nargs);  // calls the function under its NARGS arguments; turns the mod off when it fails
    void start(Mod& m, int fn);   // runs the function FN (a registry ref) in a coroutine of its own, where vh.wait works
    void markDirty() { dirty_ = true; }
    void requestOpen(Mod& m, size_t page);
    void requestBack() { back_ = true; }
    void requestAsk(Mod& m, const std::string& title, const std::string& start, int fn);
    // Closes every mod. REASON: their vh.on_unload functions get it first ("reload", "shutdown"); null runs none.
    void close(const char* reason = nullptr);
    // The console's "lua" line (F3): runs vicehook.lua.run's code, answers on vicehook.lua.result. Called by frame().
    void consoleRun(const std::string& json);

private:
    void unloading(Mod& m, const char* reason);
    void fail(Mod& m, const std::string& why);
    void resume(Mod& m, lua_State* co, int ref);
    void dropGameThings(Mod& m);  // its map markers, phone tiles and sounds
    bool load(Mod& m);

    Game& game_;
    std::vector<std::unique_ptr<Mod>> mods_;
    std::map<std::pair<bool, uint64_t>, const Mod*> swapOwners_;
    // Which mod's layer is on the phone's screen. The Mod* is only compared, never dereferenced: the mod may be gone by then.
    std::pair<const Mod*, int> phoneOwner_{nullptr, 0};
    struct Builtin { std::string folder; const char* manifest; const char* main; };
    std::vector<Builtin> builtins_;
    std::vector<std::string> off_;
    uint32_t gen_ = 0;
    bool dirty_ = false, back_ = false;
    long openMod_ = -1, openPage_ = -1;
    long askMod_ = -1;
    int askFn_ = -2;
    bool askNew_ = false;
    std::string askTitle_, askStart_;
    bool down_[256] = {}, pressed_[256] = {};
    std::vector<std::pair<int, bool>> keyQueue_;  // for vh.on_key, until the next frame
    std::vector<std::pair<std::string, std::string>> eventQueue_;
    std::wstring libDir_;
    std::map<std::string, std::map<std::string, std::string>> kept_;
    uint64_t watchedAt_ = 0;
    size_t memCap_ = 64u << 20;
};

// "0.9.0" -> 0x000900; 0 when it isn't a version.
uint32_t parseVersion(const std::string& s);

}  // namespace lh
