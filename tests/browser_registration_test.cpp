#include "browser_api.h"
#include "ui/browser_dispatch.h"
#include "ui/ui_input.h"
#include "resident_services.h"
#include "nespad.h"
#include "ff.h"
#include <cassert>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

static char bottom[121];
static uint32_t columns = 120;
static bool directory_open;
static bool empty_root;
static unsigned next_entry;
static const char *const files[] = {"z.uF2", "title.GbC", "palette.txt", "a.gb"};
static std::vector<std::function<void()>> frames;
static size_t frame;
uint32_t nespad_state;
volatile uint32_t ch_services::input;

static bool geometry(void *, ui_video_info_t *info) {
    info->cols = columns; info->rows = 8;
    return true;
}
static void draw(void *, const char *s, uint32_t n,
                 uint32_t x, uint32_t y, uint8_t, uint8_t) {
    if (y == 7) memcpy(bottom + x, s, n);
}
static void key(uint16_t raw) {
    ui_input_handle_scancode(raw);
    if (raw & 0x80u) {
        if (ch_services::input == (raw & 0x7fu)) ch_services::input = 0;
    } else ch_services::input = raw & 0x7fu;
}
static void tap(uint16_t raw) { key(raw); key(raw | 0x80u); }
static void reset(std::initializer_list<std::function<void()>> script) {
    frames = script; frame = 0;
    nespad_state = ch_services::input = 0;
    ui_input_set_blocked(true); ui_input_set_blocked(false);
    empty_root = false;
    memset(bottom, ' ', columns);
    bottom[columns] = '\0';
    assert(!directory_open);
}

void sleep_ms(uint32_t) {}
extern "C" void ch_services_gamepad_poll(void) {
    assert(frame < frames.size());
    frames[frame++]();
}
extern "C" void ch_services_keyboard_poll(void) {}
extern "C" bool ch_services_sd_mount(void) { return true; }
extern "C" bool ch_services_sd_unmount(void) { assert(false); return false; }
extern "C" void init_pico_usb_drive(void) { assert(false); }
extern "C" void pico_usb_drive_heartbeat(void) { assert(false); }
extern "C" void pico_usb_drive_finish_eject(void) { assert(false); }
extern "C" bool tud_msc_ejected(void) { return true; }
extern "C" bool file_viewer_run(const char *) { assert(false); return false; }
extern "C" bool file_editor_run(const char *) { assert(false); return false; }
extern "C" void ui_disk_guard_begin(const char *) { assert(false); }
extern "C" void ui_disk_guard_end(void) { assert(false); }
extern "C" FRESULT f_unlink(const TCHAR *) { assert(false); return FR_DENIED; }
extern "C" FRESULT f_opendir(DIR *, const TCHAR *path) {
    assert(!directory_open);
    if (strcmp(path, "\\GB") && strcmp(path, "")) return FR_NO_PATH;
    directory_open = true; next_entry = 0;
    return FR_OK;
}
extern "C" FRESULT f_readdir(DIR *, FILINFO *info) {
    assert(directory_open);
    *info = {};
    if (!empty_root && next_entry < sizeof(files) / sizeof(files[0]))
        strcpy(info->fname, files[next_entry++]);
    return FR_OK;
}
extern "C" FRESULT f_closedir(DIR *) {
    assert(directory_open); directory_open = false; return FR_OK;
}

