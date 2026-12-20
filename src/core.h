#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

void vhLog(const char* fmt, ...);
// The last 512 log lines (each cut to 2048 bytes), numbered from 1: those after AFTER go into OUT. Returns the last number.
uint64_t logHistory(uint64_t after, std::vector<std::pair<uint64_t, std::string>>* out);
// visehost.cpp: VISE plugins (an .asi exporting vise_plugin_init). viseLoad is false for any other module.
bool viseLoad(HMODULE module, const char* name);
void viseUnload(HMODULE module);    // before the module goes: its vise_plugin_shutdown, then its callbacks
const void* viseHostOf(HMODULE module);  // tests: the vise_host_api_v1 that module got
// shvihost.cpp: ScriptHook VI plugins (an .asi exporting shvi_plugin_load). shviLoad is false for any other module.
bool shviLoad(HMODULE module, const char* name);
void shviUnload(HMODULE module);    // before the module goes: its shvi_plugin_unload, then its callbacks
bool scriptKill(void (*main)());    // the script running MAIN ends at its next wait
bool eventEmitFrom(const char* name, const char* json, HMODULE skip);  // eventEmit, not delivered to SKIP's subscriptions
bool inputBlocked(uint32_t what);   // a VH_BLOCK_* is held now (ViceMenu open holds the keyboard)
bool overlayClientSize(float* w, float* h);  // the game window's client area in pixels; false before it is found
void overlaySizeForTest(float w, float h);  // tests: overlayClientSize answers this (0: the real window)

