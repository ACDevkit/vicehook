// PhoneApp: an app of our own on the in-game phone. The tile comes from phoneAppAdd; the UI mod made by
// tools/make_mod.py opens our screen when the tile is selected, and shows its name while it has focus. The mod asks
// "does our tile have focus?" through one value this plugin publishes: ScriptDatastoreRoot.examplephoneapp.focus.
#include <atomic>

#include "natives.h"  // includes main.h, types.h and nativecaller.h

// The game's 32-bit hash of a lower-case name (joaat).
constexpr uint32_t joaat(const char* t) {
    uint32_t h = 0;
    for (; *t; t++) h += static_cast<unsigned char>(*t), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}

constexpr uint32_t kApp = joaat("examplephoneapp");   // our app id: any value no game app has
constexpr uint64_t kIcon = 0x7F76BAFA77B67264ull;     // name64 of APP_ICON_DEFAULT, the game's grey placeholder
constexpr uint64_t kPeek = 0x0D8086C86FDC8EFCull;     // EVENTS_UI_PEEK_MESSAGE(channel, out)
constexpr uint32_t kCellphone = joaat("cellphone"), kItemFocused = joaat("item_focused");
constexpr uint32_t kItemSelected = joaat("item_selected"), kTempExitScreen = joaat("temp_exit_screen");

static std::atomic<uint32_t> g_focused{0};  // the id of the phone item that has focus, from the game's own events

// Game thread, inside the phone script's own peek: a message is 3 cells, {u32 event | u32 index, u32 parameter, ..}.
// Copy and return: never peek or pop the channel yourself, that takes events from the game.
static void onPeek(uint64_t, const uint64_t* args, int argc, const uint64_t* ret) {
    if (argc < 2 || !ret || !(ret[0] & 0xFF) || static_cast<uint32_t>(args[0]) != kCellphone) return;
    uint64_t cell[2];
    __try {
        memcpy(cell, reinterpret_cast<const void*>(args[1]), sizeof(cell));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    const uint32_t event = static_cast<uint32_t>(cell[0]), param = static_cast<uint32_t>(cell[1]);
    if (event == kItemFocused) g_focused = param;
    // Sent when the phone closes and when going back from an app; going back is followed by a new ITEM_FOCUSED.
    else if (event == kItemSelected && param == kTempExitScreen) g_focused = 0;
}

static void scriptMain() {
    // Both are forgotten by a reload, so they are set up here and not in DllMain.
    if (!nativeWatch(kPeek, &onPeek) || !phoneAppAdd(kApp, kIcon)) {
        showNotification("PhoneApp: this ViceHook or game build can't add a phone app");
        return;
    }
    // A value the UI can bind to. Names are hashed as written: keep them lower-case, as the mod's paths are.
    Hash box = DATABINDING::_DATABINDING_ADD_DATA_CONTAINER_FROM_PATH_BY_HASH(0, joaat("examplephoneapp"));
    Hash focus = DATABINDING::_DATABINDING_ADD_DATA_BOOL_BY_HASH(static_cast<int>(box), joaat("focus"), FALSE);
    bool shown = false;
    for (;;) {
        if (bool now = g_focused == kApp; now != shown) {
            shown = now;
            DATABINDING::_DATABINDING_WRITE_DATA_BOOL(static_cast<int>(focus), shown);
        }
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module, scriptMain);
    else if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