struct context {
    ch_browser_location_t *location;
    unsigned record, play, import, menu, combo, previous, demo, firmware, rom, extended;
};
static bool enabled_rom(void *, const ch_browser_selection_t *s) {
    return s->path && !s->is_directory && ch_browser_extension_equal(strrchr(s->filename, '.') ?
                                                                    strrchr(s->filename, '.') + 1 : "", "gbc");
}
static bool record(void *p, const ch_browser_selection_t *s) {
    auto &ctx = *static_cast<context *>(p);
    assert(!directory_open && !strcmp(s->path, "\\GB\\title.GbC"));
    assert(!strcmp(ctx.location->filename, s->filename));
    ++ctx.record; return false;
}
static bool play(void *p, const ch_browser_selection_t *s) {
    auto &ctx = *static_cast<context *>(p);
    assert(!strcmp(s->filename, "title.GbC"));
    ++ctx.play; return false;
}
static bool extended(void *p, const ch_browser_selection_t *s) {
    auto &ctx = *static_cast<context *>(p);
    assert(!strcmp(s->filename, "title.GbC"));
    ++ctx.extended; return false;
}
static bool never(void *, const ch_browser_selection_t *) { return false; }
static bool import(void *p, const char *path) {
    auto &ctx = *static_cast<context *>(p);
    assert(!directory_open && !strcmp(path, "\\GB\\palette.txt"));
    assert(!strcmp(ctx.location->filename, "palette.txt"));
    ++ctx.import; return false;
}
static bool menu(void *p, const ch_browser_selection_t *s) {
    auto &ctx = *static_cast<context *>(p);
    assert(!directory_open && !strcmp(s->filename, "palette.txt"));
    ++ctx.menu; return true;
}
static bool combo(void *p, const ch_browser_selection_t *) {
    ++static_cast<context *>(p)->combo; return false;
}
static bool previous(void *p, const ch_browser_selection_t *) {
    ++static_cast<context *>(p)->previous; return true;
}
static bool demo(void *p, const ch_browser_selection_t *s) {
    assert(!s->filename && !s->path && !s->is_directory && !*s->directory);
    ++static_cast<context *>(p)->demo; return true;
}
static bool rom(void *p, const char *path) {
    auto &ctx = *static_cast<context *>(p);
    assert(!strcmp(path, "\\GB\\title.GbC")); ++ctx.rom; return true;
}
static bool firmware(void *p, const char *path) {
    auto &ctx = *static_cast<context *>(p);
    assert(!strcmp(path, "\\GB\\z.uF2")); ++ctx.firmware; return true;
}