// core.cpp
struct NativeInfo {
    uint64_t id;
    const char* name;
    const char* params;  // one letter per parameter: i int, h hash, f float, b bool, a any, e entity, v vector3
    const char* ret;     // "" none, a parameter letter, or "cN" for N raw cells
    const char* confidence;
};
struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc;
    int32_t retc;
};
using Handler = void (*)(NativeContext*);
const NativeInfo* nativeInfo(uint64_t id);
const NativeInfo* nativeByName(const std::string& upper);
const NativeInfo* nativeTable(size_t* count);
void* nativeHandler(uint64_t id);  // the bound handler (hooks may sit in front of it), or null
bool scriptCanWait();               // a script fiber runs on the tick thread (not an unload handler)
bool scriptCanCall();               // natives run here: the tick thread with a script current (fiber, unload handler, asScript)
bool onScriptThread();              // the tick thread: a script fiber, a keyboard handler, ViceHook's own tick work
bool nativeHooked(uint64_t id);    // ViceHook's own tick hook is on this native
uint8_t* gameBase();
const std::wstring& vhDir();       // folder of ViceHook.dll
// rpfmods.cpp: vicerpf.exe run with ARGS and waited for (its output in OUTPUT, the game's folder in GAME, empty when not
// found). The exit code, or -1 when there is no vicerpf.exe or it didn't start.
int vicerpfRunNow(const std::vector<std::wstring>& args, std::string* output, std::wstring* game);
// catalog.cpp: does a part suit a model (1, 0, -1 can't tell), and a wheel step's value by field hash
int catalogPartFits(uint64_t model, uint32_t part);
bool catalogPartValue(uint32_t part, uint32_t field, float* out);
void requestReload();              // plugins reload at the end of this tick
// Runs FN(ARG) on the tick thread as MODULE's script (null: ViceHook's own), so it may call natives but not wait.
void asScriptOf(HMODULE module, void (*fn)(void*), void* arg);
// events.cpp: GAME: also raise the built-in game events (a frame with the player in the world).
void eventsTick(bool game);
void eventsDrop(HMODULE module);   // a plugin's subscriptions, when it is unloaded
bool eventsWantMission();          // someone subscribes to mission_started or mission_ended by name (not "*")
// present.cpp: the game's frame. The overlay's setting ([overlay] in_frame), whether its picture goes into the frame
// now (frames seen), its picture (null: nothing drawn), and a plugin's present callbacks when it is unloaded.
void frameInFrameSetting(bool on);
bool frameInFrameNow();
void winmacStart();  // present.cpp: WinMac's Metal-mode overlay calls, when the game's executable has them
void framePicture(const uint32_t* px, int bw, int bh, RECT box, int cw, int ch);
// overlay.cpp: this frame's drawBlur rectangles (0..1 of the window; strength a fraction of its height), which
// present.cpp blurs in the game's frame under the overlay's picture
struct OverlayBlur { float x, y, w, h, strength; };
void overlayBlurRects(std::vector<OverlayBlur>* out);
void overlayLayerStop();  // ends a layerBegin left open on this thread (a script that waited, a Lua mod that failed)
void phonePictureSet(const uint32_t* px, int w, int h);  // present.cpp: the picture of the phone's layer (512 x 1024 premultiplied BGRA), px null: none
std::string phoneScreenStatus();                          // present.cpp: the console's `phone`
bool phoneScreenLayer(int layer);                         // overlay.cpp: which recorded layer is the phone's screen, 0 none
bool frameShot();  // the next frame presented, the overlay in it, goes to ViceFrame.png (hooks Present if not yet)
void frameDrop(HMODULE module);
void menuDrop(HMODULE module);     // menuapi.cpp: a plugin's menu pages, when it is unloaded
void hooksDrop(HMODULE module);    // hooks.cpp: a plugin's hooks, when it is unloaded
// textlabel.cpp: text labels at run time. OWNER null is ViceHook's own (its labels stay through a reload).
bool textLabelSetFor(HMODULE owner, uint32_t hash, const char* text);
void textLabelClearFor(uint32_t hash);
void textLabelsDrop(HMODULE module);  // a plugin's labels, when it is unloaded
void texturesDrop(HMODULE module);    // a plugin's texture swaps, when it is unloaded
std::string texturesText();           // the storage hook and each swap, for the console
struct TextureChunk { uint64_t offset; uint32_t stored, size; std::string file; };
std::vector<TextureChunk> textureChunksParse(const std::string& json);  // vicerpf's chunks.json (texture encode)
void texturesStart();                 // at the start: the storage factory's OpenFile hooked
int textureSwapAddFor(HMODULE owner, const char* store, uint64_t offset, uint32_t storedSize, uint32_t size, const void* bytes);
void textureFileForTest(const void* object, const char* path);  // selftest: a file object's path, as OpenFile gave it
const void* textureSwapForTest(const void* request, void* copy);  // selftest: the request as the hook hands it on
uint32_t textLabelAsked(uint32_t hash);  // how many times the game looked up a label set here (0 for one that isn't)
bool stoodDown();                  // an anti-cheat module was seen: ViceHook does nothing more
void pluginFault(HMODULE module, const char* what);  // a plugin's code faulted: the third time it is switched off
void pluginFaultLater(HMODULE module);  // the same from any thread: counted at the start of the next tick
void pluginFaultsDrain();            // counts them (the tick)
void pluginTime(HMODULE module, double ms);  // time spent in a plugin's code this tick
std::string pluginTimesText();       // the console's perf: each plugin's time per frame
std::string hookKeyText(int which);  // ViceHook's VH_KEY_* key by name: "`", "Insert", "0", "none"
extern thread_local bool t_ours;   // set while ViceHook or a plugin is the caller: the tracer skips those calls
int cellsOf(const char* type);     // cells a parameter or return type takes
// The game builds ViceHook knows (core.cpp kBuilds).
// A native whose id changed in a build: FROM is its id in 1.0.2.1 (natives.h, plugins), TO its id in that build.
struct NativeRemap { uint64_t from, to; };
struct BuildInfo {
    uint32_t timestamp;
    const char* name;
    bool story;
    const NativeRemap* remap = nullptr;  // filled when a second build exists: the matcher waits for one
    size_t remaps = 0;
};
// Binds each FROM to TO's handler, for a FROM this build has no handler of its own. Returns how many it bound.
size_t applyNativeRemap(const NativeRemap* remap, size_t count);
const BuildInfo* knownBuild();     // this game's row, or nullptr for a build ViceHook does not know
// flow.cpp: the game's own grant of an award into an inventory, as the scripts make it (_0xD164F9540BA81328 with a
// request object); ATTRS are the award's attributes (0x5A4BCFC9 the amount, for a cash award), none for one that gives
// items. Script fiber only. Its transaction id, or 0 and WHY.
struct GrantAttr { uint32_t attribute; float value; };
uint32_t grantAward(uint32_t inventory, uint32_t award, const GrantAttr* attrs, int n, std::string& why);
bool storyLayoutKnown();           // flow, cash and tasktypes know this build's script programs

