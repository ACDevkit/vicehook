// PlayStation pads' HID input reports turned into an XInput pad state (src/hidpad.cpp reads them; tests/hidpadtest.cpp
// checks this). Report layouts as the Linux hid-playstation driver reads them: DualSense (and Edge) over USB (report
// 0x01, 64 bytes) and Bluetooth (0x31 full, or 0x01 short before the full mode is asked for), DualShock 4 over USB
// (0x01) and Bluetooth (0x11). Face buttons by position: cross is A, circle B, square X, triangle Y.
#pragma once
#include <windows.h>
#include <xinput.h>

#include <cstddef>
#include <cstdint>

namespace hidpad {

constexpr uint16_t kSony = 0x054C;
enum Model { kNone, kDualSense, kDualShock4 };
inline Model modelOf(uint16_t vid, uint16_t pid) {
    if (vid != kSony) return kNone;
    if (pid == 0x0CE6 || pid == 0x0DF2) return kDualSense;  // DualSense, DualSense Edge
    if (pid == 0x05C4 || pid == 0x09CC || pid == 0x0BA0) return kDualShock4;  // DS4 v1, v2, wireless adapter
    return kNone;
}

inline SHORT axis(uint8_t v, bool flip) {  // 0..255, 128 centre (down is 255) to XInput's -32768..32767 (up positive)
    const int c = flip ? 127 - static_cast<int>(v) : static_cast<int>(v) - 128;
    const int s = c * 258;
    return static_cast<SHORT>(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
}

// Where a report's sticks, triggers and three button bytes are, or false for a report that holds no pad state
struct Layout {
    size_t sticks, l2, r2, b0, b1, b2;
};
inline bool layoutOf(Model m, const uint8_t* r, size_t n, Layout* out) {
    if (!n) return false;
    if (m == kDualSense) {
        if (r[0] == 0x01 && n >= 64) return *out = {1, 5, 6, 8, 9, 10}, true;    // USB
        if (r[0] == 0x31 && n >= 12) return *out = {2, 6, 7, 9, 10, 11}, true;   // Bluetooth, full
        if (r[0] == 0x01 && n >= 10) return *out = {1, 8, 9, 5, 6, 7}, true;     // Bluetooth, short
        return false;
    }
    if (m == kDualShock4) {
        if (r[0] == 0x01 && n >= 10) return *out = {1, 8, 9, 5, 6, 7}, true;     // USB, and Bluetooth short
        if (r[0] == 0x11 && n >= 12) return *out = {3, 10, 11, 7, 8, 9}, true;   // Bluetooth, full
        return false;
    }
    return false;
}

inline bool parse(Model m, const uint8_t* r, size_t n, XINPUT_GAMEPAD* out) {
    Layout L;
    if (!layoutOf(m, r, n, &L)) return false;
    XINPUT_GAMEPAD g{};
    g.sThumbLX = axis(r[L.sticks], false), g.sThumbLY = axis(r[L.sticks + 1], true);
    g.sThumbRX = axis(r[L.sticks + 2], false), g.sThumbRY = axis(r[L.sticks + 3], true);
    g.bLeftTrigger = r[L.l2], g.bRightTrigger = r[L.r2];
    const uint8_t b0 = r[L.b0], b1 = r[L.b1];
    static const WORD kHat[8] = {XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT,
                                 XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_RIGHT,
                                 XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT,
                                 XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_LEFT};
    WORD w = (b0 & 0x0F) < 8 ? kHat[b0 & 0x0F] : 0;
    if (b0 & 0x10) w |= XINPUT_GAMEPAD_X;  // square
    if (b0 & 0x20) w |= XINPUT_GAMEPAD_A;  // cross
    if (b0 & 0x40) w |= XINPUT_GAMEPAD_B;  // circle
    if (b0 & 0x80) w |= XINPUT_GAMEPAD_Y;  // triangle
    if (b1 & 0x01) w |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (b1 & 0x02) w |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (b1 & 0x10) w |= XINPUT_GAMEPAD_BACK;   // create / share
    if (b1 & 0x20) w |= XINPUT_GAMEPAD_START;  // options
    if (b1 & 0x40) w |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (b1 & 0x80) w |= XINPUT_GAMEPAD_RIGHT_THUMB;
    g.wButtons = w;
    *out = g;
    return true;
}

}  // namespace hidpad

// src/hidpad.cpp
void hidPadsStart();                          // the thread that finds and reads Sony pads
int hidPadsRead(XINPUT_GAMEPAD* out, int cap);  // the pads that sent a report in the last half second