int main() {
    ui_video_backend_t video{nullptr, geometry, draw};
    assert(ui_video_bind(&video));
    ch_browser_location_t location{"\\GB", "title.GbC"};
    context ctx{};
    ctx.location = &location;
    const ch_browser_callbacks_t cb{&ctx, nullptr, nullptr, firmware, nullptr};
    const ch_browser_association_t assoc[] = {
        {"gb", rom, nullptr}, {"gbc", rom, "Play "},
        {"txt", import, "Import "}, {"UF2", rom, "ROM "}
    };
    const ch_browser_hotkey_t hotkeys[] = {
        {0x13, 0, {"R", "Rec "}, enabled_rom, record},
        {0x19, 0, {"P", "Replay "}, enabled_rom, play},
        {0x44, 0, {"F10", "Menu "}, nullptr, menu},
        {0, DPAD_SELECT, {"SELECT", "Previous "}, nullptr, previous},
        {0, DPAD_START | DPAD_SELECT, {"START+SELECT", "Setup "}, nullptr, combo},
        {0x30, DPAD_B, {"B", "Demo "}, nullptr, demo}
    };
    const ch_browser_options_t options{assoc, 4, hotkeys, 6, &location};
    assert(ch_browser_options_valid(&options));
    assert(ch_browser_file_kind(&cb, "z.uF2", &options) == CH_BROWSER_FIRMWARE);
    assert(ch_browser_file_action(&cb, &options, "z.M2P2") == firmware);
    assert(ch_browser_file_action(&cb, &options, "a.GB") == rom);
    assert(ch_browser_file_action(&cb, &options, "foo.TxT") == import);
    assert(ch_browser_file_action(&cb, &options, "foo.png") == nullptr);
    assert(ch_browser_pad_binding(&options, DPAD_START | DPAD_SELECT) == &hotkeys[4]);
    assert(ch_browser_unclaimed_pad(&options, DPAD_START | DPAD_SELECT | DPAD_DOWN) == DPAD_DOWN);

    // R is a fresh make only. Failed action restores the exact entry and
    // the registered Rec hint disappears when the palette is selected.
    reset({
        [] { assert(strstr(bottom, "Play") && strstr(bottom, "R Rec") && strstr(bottom, "P Replay")); key(0x13); },
        [] { key(0x13); }, // typematic after false (no duplicate callback)
        [] { key(0x93); tap(0x19); },
        [] { key(0x48); },
        [] { assert(strstr(bottom, "Import") && !strstr(bottom, "R Rec") && !strstr(bottom, "P Replay")); key(0xc8); tap(0x13); },
        [] { key(0x1c); },
        [] { assert(strstr(bottom, "Import")); key(0x9c); tap(0x44); }
    });
    assert(ch_browser_run_ex(&cb, &options) == CH_BROWSER_ACTION);
    assert(ctx.record == 1 && ctx.play == 1 && ctx.import == 1 && ctx.menu == 1 && frame == frames.size());
    assert(!strcmp(location.directory, "\\GB") && !strcmp(location.filename, "palette.txt"));

    // Chord wins over SELECT. Returning false then releasing SELECT while
    // START remains held cannot launch the selected file.
    strcpy(location.filename, "title.GbC");
    reset({
        [] { nespad_state = DPAD_START | DPAD_SELECT; },
        [] { nespad_state = DPAD_START; },
        [] { nespad_state = 0; },
        [] { nespad_state = DPAD_SELECT; }
    });
    assert(ch_browser_run_ex(&cb, &options) == CH_BROWSER_ACTION);
    assert(ctx.combo == 1 && ctx.previous == 1 && ctx.rom == 0);

    // Enter dispatches the registered extension, including mixed case.
    reset({[] { key(0x1c); }});
    assert(ch_browser_run_ex(&cb, &options) == CH_BROWSER_ACTION);
    assert(ctx.rom == 1);

    strcpy(location.filename, "z.uF2");
    reset({[] { key(0x1c); }});
    assert(ch_browser_run_ex(&cb, &options) == CH_BROWSER_ACTION);
    assert(ctx.firmware == 1 && ctx.rom == 1);

    // START held at entry must not launch a ROM. Release, navigate with
    // WASD, and activate only on a new START press.
    strcpy(location.filename, "title.GbC");
    reset({
        [&] { assert(ctx.rom == 1); nespad_state = DPAD_START; },
        [&] { assert(ctx.rom == 1); nespad_state = 0; key(0x11); },
        [] { key(0x91); key(0x1f); },
        [] { key(0x9f); nespad_state = DPAD_START; }
    });
    nespad_state = DPAD_START;
    assert(ch_browser_run_ex(&cb, &options) == CH_BROWSER_ACTION);
    assert(ctx.rom == 2 && !strcmp(location.filename, "title.GbC"));

    // A registered extended Down must not fall through to the low-byte
    // legacy navigation. The non-extended keypad Down remains available.
    strcpy(location.filename, "title.GbC");
    const ch_browser_hotkey_t ext_key{0xe050, 0, {"Down", "Special "}, nullptr, extended};
    const ch_browser_options_t ext_options{assoc, 4, &ext_key, 1, &location};
    reset({
        [] { key(0xe050); },
        [] { key(0xe050); },
        [] { key(0xe0d0); key(0x50); },
        [] { key(0xd0); key(0x01); }
    });
    assert(ch_browser_run_ex(&cb, &ext_options) == CH_BROWSER_CLOSED);
    assert(ctx.extended == 1 && !strcmp(location.filename, "z.uF2"));

    // Disabled bindings consume B without closing the browser.
    const ch_browser_hotkey_t disabled{0, DPAD_B, {"B", "Demo "}, never, demo};
    const ch_browser_options_t disabled_opts{assoc, 4, &disabled, 1, &location};
    reset({
        [] { assert(!strstr(bottom, "B Demo")); nespad_state = DPAD_B; },
        [] { nespad_state = 0; key(0x01); }
    });
    assert(ch_browser_run_ex(&cb, &disabled_opts) == CH_BROWSER_CLOSED);
    assert(ctx.demo == 0 && frame == frames.size());

    // Missing remembered directory falls back to root; B is an app action,
    // not stock Escape, even when there is no selected item.
    strcpy(location.directory, "\\missing");
    reset({[] { nespad_state = DPAD_B; }}); empty_root = true;
    assert(ch_browser_run_ex(&cb, &options) == CH_BROWSER_ACTION);
    assert(ctx.demo == 1 && !*location.directory && !*location.filename);

    // The 53-column Game Boy HDMI browser must show all primary app
    // shortcuts on its first page, not leave them behind generic utilities.
    columns = 53;
    strcpy(location.directory, "\\GB");
    strcpy(location.filename, "title.GbC");
    const ch_browser_hotkey_t compact[] = {
        {0x13, 0, {"R", "Rec"}, enabled_rom, record},
        {0x19, 0, {"P", "Play"}, enabled_rom, play},
        {0x44, DPAD_START | DPAD_SELECT, {"F10", "Menu"}, nullptr, menu},
        {0, DPAD_SELECT, {"Sel", "Prev"}, nullptr, previous},
        {0x30, DPAD_B, {"B/X", "Demo"}, nullptr, demo}
    };
    const ch_browser_association_t compact_assoc[] = {{"gbc", rom, "Run "}};
    const ch_browser_options_t compact_options{compact_assoc, 1, compact, 5, &location};
    reset({
        [] {
            assert(strstr(bottom, "Ent Run R Rec P Play F10 Menu Sel Prev B/X Demo") == bottom);
            assert(!strcmp(bottom + 49, "Tab+"));
            tap(0x0f);
        },
        [] {
            assert(strstr(bottom, "F1 Help F3 View F4 Edit F8 Del"));
            tap(0x0f);
        },
        [] {
            assert(strstr(bottom, "Ent Run R Rec P Play F10 Menu Sel Prev B/X Demo") == bottom);
            key(0x50);
        },
        [] {
            assert(strstr(bottom, "Ent Flash F10 Menu Sel Prev B/X Demo") == bottom);
            assert(!strstr(bottom, "R Rec") && !strstr(bottom, "P Play"));
            key(0x01);
        }
    });
    // The backend caches geometry at binding, so rebind before this mode.
    assert(ui_video_bind(&video));
    assert(ch_browser_run_ex(&cb, &compact_options) == CH_BROWSER_CLOSED);
    // A stock 53-column browser must fit USB on the same page, including
    // the longest primary label ("Flash"), with no unnecessary Tab+.
    strcpy(location.filename, "z.uF2");
    const ch_browser_options_t stock_options{nullptr, 0, nullptr, 0, &location};
    reset({
        [] {
#ifdef HID
            assert(strstr(bottom, "Enter/START Flash F1 Help F3 View F4 Edit F8 Del") == bottom);
            assert(!strstr(bottom, "USB"));
#else
            assert(!strcmp(bottom, "Ent/St Flash F1 Help F3 View F4 Edit F8 Del F10/A USB"));
#endif
            assert(!strstr(bottom, "Tab+"));
            key(0x48);
        },
        [] {
            assert(!strstr(bottom, "Tab+"));
#ifndef HID
            assert(!strcmp(bottom + 44, "F10/A USB"));
#endif
            key(0xc8); key(0x01);
        }
    });
    assert(ch_browser_run_ex(&cb, &stock_options) == CH_BROWSER_CLOSED);

    columns = 120;
    assert(ui_video_bind(&video));

    // Registrations are scoped. A second legacy invocation uses stock B.
    reset({[] { nespad_state = DPAD_B; }}); empty_root = true;
    assert(ch_browser_run(&cb) == CH_BROWSER_CLOSED && ctx.demo == 1);

    ch_browser_hotkey_t invalid = hotkeys[0]; invalid.scancode = 0x0f;
    ch_browser_options_t bad{assoc, 4, &invalid, 1, &location};
    assert(ch_browser_run_ex(&cb, &bad) == CH_BROWSER_ERROR);
    const ch_browser_hotkey_t duplicate[] = {hotkeys[0], hotkeys[0]};
    bad.hotkeys = duplicate; bad.hotkey_count = 2;
    assert(ch_browser_run_ex(&cb, &bad) == CH_BROWSER_ERROR);
}
