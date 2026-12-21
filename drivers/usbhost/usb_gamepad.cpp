/* USB gamepads of Common, see usb_gamepad.h.  The decoders and the device
 * layouts come from pico-speccy (src/drivers/usbhost/hid_app.cpp,
 * joy_hid.cpp, HidPadLayout.h), reduced to the (S)NES bits of nespad.h. */
#include "tusb.h"
#include "xinput_host.h"
#include "HidPadLayout.h"
#include "nespad.h"
#include "usb_gamepad.h"

namespace {

constexpr unsigned XINPUT_SLOTS = 8; // by dev_addr & 7

volatile uint32_t hid_state[CFG_TUH_HID];
volatile uint32_t xinput_state[XINPUT_SLOTS];

struct pad_info {
    uint16_t vid, pid;
    HidPad::Layout layout;
};
pad_info pads[CFG_TUH_HID];

/* the positions of the face buttons, see usb_gamepad.h */
struct pad_keys {
    bool up, down, left, right;
    bool south, west, east, north;
    bool l, r, select, start;
};

uint32_t pad_bits(const pad_keys &k) {
    uint32_t s = 0;
    if (k.up) s |= DPAD_UP;
    if (k.down) s |= DPAD_DOWN;
    if (k.left) s |= DPAD_LEFT;
    if (k.right) s |= DPAD_RIGHT;
    if (k.south) s |= DPAD_A;
    if (k.west) s |= DPAD_B;
    if (k.east) s |= DPAD_Y;
    if (k.north) s |= DPAD_X;
    if (k.l) s |= DPAD_LT;
    if (k.r) s |= DPAD_RT;
    if (k.select) s |= DPAD_SELECT;
    if (k.start) s |= DPAD_START;
    if ((s & (DPAD_UP | DPAD_DOWN)) == (DPAD_UP | DPAD_DOWN)) s &= ~(DPAD_UP | DPAD_DOWN);
    if ((s & (DPAD_LEFT | DPAD_RIGHT)) == (DPAD_LEFT | DPAD_RIGHT)) s &= ~(DPAD_LEFT | DPAD_RIGHT);
    return s;
}

/* 8-bit stick (0x80 = centre) and an 8-way hat (0 = N, clockwise, 8+ = centre) */
void stick8(pad_keys &k, uint8_t x, uint8_t y) {
    k.left |= x < 0x40;
    k.right |= x > 0xC0;
    k.up |= y < 0x40;
    k.down |= y > 0xC0;
}
void hat8(pad_keys &k, uint8_t hat) {
    if (hat > 7) return;
    k.up |= hat == 7 || hat == 0 || hat == 1;
    k.right |= hat >= 1 && hat <= 3;
    k.down |= hat >= 3 && hat <= 5;
    k.left |= hat >= 5 && hat <= 7;
}

bool is_dualshock4(const pad_info &p) { return p.vid == 0x054C && (p.pid == 0x05C4 || p.pid == 0x09CC); }
bool is_dualsense(const pad_info &p) { return p.vid == 0x054C && p.pid == 0x0CE6; }
bool is_f710_dinput(const pad_info &p) { return p.vid == 0x046D && p.pid == 0xC219; }
bool is_2563_0575(const pad_info &p) { return p.vid == 0x2563 && p.pid == 0x0575; }
bool is_feed_2320(const pad_info &p) { return p.vid == 0xFEED && p.pid == 0x2320; }
bool is_0810_0001(const pad_info &p) { return p.vid == 0x0810 && p.pid == 0x0001; }

/* Sony DualShock 4 (054C:05C4/09CC), report id 0x01 stripped:
 * [0..3] LX LY RX RY, [4] hat | Square 10 Cross 20 Circle 40 Triangle 80,
 * [5] L1 01 R1 02 L2 04 R2 08 Share 10 Options 20 */
uint32_t decode_ds4(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[0], r[1]);
    hat8(k, r[4] & 0x0F);
    k.west = r[4] & 0x10; k.south = r[4] & 0x20; k.east = r[4] & 0x40; k.north = r[4] & 0x80;
    k.l = r[5] & 0x01; k.r = r[5] & 0x02; k.select = r[5] & 0x10; k.start = r[5] & 0x20;
    return pad_bits(k);
}

