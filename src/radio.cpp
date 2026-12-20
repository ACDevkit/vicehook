// Radio stations of a plugin's own (radioStationAdd; sdk/inc/main.h), from B13's probes on build 1.0.2.1
// (work/b13-radio.md). The game builds a station from a record of its audio metadata: a 0x660-byte object made by the
// function after `mov ecx, 0x660` (the record kept at +0x360), put in the radio manager's array at +0x40 (count +0x840),
// counted and sorted again when +0x978 is set. The radio wheel's list of names and icons is at manager+0x08 (u16 count
// +0x10, room +0x12; 0x18 bytes each: {station hash, label hash, icon name64, 0}). A station of ours is a copy of
// Symphony FM's record under its own hash, with every reference emptied (0xFFFFFFFF, as the game's empty ones), so the
// game plays nothing on it; ViceHook plays the station's files with audioPlay while the player's radio is on it.
// A car's radio takes the first request of its list (+0x294 count, +0x298 data) when it has one: radioStationTune puts
// one there for our station.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {
constexpr uint32_t kSymphony = 0x52D5C2C4;  // joaat("radio_symphony_fm"): the record ours are copies of
constexpr size_t kRecord = 0x200, kEntry = 0x18, kListRoom = 64;

struct Station {
    uint32_t hash;
    HMODULE module;
    std::vector<std::wstring> tracks;
    uint8_t* object;  // shortcut: never freed (the game's radio may still point at it), a few KB per station added
    uint8_t* record;
};
std::mutex g_lock;  // the list; the game's structures are touched on the script thread only
std::vector<Station> g_stations;
uint8_t* g_list;  // our copy of the wheel's list, room kListRoom (the game's own has no room)
// The car radio's own first request, retuned in place: its station pointer swapped for ours and given back by untune.
// (A request of our own put in its list made the game hit a breakpoint when the car's menu switched the radio, with any
// station in it: B13, homePC b13c and three runs on this PC, 2026-12-19.)
struct Tuned { uint8_t* radio; uint8_t* request; uint8_t* was; uint8_t* object; } g_tuned;
int g_sound;
size_t g_track;
uint32_t g_hearing;

uint32_t joaatLower(const std::string& s) {
    uint32_t h = 0;
    for (unsigned char c : s) h += static_cast<unsigned char>(tolower(c)), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11, h += h << 15;
    return h;
}
uint8_t* manager() {
    const PatternResult& p = pattern(P_RADIO_MANAGER);
    uint8_t* m = nullptr;
    return p.at && memRead(p.at, &m, sizeof(m)) ? m : nullptr;
}
uint8_t* radioOf(uint8_t* mgr) {
    const PatternResult& p = pattern(P_RADIO_EMITTER);
    return p.at && mgr ? reinterpret_cast<uint8_t* (*)(uint8_t*)>(p.at)(mgr) : nullptr;
}
uint32_t hashOf(uint8_t* object) {
    uint8_t* rec = nullptr;
    uint32_t h = 0;
    return object && memRead(object + 0x360, &rec, 8) && rec && memRead(rec + 8, &h, 4) ? h : 0;
}
uint8_t* objectOf(uint8_t* mgr, uint32_t hash) {
    const int32_t n = *reinterpret_cast<int32_t*>(mgr + 0x840);
    for (int i = 0; i < n && i < 256; i++)
        if (uint8_t* s = reinterpret_cast<uint8_t**>(mgr + 0x40)[i]; hashOf(s) == hash) return s;
    return nullptr;
}
bool ready(const char* what) {
    if (!scriptCanWait()) return vhLog("%s: from a script only", what), false;
    const std::string off = patternNeed({P_RADIO_MANAGER, P_RADIO_BUILD, P_RADIO_EMITTER});
    if (!off.empty()) return vhLog("%s: off on this game build (%s not found)", what, off.c_str()), false;
    if (!manager()) return vhLog("%s: the radio isn't made yet", what), false;
    return true;
}
std::vector<std::wstring> tracksIn(const wchar_t* folder) {
    std::vector<std::wstring> out;
    if (!folder || !*folder) return out;
    WIN32_FIND_DATAW f;
    const std::wstring dir = folder;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return out;
    static const wchar_t* const kinds[] = {L".wav", L".mp3", L".flac", L".wma", L".m4a", L".aac"};
    do {
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const wchar_t* dot = wcsrchr(f.cFileName, L'.');
        for (const wchar_t* k : kinds)
            if (dot && !_wcsicmp(dot, k)) out.push_back(dir + L"\\" + f.cFileName);
    } while (FindNextFileW(h, &f));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}