// Timings: with ViceHook.ini [debug] perf_log=1, or a plugin's setPerfLog(TRUE), the game thread's share (keys and
// pads, plugins, the end of the frame) is timed and logged every 10 s.
extern std::atomic<bool> g_perfLog;
double perfMs();  // a steady clock in milliseconds (QueryPerformanceCounter)
struct PerfStat {
    double sum = 0, max = 0;
    long n = 0;
    void add(double ms) {
        sum += ms;
        if (ms > max) max = ms;
        n++;
    }
    double avg() const { return n ? sum / n : 0; }
};

// overlay.cpp
void overlayStart();
void overlaySnapshot();    // the next overlay frame drawn is saved as ViceOverlay.png
void overlayPreloadStop(); // ends preloadTextures' worker and waits for it (a plugin reload); a preload starts it again
void overlayBeginFrame();  // script thread, before scripts run
void overlayToasts();      // script thread: adds the notifications still showing to this frame
void overlayEndFrame();    // script thread, after: publishes the frame's draw list
std::string overlayViewText();  // the console's view line: in front, in plain view or held, and by what
bool overlayGameInView();  // ours in front, or the game in plain view with another program in front (pads count then)

// input.cpp
void inputStart();         // after MH_Initialize
bool keyDownRaw(int vk);   // never blocked
WORD padButtonsRaw();      // XINPUT_GAMEPAD_* of every pad (XInput and the layer's SDL 3), never blocked
uint8_t padTriggersRaw();  // bit 0 left, bit 1 right trigger pressed
void inputEndFrame();
LRESULT mouseHookForTest(WPARAM msg, MSLLHOOKSTRUCT* m, bool (*over)(POINT), bool (*held)(POINT*) = nullptr);  // selftest: the mouse hook's rules
bool pointerStep(bool active, LONG w, LONG h, float* x, float* y);  // getMouseState's own pointer (selftest)
PerfStat inputPerfTake();  // the pad polling timed since the last call (perf_log)
void inputKeySourceForTest(SHORT(WINAPI* fn)(int));  // tests only: stands in for the original GetAsyncKeyState
// XINPUT_GAMEPAD_* BUTTONS held for MS on pad slot 0 (also where no pad is), for the game, SDL readers and plugins
void padPress(WORD buttons, DWORD ms, const int16_t* axes = nullptr);  // axes: LX, LY, RX, RY, up and right positive
constexpr WORD kPadLT = 0x0400, kPadRT = 0x0800;  // padPress only: the triggers, on two bits XInput leaves unused
WORD padPressedNow();               // the buttons padPress holds down now
void padPressSay();                 // once a press is over: logs how often the layer read the pad meanwhile
void padConnect();                  // slot 0 reads as a connected pad from now on (padPress does it too)
// A key held down for MS for plugins (ViceMenu) as if typed in the game, focus or not: for test scripts (the
// console's and the pipe's "key"). The game itself doesn't get it.
void keyPress(int vk, DWORD ms);
bool keyPressedNow(int vk);
bool keyPressedPoll(int vk);        // the key poll's view: also down once more if no poll saw the press yet
DWORD inputPadHookForTest(DWORD slot, void* xinputState, void* originalGetState);  // tests: hkPad over ORIGINAL
void copyUtf8(char* out, int cap, const char* s);  // S into OUT (CAP bytes with the 0), cut at a whole UTF-8 character
struct _XINPUT_STATE;
using PadSourceForTest = DWORD(WINAPI*)(DWORD, _XINPUT_STATE*);
PadSourceForTest inputPadSourceForTest(PadSourceForTest fn);  // tests only: stands in for XInputGetState, returns the old one
void inputPadPollForTest(ULONGLONG now);                       // tests only: one frame of pad polling at time now
void saveGiveUpForTest(DWORD ms);  // tests only: how long a refused held save is retried (trace.cpp)

