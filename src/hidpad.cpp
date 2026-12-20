// PlayStation pads read from their HID reports, for layers that read them that way themselves (LarpCity's larp: no
// SDL3.dll, it opens the DualSense through hid.dll), so plugins get them there too. Windows gives every open handle of a
// HID device its own copy of each input report: reading here takes nothing from the layer. A thread of its own looks
// for Sony pads every 2 s and reads each one; input.cpp merges what it last read. These presses can't be kept from the
// game: the layer reads the same device.
#define VICEHOOK_BUILDING
#include "hidpad.h"

#include <hidsdi.h>
#include <setupapi.h>

#include <atomic>
#include <algorithm>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core.h"

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "setupapi.lib")

namespace {
constexpr int kMax = 4;
struct Pad {
    std::wstring path;
    XINPUT_GAMEPAD state{};
    ULONGLONG at = 0;  // when a report last came
    bool open = false;
};
std::mutex g_lock;
Pad g_pads[kMax];

// Reads one pad until it goes (unplugged, or its handle fails); its slot is free again after
void readPad(int slot, std::wstring path, hidpad::Model model) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        static std::mutex said;
        static std::vector<std::wstring> paths;  // once per pad: the scan tries it again every few seconds
        bool first = false;
        {
            std::lock_guard<std::mutex> l(said);
            if (std::find(paths.begin(), paths.end(), path) == paths.end()) paths.push_back(path), first = true;
        }
        if (first)
            vhLog("input: a PlayStation pad (%s) was found but couldn't be opened for reading (error %lu%s): ViceHook can't "
                  "see its buttons", model == hidpad::kDualSense ? "DualSense" : "DualShock 4", static_cast<unsigned long>(err),
                  err == ERROR_SHARING_VIOLATION ? ", another program holds it alone" : "");
        std::lock_guard<std::mutex> lock(g_lock);
        g_pads[slot] = Pad{};
        return;
    }
    vhLog("input: PlayStation pad %d read from its HID reports (%s)", slot + 1, model == hidpad::kDualSense ? "DualSense" : "DualShock 4");
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    uint8_t buf[128];
    for (;;) {
        ResetEvent(ov.hEvent);
        DWORD got = 0;
        if (!ReadFile(h, buf, sizeof(buf), nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) break;
        if (WaitForSingleObject(ov.hEvent, 2000) != WAIT_OBJECT_0) {  // a quiet pad: still there?
            CancelIoEx(h, &ov);
            GetOverlappedResult(h, &ov, &got, TRUE);
            HIDD_ATTRIBUTES a{sizeof(a)};
            if (!HidD_GetAttributes(h, &a)) break;
            continue;
        }
        if (!GetOverlappedResult(h, &ov, &got, FALSE)) break;
        XINPUT_GAMEPAD g;
        if (!hidpad::parse(model, buf, got, &g)) continue;
        std::lock_guard<std::mutex> lock(g_lock);
        g_pads[slot].state = g, g_pads[slot].at = GetTickCount64();
    }
    CloseHandle(ov.hEvent);
    CloseHandle(h);
    vhLog("input: PlayStation pad %d: its HID reports stopped", slot + 1);
    std::lock_guard<std::mutex> lock(g_lock);
    g_pads[slot] = Pad{};
}

// Every Sony pad Windows has as a HID device, not read yet, gets a reader
void findPads() {
    GUID hid;
    HidD_GetHidGuid(&hid);
    HDEVINFO set = SetupDiGetClassDevsW(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA d{sizeof(d)};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hid, i, &d); i++) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &d, nullptr, 0, &need, nullptr);
        if (!need) continue;
        std::vector<uint8_t> mem(need);
        auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(mem.data());
        det->cbSize = sizeof(*det);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &d, det, need, nullptr, nullptr)) continue;
        const std::wstring path = det->DevicePath;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            bool have = false;
            for (auto& p : g_pads) have |= p.open && p.path == path;
            if (have) continue;
        }
        // Opened for no access only to ask what it is: that works even for devices others hold exclusively
        HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES a{sizeof(a)};
        const bool ok = HidD_GetAttributes(h, &a) != FALSE;
        CloseHandle(h);
        const hidpad::Model model = ok ? hidpad::modelOf(a.VendorID, a.ProductID) : hidpad::kNone;
        if (model == hidpad::kNone) continue;
        std::lock_guard<std::mutex> lock(g_lock);
        for (int s = 0; s < kMax; s++) {
            if (g_pads[s].open) continue;
            g_pads[s] = Pad{path, {}, 0, true};
            std::thread(readPad, s, path, model).detach();
            break;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
}
}  // namespace

void hidPadsStart() {
    std::thread([] {
        for (;;) {
            findPads();
            Sleep(2000);
        }
    }).detach();
}

// The pads that sent a report in the last half second; the count
int hidPadsRead(XINPUT_GAMEPAD* out, int cap) {
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> lock(g_lock);
    int n = 0;
    for (auto& p : g_pads)
        if (p.open && p.at && now - p.at < 500 && n < cap) out[n++] = p.state;
    return n;
}