/* Sony DualSense (054C:0CE6), report id 0x01 stripped: [0..3] sticks,
 * [7] hat | face as DS4, [8] L1 01 R1 02 L2 04 R2 08 Create 10 Options 20 */
uint32_t decode_ds5(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[0], r[1]);
    hat8(k, r[7] & 0x0F);
    k.west = r[7] & 0x10; k.south = r[7] & 0x20; k.east = r[7] & 0x40; k.north = r[7] & 0x80;
    k.l = r[8] & 0x01; k.r = r[8] & 0x02; k.select = r[8] & 0x10; k.start = r[8] & 0x20;
    return pad_bits(k);
}

/* Logitech F710 / RumblePad 2, D mode (046D:C219), report id 0x01 stripped:
 * [0..3] sticks, [4] hat | X 10 A 20 B 40 Y 80, [5] LB 01 RB 02 Back 10 Start 20 */
uint32_t decode_f710(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[0], r[1]);
    hat8(k, r[4] & 0x0F);
    k.west = r[4] & 0x10; k.south = r[4] & 0x20; k.east = r[4] & 0x40; k.north = r[4] & 0x80;
    k.l = r[5] & 0x01; k.r = r[5] & 0x02; k.select = r[5] & 0x10; k.start = r[5] & 0x20;
    return pad_bits(k);
}

/* 2563:0575 (8BitDo and clones), no report id: [0] Y 01 B 02 A 04 X 08 L 10 R 20,
 * [1] Select 01 Start 02, [2] hat, [3..6] sticks (Nintendo names) */
uint32_t decode_2563_0575(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[3], r[4]);
    hat8(k, r[2] & 0x0F);
    k.west = r[0] & 0x01; k.south = r[0] & 0x02; k.east = r[0] & 0x04; k.north = r[0] & 0x08;
    k.l = r[0] & 0x10; k.r = r[0] & 0x20; k.select = r[1] & 0x01; k.start = r[1] & 0x02;
    return pad_bits(k);
}

/* FEED:2320 clone pad, report id 0x07 stripped: [0..3] sticks, [4] hat,
 * [5] A 01 B 02 Y 04 X 08 L 10 R 20, [6] Select 04 Start 08 (Nintendo names) */
uint32_t decode_feed_2320(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[0], r[1]);
    hat8(k, r[4] & 0x0F);
    k.east = r[5] & 0x01; k.south = r[5] & 0x02; k.west = r[5] & 0x04; k.north = r[5] & 0x08;
    k.l = r[5] & 0x10; k.r = r[5] & 0x20; k.select = r[6] & 0x04; k.start = r[6] & 0x08;
    return pad_bits(k);
}

/* 0810:0001 "Game Stick Lite" (DragonRise based), report id 0x01/0x02 stripped:
 * [2] LX [3] LY, [4] X 10 A 20 B 40 Y 80, [5] L 01 R 02 Select 10 Start 20 */
uint32_t decode_0810_0001(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[2], r[3]);
    k.north = r[4] & 0x10; k.east = r[4] & 0x20; k.south = r[4] & 0x40; k.west = r[4] & 0x80;
    k.l = r[5] & 0x01; k.r = r[5] & 0x02; k.select = r[5] & 0x10; k.start = r[5] & 0x20;
    return pad_bits(k);
}

/* DragonRise / SNES-style USB pads (0079:xxxx, 081F:xxxx and any Joystick /
 * Gamepad report the descriptor parser could not describe), 8 bytes:
 * [0] X [1] Y, [5] X 10 A 20 B 40 Y 80, [6] L 01 R 02 Select 10 Start 20 */
uint32_t decode_dragonrise(const uint8_t *r) {
    pad_keys k{};
    stick8(k, r[0], r[1]);
    k.north = r[5] & 0x10; k.east = r[5] & 0x20; k.south = r[5] & 0x40; k.west = r[5] & 0x80;
    k.l = r[6] & 0x01; k.r = r[6] & 0x02; k.select = r[6] & 0x10; k.start = r[6] & 0x20;
    return pad_bits(k);
}