void untune() {
    if (!g_tuned.radio) return;
    uint8_t* r = g_tuned.radio;
    uint8_t* data = nullptr;
    uint8_t* station = nullptr;
    // only while that request is still there and still ours: the game may have rebuilt its list since
    if (memRead(r + 0x298, &data, 8) && data == g_tuned.request && memRead(data, &station, 8) && station == g_tuned.object)
        memcpy(data, &g_tuned.was, 8);
    g_tuned = {};
}
bool removeLocked(uint8_t* mgr, uint32_t hash) {
    auto it = std::find_if(g_stations.begin(), g_stations.end(), [&](const Station& s) { return s.hash == hash; });
    if (it == g_stations.end()) return false;
    if (g_tuned.radio && g_tuned.object == it->object) untune();
    if (g_hearing == hash && g_sound) audioStop(g_sound), g_sound = 0, g_hearing = 0;
    uint8_t** arr = reinterpret_cast<uint8_t**>(mgr + 0x40);
    int32_t& n = *reinterpret_cast<int32_t*>(mgr + 0x840);
    for (int i = 0; i < n; i++)
        if (arr[i] == it->object) {
            memmove(arr + i, arr + i + 1, sizeof(*arr) * (n - i - 1));
            arr[--n] = nullptr;
            break;
        }
    uint16_t& ln = *reinterpret_cast<uint16_t*>(mgr + 0x10);
    for (int i = 0; i < ln; i++)
        if (*reinterpret_cast<uint32_t*>(g_list + i * kEntry) == hash) {
            memmove(g_list + i * kEntry, g_list + (i + 1) * kEntry, kEntry * (ln - i - 1));
            ln--;
            break;
        }
    *reinterpret_cast<uint8_t*>(mgr + 0x978) = 1;
    textLabelClearFor(hash);
    g_stations.erase(it);
    return true;
}
}  // namespace