int nativeLastFault();             // the exception code of the last nativeCall, 0 when it returned
uint64_t* nativeCallUncounted(); // nativeCall for the console: no fault cutoff, its faults don't count

// console.cpp
void consoleStart();
bool consoleOpen();
void consoleToggle();
void consoleKey(int vk);   // a key went down while the console is open
void consolePrint(const std::string& line);
// Runs LINE as if typed into the console (script thread): the lines it printed, each with true for an error.
std::vector<std::pair<std::string, bool>> consoleRunCaptured(const std::string& line);
std::string consoleLuaPayload(const std::string& line, int id, std::string* mod, std::string* err);
std::vector<std::string> consoleMenuLines();
// A "pad" or "key" line run at once on the calling thread (any): false for any other line. TEXT the answer, OK false
// for an error. The pipe uses it so those two answer while scripts are held (the pause menu).
bool consolePress(const std::string& line, std::string* text, bool* ok);
// pipe.cpp: the control pipe ([pipe] on = 1 in ViceHook.ini). pipeRun runs the lines that wait (the console's script).
void pipeStart(const std::wstring& name);
void pipeRun();
// Cells as the types say (a parameter letter string, or a return type); raw hex when the cells don't fit.
std::string formatCells(const char* types, const uint64_t* cells, int count);
std::vector<std::string> consoleTokens(const std::string& line);
// Argument cells for a native's parameter letters from args[first..]. Words that need the game
// (me, veh, here, $1, &0) go through lookup, which fills up to two cells or returns false.
bool consoleArgs(const char* params, const std::vector<std::string>& args, size_t first,
                 const std::function<bool(const std::string& word, char type, uint64_t out[2])>& lookup,
                 std::vector<uint64_t>& cells, std::string& error);

// patterns.cpp: engine functions and globals that are not natives, found by byte pattern (none by fixed address)
enum EnginePattern { P_PIN, P_UNPIN, P_SCRIPT_CALL, P_NEWOBJ, P_YOUNG_SPACE, P_OLD_SPACE, P_AUTOSAVE_JOB, P_OUTFIT_REQUEST, P_PAY_CREDIT, P_NO_TRANSACTION,
                     P_LOCAL_INVENTORY, P_PAY_OUT, P_PED_POOL,
                     P_VEHICLE_POOL, P_OBJECT_POOL, P_ENTITY_HANDLE, P_PICKUP_RESOLVE, P_ITEM_DEFINITION,
                     P_OBJECTIVE_SET, P_OBJECTIVE_CLEAR, P_HINT_BUILDER, P_SUBTITLE_ADD, P_SUBTITLE_REMOVE,
                     P_SUBTITLE_DATA, P_TIP_CTOR, P_TOAST_CTOR, P_PROMPT_LOOKUP,
                     P_PROMPT_SET_TEXT, P_BLIP_POOL, P_TEXT_LOOKUP, P_TEXT_OF_LABEL, P_INVENTORY_FOR_EACH, P_ITEM_LOOKUP, P_INVENTORY_READY,
                     P_TC_VARS, P_TC_MANAGER, P_TC_PUSH, P_NEW_ARRAY, P_SHOP_CATALOG,
                     P_ENTITY_REF, P_SKELETON, P_POSE_PASS, P_POSE_LOCAL,
                     P_TXD_IMAGE, P_UI_STORE_IMAGE, P_SPRITE_RECORD, P_PLATE_SETUP,
                     P_RADIO_MANAGER, P_RADIO_BUILD, P_RADIO_EMITTER, P_COUNT };