/* A pad decoded by its descriptor: HID buttons in the common order
 * 1 south, 2 east, 3 west, 4 north, 5 L, 6 R, 9 Select, 10 Start. */
bool decode_layout(const pad_info &p, const uint8_t *report, uint16_t len, uint32_t &out) {
    if (!p.layout.use || p.vid == 0x081F || p.vid == 0x0079) return false;
    HidPad::Report r;
    if (!HidPad::decode(p.layout, report, len, r)) return false;
    uint32_t b = r.buttons;
    if (p.vid == 0x20BC && p.pid == 0x5500) { // Android order (Betop, ShanWan, GameSir)
        static const uint8_t src[10] = { 0, 1, 3, 4, 6, 7, 8, 9, 10, 11 };
        uint32_t m = 0;
        for (uint8_t i = 0; i < 10; i++) m |= ((b >> src[i]) & 1u) << i;
        b = m;
    }
    pad_keys k{};
    k.up = r.up; k.down = r.down; k.left = r.left; k.right = r.right;
    k.south = b & 0x001; k.east = b & 0x002; k.west = b & 0x004; k.north = b & 0x008;
    k.l = b & 0x010; k.r = b & 0x020; k.select = b & 0x100; k.start = b & 0x200;
    out = pad_bits(k);
    return true;
}

} // namespace

extern "C" uint32_t ch_usb_gamepad_state(void) {
    uint32_t s = 0;
    for (unsigned i = 0; i < CFG_TUH_HID; ++i) s |= hid_state[i];
    for (unsigned i = 0; i < XINPUT_SLOTS; ++i) s |= xinput_state[i];
    return s;
}

extern "C" void ch_usb_gamepad_mount(unsigned slot, uint8_t dev_addr, uint8_t instance,
                                     uint8_t itf_protocol, const uint8_t *desc, uint16_t desc_len) {
    if (slot >= CFG_TUH_HID) return;
    pad_info &p = pads[slot];
    p = pad_info{};
    tuh_vid_pid_get(dev_addr, &p.vid, &p.pid);
    hid_state[slot] = 0;
    if (itf_protocol == HID_ITF_PROTOCOL_NONE)
        HidPad::parse(p.layout, desc, desc_len, 32);
    // 0810:0001 announces boot keyboard/mouse; boot protocol silences it
    if (is_0810_0001(p) && itf_protocol != HID_ITF_PROTOCOL_NONE)
        tuh_hid_set_protocol(dev_addr, instance, HID_PROTOCOL_REPORT);
}

extern "C" void ch_usb_gamepad_umount(unsigned slot) {
    if (slot >= CFG_TUH_HID) return;
    pads[slot] = pad_info{};
    hid_state[slot] = 0;
}

extern "C" bool ch_usb_gamepad_boot_impostor(unsigned slot) {
    return slot < CFG_TUH_HID && is_0810_0001(pads[slot]);
}

/* Known devices whose descriptor the generic path cannot use */
extern "C" bool ch_usb_gamepad_vendor_report(unsigned slot, const uint8_t *report, uint16_t len) {
    if (slot >= CFG_TUH_HID || !report) return false;
    const pad_info &p = pads[slot];
    uint32_t s;
    if (is_dualshock4(p)) {
        if (len < 10 || report[0] != 0x01) return true;
        s = decode_ds4(report + 1);
    } else if (is_dualsense(p)) {
        if (len < 11 || report[0] != 0x01) return true;
        s = decode_ds5(report + 1);
    } else if (is_f710_dinput(p)) {
        if (len < 8 || report[0] != 0x01) return true;
        s = decode_f710(report + 1);
    } else if (is_2563_0575(p)) {
        if (len < 7) return true;
        s = decode_2563_0575(report);
    } else if (is_feed_2320(p)) {
        if (len < 8 || report[0] != 0x07) return false; // its other reports: generic
        s = decode_feed_2320(report + 1);
    } else if (is_0810_0001(p)) {
        if (len < 8 || (report[0] != 0x01 && report[0] != 0x02)) return true;
        s = decode_0810_0001(report + 1);
    } else {
        return false;
    }
    hid_state[slot] = s;
    return true;
}