VH_API uint32_t radioStationAdd(const char* id, const char* name, const wchar_t* folder) {
    if (!id || !*id || !name || !*name) return vhLog("radioStationAdd: an id and a name"), 0;
    if (!ready("radioStationAdd")) return 0;
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(_ReturnAddress()), &module);
    const uint32_t hash = joaatLower(id);
    uint8_t* mgr = manager();
    std::lock_guard<std::mutex> lock(g_lock);
    if (objectOf(mgr, hash)) return vhLog("radioStationAdd: %s is a station already", id), 0;
    uint8_t* symphony = objectOf(mgr, kSymphony);
    uint8_t* srcRecord = nullptr;
    if (!symphony || !memRead(symphony + 0x360, &srcRecord, 8) || !srcRecord) return vhLog("radioStationAdd: Symphony FM's station isn't there"), 0;
    const int32_t count = *reinterpret_cast<int32_t*>(mgr + 0x840);
    uint16_t& ln = *reinterpret_cast<uint16_t*>(mgr + 0x10);
    if (count >= 256 || ln >= kListRoom) return vhLog("radioStationAdd: no room for another station"), 0;
    uint8_t* record = static_cast<uint8_t*>(VirtualAlloc(nullptr, kRecord, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!record || !memRead(srcRecord, record, kRecord)) return vhLog("radioStationAdd: Symphony FM's record unreadable"), 0;
    memcpy(record + 8, &hash, 4);
    for (int o = 0x14; o < 0x34; o += 4)  // its references to the station's music, emptied (B13 try 5)
        if (*reinterpret_cast<uint32_t*>(record + o)) *reinterpret_cast<uint32_t*>(record + o) = 0xFFFFFFFF;
    for (int k = 0; k < 6; k++)
        *reinterpret_cast<uint32_t*>(record + 0x34 + k * 12) = 0xFFFFFFFF, *reinterpret_cast<uint32_t*>(record + 0x34 + k * 12 + 8) = 0;
    // the wheel's list: ours from now on, with room; the new entry borrows Symphony FM's icon
    uint8_t* list = *reinterpret_cast<uint8_t**>(mgr + 0x08);
    if (list != g_list) {
        if (!g_list) g_list = static_cast<uint8_t*>(VirtualAlloc(nullptr, kEntry * kListRoom, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!g_list) return 0;
        memcpy(g_list, list, kEntry * ln);
        *reinterpret_cast<uint8_t**>(mgr + 0x08) = g_list;
        *reinterpret_cast<uint16_t*>(mgr + 0x12) = static_cast<uint16_t>(kListRoom);
    }
    uint64_t icon = 0;
    for (int i = 0; i < ln; i++)
        if (*reinterpret_cast<uint32_t*>(g_list + i * kEntry) == kSymphony) icon = *reinterpret_cast<uint64_t*>(g_list + i * kEntry + 8);
    const PatternResult& b = pattern(P_RADIO_BUILD);
    auto alloc = reinterpret_cast<void* (*)(size_t)>(b.at + 10 + *reinterpret_cast<const int32_t*>(b.at + 6));
    auto build = reinterpret_cast<void (*)(void*, const void*)>(b.at + 29 + *reinterpret_cast<const int32_t*>(b.at + 25));
    uint8_t* object = static_cast<uint8_t*>(alloc(0x660));
    if (!object) return vhLog("radioStationAdd: the game gave no memory for it"), 0;
    build(object, record);
    uint8_t* e = g_list + ln * kEntry;
    memset(e, 0, kEntry);
    memcpy(e, &hash, 4), memcpy(e + 4, &hash, 4), memcpy(e + 8, &icon, 8);
    ln++;
    reinterpret_cast<uint8_t**>(mgr + 0x40)[count] = object;
    *reinterpret_cast<int32_t*>(mgr + 0x840) = count + 1;
    *reinterpret_cast<uint8_t*>(mgr + 0x978) = 1;  // the game counts and sorts the stations again
    textLabelSetFor(module, hash, name);
    g_stations.push_back({hash, module, tracksIn(folder), object, record});
    vhLog("radioStationAdd: %s (0x%08X) \"%s\", %zu tracks", id, hash, name, g_stations.back().tracks.size());
    return hash;
}

VH_API BOOL radioStationRemove(uint32_t station) {
    if (!ready("radioStationRemove")) return FALSE;
    std::lock_guard<std::mutex> lock(g_lock);
    return removeLocked(manager(), station) ? TRUE : FALSE;
}

// The wheel's icon of one of ours: a UI picture's name64
VH_API BOOL radioStationIcon(uint32_t station, uint64_t icon) {
    if (!ready("radioStationIcon")) return FALSE;
    uint8_t* mgr = manager();
    std::lock_guard<std::mutex> lock(g_lock);
    if (std::none_of(g_stations.begin(), g_stations.end(), [&](const Station& s) { return s.hash == station; })) return FALSE;
    const uint16_t ln = *reinterpret_cast<uint16_t*>(mgr + 0x10);
    for (int i = 0; i < ln; i++)
        if (*reinterpret_cast<uint32_t*>(g_list + i * kEntry) == station) return memcpy(g_list + i * kEntry + 8, &icon, 8), TRUE;
    return FALSE;
}

// The player's car radio to STATION (any of the game's, or ours), as the car's own request list asks for it; 0 gives
// the car its own choice back
VH_API BOOL radioStationTune(uint32_t station) {
    if (!ready("radioStationTune")) return FALSE;
    uint8_t* mgr = manager();
    std::lock_guard<std::mutex> lock(g_lock);
    untune();
    if (!station) return TRUE;
    uint8_t* object = objectOf(mgr, station);
    uint8_t* radio = radioOf(mgr);
    if (!object || !radio) return vhLog("radioStationTune: %s", object ? "no radio playing for the player" : "no such station"), FALSE;
    // A car's radio takes the first request of its list (+0x294 count, +0x298 data, 0x18 bytes each, the station
    // pointer first): its own one, retuned in place
    uint32_t count = 0;
    uint8_t* data = nullptr;
    uint8_t* was = nullptr;
    if (!memRead(radio + 0x294, &count, 4) || !memRead(radio + 0x298, &data, 8) || !count || !data || !memRead(data, &was, 8))
        return vhLog("radioStationTune: the car's radio has no request of its own to retune"), FALSE;
    memcpy(data, &object, 8);
    g_tuned = {radio, data, was, object};
    return TRUE;
}

// The station the player's radio plays now, 0 for none
VH_API uint32_t radioStationNow() {
    uint8_t* mgr = manager();
    uint8_t* radio = mgr && pattern(P_RADIO_EMITTER).at ? radioOf(mgr) : nullptr;
    uint8_t* cur = nullptr;
    return radio && memRead(radio + 0x1C0, &cur, 8) ? hashOf(cur) : 0;
}

// Whether the player's radio is switched on. Its station at +0x1C0 stays the selected one when it's off; the u32 at
// +0x200 is 1 while it's on and 2 while it's off (B13: read before and after the car menu's TURN ON / TURN OFF, live
// larp 2026-12-19). shortcut: one on-off-on sequence seen; anything but 1 is taken as off.
bool radioOn() {
    uint8_t* mgr = manager();
    uint8_t* radio = mgr && pattern(P_RADIO_EMITTER).at ? radioOf(mgr) : nullptr;
    uint32_t state = 0;
    return radio && memRead(radio + 0x200, &state, 4) && state == 1;
}

// Each frame, on the script thread: while the player's radio is on and on one of ours, its files play one after another
void radioTick() {
    if (g_stations.empty() && !g_sound) return;
    const bool on = radioOn();
    const uint32_t now = on ? radioStationNow() : 0;
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = std::find_if(g_stations.begin(), g_stations.end(), [&](const Station& s) { return s.hash == now; });
    if (it == g_stations.end() || it->tracks.empty()) {
        if (g_sound) {
            audioStop(g_sound), g_sound = 0;
            vhLog("radio: 0x%08X stops (%s)", g_hearing, on ? "another station" : "the radio is off");
            g_hearing = 0;
        }
        return;
    }
    if (g_hearing != now) g_track = 0, g_hearing = now, g_sound ? (audioStop(g_sound), g_sound = 0) : 0;
    if (g_sound && audioPlaying(g_sound) == 1) return;
    g_sound = audioPlay(it->tracks[g_track % it->tracks.size()].c_str(), 1.0f, FALSE);
    vhLog("radio: %ls plays on 0x%08X", it->tracks[g_track % it->tracks.size()].c_str(), now);
    g_track++;
}

// A plugin's stations go when it is unloaded (on the script thread, through the tick: see core.cpp)
void radioDrop(HMODULE module) {
    uint8_t* mgr = manager();
    std::lock_guard<std::mutex> lock(g_lock);
    for (size_t i = g_stations.size(); i-- > 0;)
        if (g_stations[i].module == module && mgr) removeLocked(mgr, g_stations[i].hash);
}