struct PatternResult {
    const char* name;
    uint8_t* at;  // the function or global; null unless the pattern matched exactly once
    int matches;  // in the image's executable sections (at most 16 counted)
};
bool supportBundleMake(std::string* path, std::string* why);  // bundle.cpp: the support zip, written next to ViceHook.dll
void timecycleTick();       // spawn.cpp: the set time-cycle variables, listed for the game each frame
void timecycleVarsDrop();  // on reload
void shopItemsDrop();      // spawn.cpp: the shops' item lists back as the game had them, on reload
int checkingStacks();       // spawn.cpp, script thread: how many cash stacks BuckMe checking has (0: not open yet), -1 when unreadable
uint64_t vehiclePointer(uint64_t ha, uint64_t hb);  // spawn.cpp, script thread: the engine object of a vehicle by its handle (the pool walked), 0 when not found
void bonePosesTick();      // pose.cpp, script thread: each turned bone's ped found again
void pedDressTick();       // peddress.cpp, script thread: the peds the game dressed last frame, and ped_dressed
void pedDressOwn(uint64_t pedA, uint64_t pedB);  // peddress.cpp: around ViceHook's own outfitApply of a ped (its handle), so it isn't counted
void updatesTick();           // updates.cpp, each frame: the update check, when the player said yes
void bonePosesDrop();      // pose.cpp: every turned bone back to its animation, on reload
void handlingDrop();       // handling.cpp, script thread: every vehicle back on its model's handling, on reload
void handlingTick();       // handling.cpp, script thread: set masses written again each frame
// selftest: stands in for the game's lookup, component and DOES_ENTITY_EXIST (a null lookup undoes it)
void handlingFakeForTest(uint8_t* lookup, uint8_t* has, uint8_t* comp, uint32_t objId, uint32_t data, bool (*alive)(uint64_t, uint64_t));
void radioTick();          // radio.cpp, script thread: the files of the station of ours the player hears
void radioDrop(HMODULE module);  // radio.cpp: a plugin's stations, when it is unloaded
bool handlingDecode(uint8_t* h, uint32_t* objId, uint32_t* data, uint8_t** lookup, uint8_t** has, uint8_t** comp, const char** why);
void picturesDrop();       // picture.cpp, script thread: the mod's pictures out of the game's lookups, on reload
bool spriteRecordRewrite(uint8_t* record, size_t size, uint64_t dictionary, uint32_t texture, int* dict, int* tex);  // picture.cpp
void patternsResolve(uint8_t* base);  // searches the image at BASE; logs each result
const PatternResult& pattern(EnginePattern p);
// "" when every pattern in NEED resolved, else a line saying which did not (the feature is off).
std::string patternNeed(std::initializer_list<EnginePattern> need);
std::string keyName(int vk);              // core.cpp: "F7", "Insert", "`"
void inputClaimsDrop(HMODULE module);
// keyclaims.cpp, the input owners (B30): the top owner's VH_BLOCK_* (0 with none), whether MODULE has an owner in the
// stack but not the top one (its key presses and input reads are held back), and a plugin's owners on reload
std::wstring vicerpfExe();  // rpfmods.cpp: where vicerpf.exe is, as the vicerpf mods find it ("" for nowhere)
// core.cpp: what a plugin's manifest (B33, <name>.manifest.ini beside FILE in DIR) asks for that isn't here, as
// "needs ..." text; "" for none or no manifest. HOOK is this ViceHook's version (0xMMmmpp), SELF its module.
std::string pluginNeeds(const std::wstring& dir, const std::wstring& file, uint32_t hook, HMODULE self);
void entityOwnersTick();  // entityowners.cpp: once a second, the tags of entities that are gone go (B32)
uint32_t inputOwnersBlock();
bool inputOwnerWithheld(HMODULE module);
void inputOwnersDrop(HMODULE module);
// The module CODE (an address in it) belongs to, or null
inline HMODULE moduleOf(const void* code) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(code), &m);
    return m;
}     // keyclaims.cpp: a plugin's key claims, on reload
// gamefields.cpp: for selftest, one field decoded against the running image (no cache)
bool gameFieldDecode(const char* name, uint32_t* offset, uint8_t** getter, uint8_t** lookup, const char** why);