/* A Desktop Joystick / Gamepad report (with its report id byte if has_id) */
extern "C" bool ch_usb_gamepad_generic_report(unsigned slot, const uint8_t *report, uint16_t len,
                                              bool has_id) {
    if (slot >= CFG_TUH_HID || !report) return false;
    uint32_t s;
    if (decode_layout(pads[slot], report, len, s)) {
        hid_state[slot] = s;
        return true;
    }
    // no usable descriptor: the DragonRise / SNES-style fixed layout
    const uint8_t *r = report;
    uint16_t n = len;
    if (has_id && n) { ++r; --n; }
    if (n < 7) return false;
    hid_state[slot] = decode_dragonrise(r);
    return true;
}

extern "C" bool ch_usb_gamepad_layout_report(unsigned slot, const uint8_t *report, uint16_t len) {
    if (slot >= CFG_TUH_HID || !report) return false;
    uint32_t s;
    if (!decode_layout(pads[slot], report, len, s)) return false;
    hid_state[slot] = s;
    return true;
}

//--------------------------------------------------------------------+
// XInput (Xbox 360 wired / wireless, Xbox One, Xbox OG and compatibles)
//--------------------------------------------------------------------+
extern "C" usbh_class_driver_t const *usbh_app_driver_get_cb(uint8_t *driver_count) {
    *driver_count = 1;
    return &usbh_xinput_driver;
}

extern "C" void tuh_xinput_report_received_cb(uint8_t dev_addr, uint8_t instance,
                                              uint8_t const *report, uint16_t len) {
    (void)len;
    auto *itf = (const xinputh_interface_t *)report;
    const xinput_gamepad_t *p = &itf->pad;
    const uint16_t b = p->wButtons;
    pad_keys k{};
    k.up = (b & XINPUT_GAMEPAD_DPAD_UP) || p->sThumbLY > 8000;
    k.down = (b & XINPUT_GAMEPAD_DPAD_DOWN) || p->sThumbLY < -8000;
    k.left = (b & XINPUT_GAMEPAD_DPAD_LEFT) || p->sThumbLX < -8000;
    k.right = (b & XINPUT_GAMEPAD_DPAD_RIGHT) || p->sThumbLX > 8000;
    k.south = b & XINPUT_GAMEPAD_A;
    k.east = b & XINPUT_GAMEPAD_B;
    k.west = b & XINPUT_GAMEPAD_X;
    k.north = b & XINPUT_GAMEPAD_Y;
    k.l = b & XINPUT_GAMEPAD_LEFT_SHOULDER;
    k.r = b & XINPUT_GAMEPAD_RIGHT_SHOULDER;
    k.select = b & XINPUT_GAMEPAD_BACK;
    k.start = b & XINPUT_GAMEPAD_START;
    xinput_state[dev_addr % XINPUT_SLOTS] = itf->connected ? pad_bits(k) : 0;
    tuh_xinput_receive_report(dev_addr, instance);
}

extern "C" void tuh_xinput_mount_cb(uint8_t dev_addr, uint8_t instance, const xinputh_interface_t *itf) {
    xinput_state[dev_addr % XINPUT_SLOTS] = 0;
    // A wireless 360 receiver: wait for the controller before LEDs and rumble
    if (itf->type == XBOX360_WIRELESS && !itf->connected) {
        tuh_xinput_receive_report(dev_addr, instance);
        return;
    }
    tuh_xinput_set_led(dev_addr, instance, 0, true);
    tuh_xinput_set_led(dev_addr, instance, 1, true);
    tuh_xinput_set_rumble(dev_addr, instance, 0, 0, true);
    tuh_xinput_receive_report(dev_addr, instance);
}

extern "C" void tuh_xinput_umount_cb(uint8_t dev_addr, uint8_t instance) {
    (void)instance;
    xinput_state[dev_addr % XINPUT_SLOTS] = 0;
}
