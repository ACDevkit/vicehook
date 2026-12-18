// PlayStation pads' HID reports to XInput (src/hidpad.h): each report layout, the d-pad, the face buttons by position,
// the sticks (up positive), and reports that hold no pad state. build/Release/hidpadtest.exe
#include "../src/hidpad.h"

#include <cstdio>
#include <cstring>

static int fails;
static void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    fails += !ok;
}

int main() {
    using namespace hidpad;
    expect(modelOf(0x054C, 0x0CE6) == kDualSense && modelOf(0x054C, 0x0DF2) == kDualSense, "DualSense and Edge are DualSense");
    expect(modelOf(0x054C, 0x09CC) == kDualShock4 && modelOf(0x045E, 0x0B12) == kNone, "DS4 is DualShock 4, an Xbox pad is none");
    uint8_t r[80];
    XINPUT_GAMEPAD g;
    // DualSense over USB: cross, d-pad down-left, R1, options; left stick full up, right stick full right, L2 half
    memset(r, 0, sizeof(r));
    r[0] = 0x01, r[1] = 128, r[2] = 0, r[3] = 255, r[4] = 128, r[5] = 128, r[6] = 0;
    r[8] = 0x20 | 5, r[9] = 0x02 | 0x20;
    expect(parse(kDualSense, r, 64, &g), "DualSense USB report parses");
    expect(g.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_RIGHT_SHOULDER |
                          XINPUT_GAMEPAD_START), "DualSense USB: cross is A, hat 5 is down-left, R1, options is Start");
    expect(g.sThumbLY > 32000 && g.sThumbLX == 0 && g.sThumbRX > 32000 && g.bLeftTrigger == 128 && g.bRightTrigger == 0,
           "DualSense USB: stick up is positive, right is positive, L2 as given");
    // DualSense over Bluetooth, full report: circle, d-pad none, L1, create
    memset(r, 0, sizeof(r));
    r[0] = 0x31, r[2] = r[3] = r[4] = r[5] = 128, r[9] = 0x40 | 8, r[10] = 0x01 | 0x10;
    expect(parse(kDualSense, r, 78, &g) && g.wButtons == (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_BACK) &&
               g.sThumbLX == 0 && g.sThumbLY == -258, "DualSense Bluetooth 0x31: circle is B, no d-pad at 8, L1, create is Back");
    // DualSense over Bluetooth, short report: square, triangle, d-pad up
    memset(r, 0, sizeof(r));
    r[0] = 0x01, r[1] = r[2] = r[3] = r[4] = 128, r[5] = 0x10 | 0x80 | 0;
    expect(parse(kDualSense, r, 10, &g) && g.wButtons == (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_DPAD_UP),
           "DualSense Bluetooth short: square is X, triangle Y, hat 0 is up");
    // DualShock 4 over Bluetooth 0x11 and USB 0x01: cross and R3
    memset(r, 0, sizeof(r));
    r[0] = 0x11, r[3] = r[4] = r[5] = r[6] = 128, r[7] = 0x20 | 8, r[8] = 0x80, r[10] = 255;
    expect(parse(kDualShock4, r, 78, &g) && g.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_RIGHT_THUMB) && g.bLeftTrigger == 255,
           "DualShock 4 Bluetooth 0x11: cross is A, R3, L2 full");
    memset(r, 0, sizeof(r));
    r[0] = 0x01, r[1] = r[2] = r[3] = r[4] = 128, r[5] = 0x20 | 2;
    expect(parse(kDualShock4, r, 64, &g) && g.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_RIGHT), "DualShock 4 USB: cross, hat 2 is right");
    // Reports with no pad state: an output or feature report id, too short, an unknown pad
    r[0] = 0x05;
    expect(!parse(kDualSense, r, 64, &g) && !parse(kDualSense, r, 0, &g), "a report that isn't the pad's state is not taken");
    r[0] = 0x31;
    expect(!parse(kDualSense, r, 5, &g) && !parse(kNone, r, 78, &g), "a short report, or no known pad, is not taken");
    puts(fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