// spawn.cpp: the game's TLS slot, found rather than assumed (it differs between VIctory runs and darner)
uint64_t vhScriptProgram();  // the calling script program, or 0
uint8_t* vhGameBlock();      // the game's TLS block for this thread, or null

// vehparts.cpp: what the add-a-part native's code says (addresses in the game; offsets in its part component)
struct VehPartsCode {
    uint8_t *lock, *lockFn, *unlockFn;  // the natives' lock and its two functions
    uint8_t* lookup;                    // entity -> object
    uint32_t objId;                     // offset of the object's component id
    uint8_t* comp;                      // component id -> part component
    uint8_t *catalogue, *recordBase;    // globals: the part catalogue, the base its record offsets add to
    uint8_t* apply;                     // puts one catalogue record on
    uint8_t* remove;                    // takes a part off by id (the remove-a-part native's)
    uint32_t count, list, pendingAdd, pendingRemove;
};
bool vehPartsDecode(uint8_t* addPartHandler, uint8_t* removePartHandler, VehPartsCode* out, const char** why);
// The natives' lock is recursive: its first 8 bytes hold the owner's game thread id in the top half, and a count says
// how often the owner took it. A native that faults after taking it would leave it held, and the game's next native
// would wait for it for ever. nativeLockHeld is how often this thread holds it now (0: not), nativeLockReleaseTo
// gives it back down to HELD and returns how many times it did. Off (0) when the lock's code is not the shape known.
uint32_t nativeLockHeld();
int nativeLockReleaseTo(uint32_t held);
// What the two above read, from the lock function's code (mov edi, [rax + owner]; inc dword [rsi + count]).
bool nativeLockOffsets(const uint8_t* lockFn, uint32_t* ownerOff, uint32_t* countOff);
// The release itself, for tests: LOCK as described, ME this thread's game id, UNLOCK the game's release function.
int nativeLockReleaseWith(uint8_t* lock, uint32_t countOff, uint32_t me, uint32_t held, void (*unlock)(uint8_t*));

// trace.cpp: each returns a line for the console
std::string traceNatives(const std::string& pattern);  // a NAME, a NAME_PREFIX*, or 0x<id>
std::string traceCountStart(int seconds);
std::string traceFindStart(const std::vector<std::string>& values);  // log calls passing or returning a value
std::string traceStop();
std::string traceStatus();
void watchersDrop();       // script thread, a reload: forgets every plugin's nativeWatch watcher
void mapMarkersDrop();     // script thread, a reload: removes every marker of mapMarkerAdd and mapMarkerAddForEntity
void mapMarkersTick();     // script thread: moves each marker of mapMarkerAddForEntity to its entity
void traceTick();          // script thread: ends a count when its time is up
// audio.cpp: sound for plugins and Lua mods
void audioTick();          // script thread: audioPlayAt's volumes, from where the game camera is now
void audioDropAll();       // a reload: stops every sound
bool audioReady();         // XAudio2 and Media Foundation started (getHookFeature)
float audioGain(float d, float range);  // audioPlayAt: how loud, of its own volume, D metres from the spot

// flow.cpp: the console's "flow" command (story flow runner and controller: status, nodes, post a node event,
// stop/start, the game's flow jump)
std::vector<std::pair<std::string, bool>> flowCommand(const std::vector<std::string>& t);
std::string storyCash();   // script fiber: runs the "playercash" story cheat; "" or why not
void phoneAppsDrop();      // script thread, a reload: forgets every plugin's phoneAppAdd tile
int phoneListCount(uint64_t list, uint32_t* lastId);  // selftest: the app list's shape check
void flowTick();           // script thread: reports a flow jump's outcome when the controller is no longer busy
