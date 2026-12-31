#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <pico.h>
#include <pico/stdlib.h>
#ifndef CH_LAUNCHER_COMMON
#include <hardware/vreg.h>
#include <hardware/clocks.h>
#include <hardware/flash.h>
#include <hardware/watchdog.h>
#include <pico/bootrom.h>
#include <pico/multicore.h>
#include "graphics.h"
#endif
#include "ui/ui_footer.h"
#include "ui/ui_disk_guard.h"
#include "ui/ui_widgets.h"
#include "tools/file_viewer.h"
#include "tools/file_editor.h"

extern "C" {
#include "ui/ui_input.h"
#include "ps2.h"
#include "usb.h"
}

#include "ff.h"
#include "nespad.h"
#include "resident_services.h"
#include "browser_api.h"
#include "ui/browser_dispatch.h"

using ch_services::input;

#ifndef CH_LAUNCHER_COMMON
#include "uf2_policy.h"
#include "launcher_update.h"
#include "hardware/structs/psm.h"
#if !PICO_RP2040
#include "boot/picoboot_constants.h"
#endif
#include "launcher_handoff_hw.h"
#include "resident_api.h"
#include "resident_psram_probe.h"
#include "fallback_video.h"

#define DISP_WIDTH (320)
#define DISP_HEIGHT (240)

#define ZERO_BLOCK_OFFSET uf2_policy::zero_offset
#define ZERO_BLOCK_ADDRESS (XIP_BASE + ZERO_BLOCK_OFFSET)

#if PICO_RP2040
#include "hardware/regs/m0plus.h"
static constexpr uint32_t app_vector_offset = 0x100u;
static constexpr uint32_t sram_end = 0x20042000u;
static constexpr uint32_t mailbox_end = 0x20040000u;
static constexpr uint32_t app_family = uf2_policy::family_rp2040;
#define CH_APP_VTOR_OFFSET M0PLUS_VTOR_OFFSET
#else
static constexpr uint32_t app_vector_offset = 0u;
static constexpr uint32_t sram_end = 0x20082000u;
static constexpr uint32_t mailbox_end = 0x20080000u;
static constexpr uint32_t app_family = uf2_policy::family_arm_s;
#define CH_APP_VTOR_OFFSET M33_VTOR_OFFSET
#endif
static constexpr uint32_t app_vector_in_sector(uint32_t image_offset) {
    return image_offset ? 0u : app_vector_offset;
}
static bool first_pages_present(uint16_t pages, uint32_t image_offset) {
    const uint16_t required = 1u | (1u << (app_vector_in_sector(image_offset) / 256u));
    return (pages & required) == required;
}

typedef struct UF2_Block_t {
    // 32 byte header
    uint32_t magicStart0;
    uint32_t magicStart1;
    uint32_t flags;
    uint32_t targetAddr;
    uint32_t payloadSize;
    uint32_t blockNo;
    uint32_t numBlocks;
    uint32_t fileSize; // or familyID;
    uint8_t data[476];
    uint32_t magicEnd;
} UF2_Block_t;


static_assert(sizeof(UF2_Block_t) == 512, "UF2 block size");


enum class sector_result { end, ok, error };

struct uf2_stream_state {
    uint32_t seen = 0;
    uint32_t total = 0;

    bool accept(const UF2_Block_t &block) {
        if (!seen)
            total = block.numBlocks;
        if (!total || block.numBlocks != total || seen >= total || block.blockNo != seen)
            return false;
        ++seen;
        return true;
    }

    bool complete() const { return total && seen == total; }
};

// The launcher accepts SDK-style ascending application pages, including sparse
// sectors. A missing page is erased data, not uninitialised stack contents.
static sector_result read_sector(FIL *f, uint8_t *buffer, uint32_t flash_size,
                                 uint32_t &sector, uint16_t &pages, bool &reserved,
                                 uf2_stream_state &stream) {
    memset(buffer, 0xff, FLASH_SECTOR_SIZE);
    pages = 0;
    uint32_t last_page = 0;
    for (;;) {
        const auto pos = f_tell(f);
        UF2_Block_t block;
        UINT count = 0;
        if (f_read(f, &block, sizeof(block), &count) != FR_OK)
            return sector_result::error;
        if (!count) {
            if (!stream.complete())
                return sector_result::error;
            return pages ? sector_result::ok : sector_result::end;
        }
        if (count != sizeof(block) || block.magicStart0 != 0x0a324655u ||
            block.magicStart1 != 0x9e5d5157u || block.magicEnd != 0x0ab16f30u)
            return sector_result::error;
        const auto action = uf2_policy::classify(block.targetAddr, block.payloadSize,
                                                block.flags, block.fileSize, flash_size, app_family);
        if (action == uf2_policy::action::reject)
            return sector_result::error;
        // picotool's absolute workaround block has its own numbering.
        if (action == uf2_policy::action::skip &&
            uf2_policy::is_absolute_workaround(block.targetAddr, block.flags, block.fileSize, app_family))
            continue;
        const uint32_t offset = block.targetAddr - XIP_BASE;
        const uint32_t base = offset & ~(FLASH_SECTOR_SIZE - 1u);
        if (action == uf2_policy::action::program && pages && base != sector) {
            if (base < sector || f_lseek(f, pos) != FR_OK)
                return sector_result::error;
            return sector_result::ok;
        }
        if (!stream.accept(block))
            return sector_result::error;
        if (action == uf2_policy::action::skip)
            continue;
        if (action == uf2_policy::action::reserved) {
            reserved = true;
            continue;
        }
        if (!pages)
            sector = base;
        else if (offset <= last_page)
            return sector_result::error;
        const uint32_t within = offset - sector;
        memcpy(buffer + within, block.data, 256);
        pages |= uint16_t(1u << (within / 256u));
        last_page = offset;
    }
}

static bool valid_application_vector(const uint8_t *buffer, uint32_t image_offset,
                                     uint32_t flash_size) {
    uint32_t vector[2];
    memcpy(vector, buffer + app_vector_in_sector(image_offset), sizeof(vector));
    const uint32_t reset = vector[1] & ~1u;
    return !(vector[0] & 3u) && vector[0] > 0x20000000u && vector[0] <= sram_end &&
           (vector[1] & 1u) && reset >= XIP_BASE + image_offset + app_vector_in_sector(image_offset) &&
           reset < XIP_BASE + flash_size - uf2_policy::reserved_size;
}

static bool preflight_uf2(FIL *f, uint8_t *buffer, uint32_t flash_size,
                          uint32_t image_offset, bool &bundle) {
    bool first = true, reserved = false;
    uint32_t sector = 0, previous = 0;
    uint16_t pages = 0;
    bundle = false;
    uf2_stream_state stream;
    uint32_t reset_offset = 0;
    bool reset_present = false;
    for (;;) {
        const auto result = read_sector(f, buffer, flash_size, sector, pages, reserved, stream);
        if (result == sector_result::error)
            return false;
        if (result == sector_result::end)
            break;
        if (first) {
            if (sector != image_offset || !first_pages_present(pages, image_offset) ||
                !valid_application_vector(buffer, image_offset, flash_size))
                return false;
            uint32_t reset;
            memcpy(&reset, buffer + app_vector_in_sector(image_offset) + 4, sizeof(reset));
            reset_offset = (reset & ~1u) - XIP_BASE;
            ch_launcher_abi_v1 abi;
            memcpy(&abi, buffer + CH_LAUNCHER_ABI_OFFSET, sizeof(abi));
            bundle = uf2_policy::valid_abi(abi) && (abi.capabilities & CH_LAUNCHER_CAP_BUNDLED_HIGH);
            first = false;
        } else if (sector <= previous) {
            return false;
        }
        if (reset_offset >= sector && reset_offset - sector < FLASH_SECTOR_SIZE)
            reset_present = (pages & (1u << ((reset_offset - sector) / 256u))) != 0;
        previous = sector;
    }
    return !first && reset_present && (!reserved || bundle) && f_lseek(f, 0) == FR_OK;
}

static inline int __not_in_flash_func() memcmp32(const uint32_t* p1, const uint32_t* p2, size_t len) {
    len >>= 2;
    while(len--) {
        if (*p1++ != *p2++) return 1;
    }
    return 0;
}

static inline bool isExecutableOld(const char pathname[256]) {
    const char* extension = strrchr(pathname, '.');
    if (extension == nullptr) {
        return false;
    }
    extension++; // Move past the '.' character
    if (strcmp(extension, DEP_EXT) == 0) {
        return true;
    }
    return false;
}

static bool __not_in_flash_func(flash_file)(const char pathname[256]) {
    FIL file;
    if (FR_OK != f_open(&file, pathname, FA_READ))
        return true;

    const bool e_old = isExecutableOld(pathname);
    const uint32_t image_offset = e_old ? (64ul << 10) : 0;
    // Allocate only during programming; never allocate while XIP is disabled.
    std::unique_ptr<uint32_t[]> sector(new (std::nothrow) uint32_t[FLASH_SECTOR_SIZE / sizeof(uint32_t)]);
    if (!sector) {
        f_close(&file);
        return true;
    }
    auto *buffer = reinterpret_cast<uint8_t *>(sector.get());

    multicore_lockout_start_blocking();
    uint32_t ints = save_and_disable_interrupts();
    const uint32_t flash_size = ch_services_flash_capacity_locked();
    restore_interrupts(ints);
    multicore_lockout_end_blocking();

    bool bundle = false;
    if (!flash_size || !preflight_uf2(&file, buffer, flash_size, image_offset, bundle)) {
        f_close(&file);
        return true;
    }

#if PICO_RP2040
    const uint32_t archive_offset = flash_size - uf2_policy::reserved_size;
#else
    const uint32_t archive_offset = ZERO_BLOCK_OFFSET;
#endif
    multicore_lockout_start_blocking();
    ints = save_and_disable_interrupts();
    bool reserved = false, failed = false, first = true;
    uint32_t flash_target_offset = 0, previous = 0;
    uint16_t pages = 0;
    uf2_stream_state stream;
    while (true) {
        const auto result = read_sector(&file, buffer, flash_size, flash_target_offset, pages, reserved, stream);
        if (result == sector_result::end) {
            failed = first || (reserved && !bundle);
            break;
        }
        if (result == sector_result::error || (reserved && !bundle) ||
            (first ? (flash_target_offset != image_offset || !first_pages_present(pages, image_offset) ||
                      !valid_application_vector(buffer, image_offset, flash_size)) :
                     flash_target_offset <= previous)) {
            failed = true;
            break;
        }
        first = false;
        previous = flash_target_offset;
        if (flash_target_offset == 0) {
            uint32_t *v = (uint32_t*)buffer;
            uint32_t nm = v[1023];
            v[1023] = 0x3836d91a; // MAGIC 2
            // Save the original application vector, never the incoming loader.
            if (memcmp32((uint32_t*)buffer, (uint32_t*)ZERO_BLOCK_ADDRESS, FLASH_SECTOR_SIZE)) {
                flash_range_erase(archive_offset, FLASH_SECTOR_SIZE);
                flash_range_program(archive_offset, buffer, FLASH_SECTOR_SIZE);
                if (memcmp32((uint32_t*)buffer, (uint32_t*)ZERO_BLOCK_ADDRESS, FLASH_SECTOR_SIZE)) {
                    failed = true;
                    break;
                }
            }
#if PICO_RP2040
            // BOOT2 always vectors into the high resident. Preserve its
            // complete checksummed 256-byte image, not the app's BOOT2.
            memcpy(buffer, (const void*)XIP_BASE, app_vector_offset);
#else
            v[1] = *(uint32_t*)(XIP_BASE + 4); // preserve resident Reset
#endif
            v[1023] = nm;
        }
        if (memcmp32((uint32_t*)buffer, (uint32_t*)(flash_target_offset + XIP_BASE), FLASH_SECTOR_SIZE)) {
            flash_range_erase(flash_target_offset, FLASH_SECTOR_SIZE);
            flash_range_program(flash_target_offset, buffer, FLASH_SECTOR_SIZE);
            if (memcmp32((uint32_t*)buffer, (uint32_t*)(flash_target_offset + XIP_BASE), FLASH_SECTOR_SIZE)) {
                failed = true;
                break;
            }
        }
        if (e_old && flash_target_offset == image_offset) {
            uint32_t *v = (uint32_t*)buffer;
            v[1023] = 0x3836d91b; // MAGIC 5
            if (memcmp32((uint32_t*)buffer, (uint32_t*)ZERO_BLOCK_ADDRESS, FLASH_SECTOR_SIZE)) {
                flash_range_erase(archive_offset, FLASH_SECTOR_SIZE);
                flash_range_program(archive_offset, buffer, FLASH_SECTOR_SIZE);
                if (memcmp32((uint32_t*)buffer, (uint32_t*)ZERO_BLOCK_ADDRESS, FLASH_SECTOR_SIZE)) {
                    failed = true;
                    break;
                }
            }
        }
    }
    // A failed second pass must not advertise a bootable, partially written app.
    if (failed && !first)
        flash_range_erase(archive_offset, FLASH_SECTOR_SIZE);
    restore_interrupts(ints);
    multicore_lockout_end_blocking();
    f_close(&file);
    if (failed)
        return true;

    if (f_open(&file, "/.firmware", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        UINT br;
        f_write(&file, (char*)pathname, strlen(pathname), &br);
        f_close(&file);
    }

    *(uint32_t*)(mailbox_end - 8) = 0x383da910; // magic3
    watchdog_enable(100, true);
    while(1);
    __unreachable();
}
#endif // !CH_LAUNCHER_COMMON: resident UF2 writer

// From here on, UI code uses the active text surface, not driver constants.
#include "ui/ui_video_surface.h"
#include "ui/directory_window.h"
#include "ui/ui_browser_chrome.h"

#ifndef CH_LAUNCHER_COMMON
/* The running launcher is replaced by the one in the .uf2.
 *
 * Everything is read and checked in SRAM before the first write: no SD card,
 * no second look at the file. Then only the routines in RAM below run, as the
 * code of this launcher is being erased, and the chip is reset.
 * A power loss: until its last sector is written, the launcher does not start.
 * With an application installed, its own first sector is written first and the
 * application starts by itself; without one, only BOOTSEL is left. */
struct launcher_update_plan {
    const uint32_t *own;  // the application's first sector, or nullptr
    const uint32_t *high; // the new launcher
    const uint32_t *low;  // the first sector that starts it
    uint32_t high_offset, high_size;
};

static bool __no_inline_not_in_flash_func(update_sector)(uint32_t offset, const uint32_t *data) {
    const volatile uint32_t *const flash = (const volatile uint32_t *)(XIP_BASE + offset);
    for (int attempt = 0;; ++attempt) {
        uint32_t i = 0;
        while (i < FLASH_SECTOR_SIZE / 4u && flash[i] == data[i]) ++i;
        if (i == FLASH_SECTOR_SIZE / 4u) return true;
        if (attempt == 3) return false;
        flash_range_erase(offset, FLASH_SECTOR_SIZE);
        flash_range_program(offset, (const uint8_t *)data, FLASH_SECTOR_SIZE);
    }
}

static void __no_inline_not_in_flash_func(write_launcher)(const launcher_update_plan *plan) {
#if PICO_RP2040
    const auto recovery = (rom_reset_usb_boot_fn)rom_func_lookup_inline(ROM_FUNC_RESET_USB_BOOT);
#else
    const auto recovery = (rom_reboot_fn)rom_func_lookup_inline(ROM_FUNC_REBOOT);
#endif
    bool ok = !plan->own || update_sector(0, plan->own);
    for (uint32_t n = 0; ok && n < plan->high_size; n += FLASH_SECTOR_SIZE)
        ok = update_sector(plan->high_offset + n, plan->high + n / 4u);
    if (ok) ok = update_sector(0, plan->low);
    if (ok) {
        // As Ctrl+Alt+Del: the new launcher starts with its browser
        *(volatile uint32_t *)(mailbox_end - 8) = 0;
        *(volatile uint32_t *)(mailbox_end - 4) = 0x17F00FFF;
        __dmb();
        hw_set_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_TRIGGER_BITS);
    } else {
#if PICO_RP2040
        recovery(0, 0);
#else
        recovery(REBOOT2_FLAG_REBOOT_TYPE_BOOTSEL | REBOOT2_FLAG_NO_RETURN_ON_SUCCESS, 10, 0, 0);
#endif
    }
    while (true) tight_loop_contents();
}

static bool confirm_wait();

static bool confirm_launcher_update(const char *pathname) {
    const char *name = strrchr(pathname, '\\');
    const char *const slash = strrchr(name ? name : pathname, '/');
    if (slash) name = slash;
    // 40 columns on TV-SOFT
    const char *const lines[] = {
        name ? name + 1 : pathname,
        "",
        "Do not turn the power off. The screen",
        "goes dark for some seconds.",
        "",
        "WARNING: if it fails, the launcher is",
        "gone; then flash the board only from",
        "outside: from a PC, by BOOTSEL.",
        "",
        "Enter/START = Yes  Esc/SELECT = No"
    };
    constexpr uint32_t count = sizeof(lines) / sizeof(lines[0]);
    const uint32_t width = TEXTMODE_COLS < 44u ? TEXTMODE_COLS : 44u, height = count + 2u;
    const uint32_t x = (TEXTMODE_COLS - width) / 2u, y = (TEXTMODE_ROWS - height) / 2u;
    ui_input_flush();
    input = 0;
    ui_draw_box("Replace the launcher?", x, y, width, height);
    for (uint32_t i = 0; i < count; ++i) {
        char line[43]; // the file name may be longer than the box
        snprintf(line, sizeof(line), "%.*s", (int)(width - 2u), lines[i]);
        draw_text(line, x + 1u, y + 1u + i, i >= 5u && i <= 7u ? 12 : 15, 1);
    }
    return confirm_wait();
}

enum class update_result { not_a_launcher, declined, refused };

// Does not return if the launcher is replaced
static update_result launcher_update(const char *pathname) {
#if PICO_RP2040
    constexpr bool rp2040 = true;
#else
    constexpr bool rp2040 = false;
#endif
    static const char mark[] = CH_UPDATE_BOARD_MARK CH_LAUNCHER_BOARD;
    struct input_file { FIL file; UF2_Block_t block; }; // not on the small stack
    const std::unique_ptr<input_file> in(new (std::nothrow) input_file);
    if (!in) return update_result::not_a_launcher;
    FIL &file = in->file;
    UF2_Block_t &block = in->block;
    if (f_open(&file, pathname, FA_READ) != FR_OK) return update_result::not_a_launcher;
    const auto blocks = f_size(&file) / sizeof(UF2_Block_t);
    if (f_size(&file) % sizeof(UF2_Block_t) || !blocks) {
        f_close(&file);
        return update_result::not_a_launcher;
    }

    // First only the addresses: an ordinary firmware is left at its second sector
    uf2_stream_state stream;
    bool launcher = true, high = false;
    const auto next = [&]() {
        for (;;) {
            UINT count = 0;
            if (f_read(&file, &block, sizeof(block), &count) != FR_OK || (count && count != sizeof(block)))
                return -1;
            if (!count) return stream.complete() ? 0 : -1;
            if (block.magicStart0 != 0x0a324655u || block.magicStart1 != 0x9e5d5157u ||
                block.magicEnd != 0x0ab16f30u)
                return -1;
            if (uf2_policy::is_absolute_workaround(block.targetAddr, block.flags, block.fileSize, app_family))
                continue;
            return (block.flags & uf2_policy::family_present) && block.fileSize == app_family &&
                   !(block.flags & uf2_policy::not_main_flash) && block.payloadSize == 256u &&
                   stream.accept(block) ? 1 : -1;
        }
    };
    int got;
    while (launcher && (got = next()) != 0) {
        const uint32_t offset = block.targetAddr - XIP_BASE;
        launcher = got > 0 && (offset < FLASH_SECTOR_SIZE ||
                               (offset >= CH_HIGH_ZERO_OFFSET && offset < CH_HIGH_XIP_END));
        high |= launcher && offset >= CH_HIGH_OFFSET;
    }
    if (!launcher || !high || f_lseek(&file, 0) != FR_OK) {
        f_close(&file);
        return update_result::not_a_launcher;
    }

    const auto refuse = [](const char *why) {
        ui_message_box("Launcher not replaced", why, "Nothing was written", 44, 12, 1);
        sleep_ms(3000);
        return update_result::refused;
    };
    const uint32_t capacity = (uint32_t(blocks) * CH_UPDATE_PAGE + FLASH_SECTOR_SIZE - 1u) &
                              ~(FLASH_SECTOR_SIZE - 1u);
    const auto words = [](uint32_t bytes) { return new (std::nothrow) uint32_t[bytes / 4u]; };
    std::unique_ptr<uint32_t[]> image(capacity <= CH_UPDATE_HIGH_MAX + 2u * FLASH_SECTOR_SIZE ?
                                      words(capacity) : nullptr);
    std::unique_ptr<uint32_t[]> low(words(FLASH_SECTOR_SIZE)), own(words(FLASH_SECTOR_SIZE));
    if (!image || !low || !own) {
        f_close(&file);
        return refuse("Not enough memory for this file");
    }
    memset(image.get(), 0xff, capacity);
    memset(low.get(), 0xff, FLASH_SECTOR_SIZE);
    ch_update_image_t update = {(uint8_t *)low.get(), (uint8_t *)image.get(),
                                capacity < CH_UPDATE_HIGH_MAX ? capacity : CH_UPDATE_HIGH_MAX, 0, 0};
    stream = {};
    bool valid = true;
    while (valid && (got = next()) != 0)
        valid = got > 0 && ch_update_add(&update, block.targetAddr, block.data);
    f_close(&file);
    if (!valid || !ch_update_valid(&update, rp2040))
        return refuse("Not a launcher that can be put here");
    if (ch_update_board(&update, mark) < 0)
        return refuse("This launcher is for another board");

    multicore_lockout_start_blocking();
    uint32_t ints = save_and_disable_interrupts();
    const uint32_t flash_size = ch_services_flash_capacity_locked();
    restore_interrupts(ints);
    multicore_lockout_end_blocking();
    if (flash_size <= uf2_policy::reserved_size) return refuse("Unknown flash chip");

    if (!confirm_launcher_update(pathname)) return update_result::declined;

    const bool own_start = ch_update_first_sector(&update, (const uint8_t *)XIP_BASE,
        (const uint8_t *)ZERO_BLOCK_ADDRESS, rp2040, (uint8_t *)own.get());
    const launcher_update_plan plan = {own_start ? own.get() : nullptr, image.get(), low.get(),
                                       flash_size - CH_UPDATE_HIGH_MAX, update.high_size};
    ui_message_box("Launcher", "Writing the new launcher...", "Do not turn the power off", 38, 15, 1);
    sleep_ms(1000);
    ch_services_sd_unmount();
    multicore_lockout_start_blocking();
    save_and_disable_interrupts();
    ch_handoff_clear();
    // What watchdog_reboot() prepares: it must not be called after the erase
    hw_clear_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_ENABLE_BITS);
    hw_set_bits(&psm_hw->wdsel, PSM_WDSEL_BITS & ~(PSM_WDSEL_ROSC_BITS | PSM_WDSEL_XOSC_BITS));
    watchdog_hw->scratch[4] = 0;
    write_launcher(&plan);
    __unreachable();
}

bool __not_in_flash_func(load_firmware)(const char pathname[256]) {
    draw_text("[ Loading... ]", 1, 0, 10, 1);
    sleep_ms(500);
    if (launcher_update(pathname) != update_result::not_a_launcher)
        return false;
    if (flash_file(pathname)) {
        draw_text("[ UF2 rejected or write failed ]", 1, 0, 12, 1);
        sleep_ms(2500);
        return false;
    }
    return true;
}
#endif

typedef struct {
    bool is_directory;
    bool is_executable;
    FSIZE_t size;
    char filename[sizeof(((FILINFO*)nullptr)->fname)];
} file_item_t;

struct browser_workspace {
    char basepath[256];
    char tmp[256];
    DIR dir;
    FILINFO info;
    file_item_t item;
};

static FRESULT browser_delete_tree(const char *path, bool is_directory) {
    if (!is_directory)
        return f_unlink(path);

    DIR directory;
    FRESULT result = f_opendir(&directory, path);
    if (result != FR_OK)
        return result;

    FILINFO info;
    while (true) {
        result = f_readdir(&directory, &info);
        if (result != FR_OK || info.fname[0] == '\0')
            break;

        if (strcmp(info.fname, ".") == 0 || strcmp(info.fname, "..") == 0)
            continue;

        char child_path[256];
        const int written = snprintf(child_path, sizeof(child_path), "%s\\%s", path, info.fname);
        if (written < 0 || (size_t)written >= sizeof(child_path)) {
            result = FR_INVALID_NAME;
            break;
        }

        result = browser_delete_tree(child_path, (info.fattrib & AM_DIR) != 0);
        if (result != FR_OK)
            break;
    }

    const FRESULT close_result = f_closedir(&directory);
    if (result != FR_OK)
        return result;
    if (close_result != FR_OK)
        return close_result;

    return f_rmdir(path);
}

static bool build_path(char *destination, size_t destination_size,
                       const char *basepath, const char *filename) {
    if (!destination || destination_size == 0 || !basepath || !filename)
        return false;

    const int length = snprintf(destination, destination_size, "%s\\%s", basepath, filename);
    return length >= 0 && (size_t)length < destination_size;
}

static void draw_filebrowser_header(const char *basepath, char *title, size_t title_size) {
    snprintf(title, title_size, "SD:\\%s", basepath);
    ui_browser_draw_header(title);
}

class browser_footer {
    ui_footer_item_t builtin_[5]{};
    std::unique_ptr<ui_footer_item_t[]> extra_;
    ui_footer_item_t *items_;
    size_t count_;
    ui_footer_item_t right_{};

    static bool assign(ui_footer_item_t &item, ui_footer_item_t next) {
        const bool changed = item.key != next.key || item.label != next.label;
        item = next;
        return changed;
    }
public:
    explicit browser_footer(size_t extra_count)
        : extra_(extra_count ? new (std::nothrow) ui_footer_item_t[5 + extra_count]{} : nullptr),
          items_(extra_count ? extra_.get() : builtin_), count_(5 + extra_count) {}
    bool valid() const { return items_ != nullptr; }

    void draw(const ch_browser_options_t *options, void *context,
              const ch_browser_selection_t &selection) {
        const bool enter = !ch_browser_key_binding(options, 0x001c);
        const bool start = !ch_browser_pad_binding(options, DPAD_START);
        const char *run_label = "Run ";
        if (selection.filename) {
            if (selection.is_directory) run_label = "Open ";
            else if (ch_browser_is_firmware(selection.filename)) run_label = "Flash ";
            else if (const auto *a = ch_browser_association(options, selection.filename)) {
                if (a->label) run_label = a->label;
            }
        }
        // The primary action and registered app shortcuts take precedence.
        // Generic file utilities remain available on subsequent Tab pages.
        const size_t extra_count = count_ - 5;
        const char *primary = extra_count ? "Ent" : "Enter/START";
#ifndef HID
        // The stock USB hint uses nine cells. Keep all six actions on the
        // 53-column HDMI footer, including Open/Flash (one/two more cells
        // than Run). The full Enter/START spelling is in F1 help.
        if (!extra_count && ui_video_cols() <= 57u)
            primary = "Ent/St";
#endif
        bool changed = assign(items_[0], {enter && start ? primary :
                                          enter ? "Enter" : start ? "START" : nullptr,
                                          enter || start ? run_label : nullptr});
        for (size_t i = 0; i < extra_count; ++i) {
            const auto &key = options->hotkeys[i];
            changed |= assign(items_[i + 1], !key.enabled || key.enabled(context, &selection)
                                             ? key.hint : ui_footer_item_t{});
        }
        ui_footer_item_t *utilities = items_ + 1 + extra_count;
        changed |= assign(utilities[0], ch_browser_key_binding(options, 0x003b)
                                        ? ui_footer_item_t{} : ui_footer_item_t{"F1", "Help"});
        changed |= assign(utilities[1], ch_browser_key_binding(options, 0x003d)
                                        ? ui_footer_item_t{} : ui_footer_item_t{"F3", "View"});
        changed |= assign(utilities[2], ch_browser_key_binding(options, 0x003e)
                                        ? ui_footer_item_t{} : ui_footer_item_t{"F4", "Edit"});
        const bool f8 = !ch_browser_key_binding(options, 0x0042);
        const bool del = !ch_browser_key_binding(options, 0x0053) ||
                         !ch_browser_key_binding(options, 0xe053);
        changed |= assign(utilities[3], {f8 ? "F8" : del ? "Del" : nullptr,
                                        f8 || del ? "Del" : nullptr});
#ifndef HID
        const bool f10 = !ch_browser_key_binding(options, 0x0044);
        const bool a = !ch_browser_pad_binding(options, DPAD_A);
        changed |= assign(right_, {f10 && a ? "F10/A" : f10 ? "F10" : a ? "A" : nullptr,
                                   f10 || a ? "USB" : nullptr});
#endif
        if (changed) ui_browser_footer_reset();
        ui_browser_draw_footer(items_, count_, &right_, right_.key ? 1u : 0u);
    }
};

struct browser_less {
    bool operator()(const file_item_t &a, const file_item_t &b) const {
        // Synthetic parent entry first, then directories, then files.
        const bool parent_a = strcmp(a.filename, "..") == 0;
        const bool parent_b = strcmp(b.filename, "..") == 0;
        if (parent_a != parent_b) return parent_a;
        if (a.is_directory != b.is_directory) return a.is_directory;
        return strcmp(a.filename, b.filename) < 0;
    }
};

static void browser_help(const ch_browser_callbacks_t *callbacks) {
    const uint32_t width = TEXTMODE_COLS < 53u ? TEXTMODE_COLS - 2u : 51u;
    const uint32_t height = TEXTMODE_ROWS < 28u ? TEXTMODE_ROWS - 2u : 26u;
    const uint32_t x = (TEXTMODE_COLS - width) / 2u;
    const uint32_t y = (TEXTMODE_ROWS - height) / 2u;

    ui_input_flush();
    input = 0;
    static const char *const default_lines[] = {
        "Browser",
        "Enter/START  Open dir, run UF2, or view file",
        "F1           Help",
        "Tab          More footer shortcuts",
        "F3           View selected file",
        "F4           Edit selected file",
        "F8/Delete    Delete file or directory tree",
        "Arrows/WASD  Move selection",
        "PgUp/PgDn    Move by half page",
        "Home/End     First/last item",
#ifndef HID
        "F10/A        SD-card as USB-drive for your PC",
#endif
        "Esc/B        Leave launcher",
        "",
        "Viewer",
        "Arrows/PgUp/PgDn/Home/End  Navigate",
        "Esc/F10      Return to browser",
        "",
        "Editor",
        "F2           Save",
        "Ins          Toggle INS/OVR",
        "Ctrl+Home/End  Start/end of document",
        "Esc/F10      Exit (asks if modified)",
        "",
        "Esc/F1/F10/Enter closes this help"
    };

    const uint32_t max_rows = height - 2u;
    const uint32_t inner_width = width - 2u;
    const auto help = ch_browser_help_lines(callbacks, default_lines,
                                           sizeof(default_lines) / sizeof(default_lines[0]));
    uint32_t total_rows = 0;
    for (size_t i = 0; i < help.count; ++i) {
        const char *line = help.lines[i] ? help.lines[i] : "";
        const uint32_t len = strlen(line);
        total_rows += len ? (len + inner_width - 1u) / inner_width : 1u;
    }
    const uint32_t max_top = total_rows > max_rows ? total_rows - max_rows : 0u;
    uint32_t top = 0;
    bool redraw = true;
    while (true) {
        if (redraw) {
            ui_draw_box("Help", x, y, width, height);
            uint32_t row = 0;
            char clipped[50];
            for (size_t i = 0; i < help.count; ++i) {
                const char *line = help.lines[i] ? help.lines[i] : "";
                do {
                    uint32_t len = strlen(line);
                    if (len > inner_width) len = inner_width;
                    if (row >= top && row - top < max_rows) {
                        memcpy(clipped, line, len);
                        clipped[len] = '\0';
                        draw_text(clipped, x + 1u, y + 1u + row - top, 15, 1);
                    }
                    ++row;
                    line += len;
                } while (*line);
            }
            redraw = false;
        }
#ifdef HID
        ch_services_keyboard_poll();
#endif
        ui_key_event_t event;
        while (ui_input_poll(&event)) {
            if (event.type != UI_KEY_PRESS)
                continue;
            if (event.scancode == 0x0001 || event.scancode == 0x003B ||
                event.scancode == 0x0044 || event.scancode == 0x001C) {
                ui_input_flush();
                input = 0;
                return;
            }
            const uint32_t old_top = top;
            switch (event.scancode & 0xffu) {
                case 0x48: if (top) --top; break;
                case 0x50: if (top < max_top) ++top; break;
                case 0x49: top = top > max_rows ? top - max_rows : 0u; break;
                case 0x51: top = top + max_rows < max_top ? top + max_rows : max_top; break;
                case 0x47: top = 0; break;
                case 0x4f: top = max_top; break;
            }
            redraw |= old_top != top;
        }
        sleep_ms(1);
    }
}

// Yes / No for a question that is already on the screen
static bool confirm_wait() {
    // START / A: yes, SELECT / B: no; buttons still held do not count
    constexpr uint32_t pad_yes = DPAD_START | DPAD_A, pad_no = DPAD_SELECT | DPAD_B;
    uint32_t held = nespad_state;

    while (true) {
#ifdef HID
        ch_services_keyboard_poll();
#endif
        ui_key_event_t event;
        while (ui_input_poll(&event)) {
            if (event.type != UI_KEY_PRESS)
                continue;

            if (event.scancode == 0x001C || event.character == 'y' || event.character == 'Y') {
                ui_input_flush();
                input = 0;
                return true;
            }
            if (event.scancode == 0x0001 || event.character == 'n' || event.character == 'N') {
                ui_input_flush();
                input = 0;
                return false;
            }
        }
        ch_services_gamepad_poll();
        const uint32_t pad = nespad_state;
        held &= pad;
        if (pad & ~held & (pad_yes | pad_no)) {
            ui_input_flush();
            input = 0;
            return !(pad & ~held & pad_no);
        }
        sleep_ms(1);
    }
}

bool ch_browser_confirm(const char *title, const char *line1, const char *line2) {
    ui_input_flush();
    input = 0;
    ui_message_box(title, line1, line2, 44, 15, 1);
    return confirm_wait();
}

struct browser_request {
    ch_browser_location_t location;
    char path[256];
    ch_browser_action_fn action;
    ch_browser_hotkey_fn hotkey;
    bool is_directory;
    bool path_valid;
    uint32_t latched_pad;
};

static ch_browser_result_t browser_run_impl(const ch_browser_callbacks_t *callbacks,
                                           const ch_browser_options_t *options,
                                           browser_request &request, bool resumed) {
    // Common must never touch a hardware video driver or enter without a
    // bound, valid text surface. Resident uses its initialized fallback.
    if (ui_video_cols() < 16u || ui_video_rows() < 8u)
        return CH_BROWSER_ERROR;
    bool debounce = !resumed && (!options ||
        (!(nespad_state & DPAD_START) && !ui_input_key_down(0x001c) &&
         !ui_input_key_down(0xe01c)));
    const int per_page = (int)TEXTMODE_ROWS - 3;
    // One visible page plus scan/path workspace, only while the browser is open.
    std::unique_ptr<browser_workspace> work(new (std::nothrow) browser_workspace{});
    std::unique_ptr<file_item_t[]> items(new (std::nothrow) file_item_t[per_page]);
    if (!work || !items) {
        ui_message_box("Browser", "Not enough SRAM", nullptr, 30, 12, 1);
        sleep_ms(1500);
        return CH_BROWSER_ERROR;
    }
    auto &basepath = work->basepath;
    auto &tmp = work->tmp;
    strcpy(basepath, request.location.directory);
    browser_footer footer(options ? options->hotkey_count : 0);
    if (!footer.valid()) {
        ui_message_box("Browser", "Not enough SRAM", nullptr, 30, 12, 1);
        sleep_ms(1500);
        return CH_BROWSER_ERROR;
    }
    void *const context = callbacks ? callbacks->context : nullptr;
    bool restore_location = true;
    uint32_t previous_pad = nespad_state;
    // A chord stays consumed until all its buttons are released, even when
    // the user releases only one button of START+SELECT first.
    auto &latched_pad = request.latched_pad;
    ui_browser_footer_reset();
    directory_window<file_item_t, browser_less> window(items.get(), per_page, {});
    auto scan = [&](auto visit) {
        if (FR_OK != f_opendir(&work->dir, basepath)) return false;
        if (*basepath) {
            work->item = {};
            work->item.is_directory = true;
            strcpy(work->item.filename, "..");
            visit(work->item);
        }
        FRESULT result;
        while ((result = f_readdir(&work->dir, &work->info)) == FR_OK && *work->info.fname) {
            auto &item = work->item;
            item.is_directory = (work->info.fattrib & AM_DIR) != 0;
            item.size = work->info.fsize;
            item.is_executable = !item.is_directory &&
                ch_browser_file_kind(callbacks, work->info.fname, options) != CH_BROWSER_VIEW;
            strcpy(item.filename, work->info.fname); // same capacity as FILINFO::fname
            visit(item);
        }
        const FRESULT close_result = f_closedir(&work->dir);
        return result == FR_OK && close_result == FR_OK;
    };

    if (!ch_services_sd_mount()) {
        draw_text("SD Card not inserted or SD Card error!", 0, 2, 12, 0);

#ifdef CH_LAUNCHER_COMMON
        draw_text("Insert some FAT32 card and retry...", 0, 3, 12, 0);
        sleep_ms(1500);
        return CH_BROWSER_ERROR;
#else
        draw_text("Insert some FAT32 card and reboot...", 0, 3, 12, 0);
        // Preserve the standalone launcher's no-card recovery behavior.
        while (true) tight_loop_contents();
#endif
    }

    while (true) {
        draw_filebrowser_header(basepath, tmp, sizeof(tmp));
        if (!window.reset(scan)) {
            if (restore_location && *basepath) {
                // Remembered folders may have been removed while in the app.
                *basepath = '\0';
                request.location.filename[0] = '\0';
                continue;
            }
            ui_message_box("Browser", "Unable to read directory", nullptr, 34, 12, 1);
            sleep_ms(1500);
            return CH_BROWSER_ERROR;
        }
        const int total_files = window.total();
        int offset = 0;
        int current_item = 0;
        if (restore_location && *request.location.filename) {
            if (!window.focus(scan, [&](const file_item_t &item) {
                    return strcmp(item.filename, request.location.filename) == 0;
                }, current_item)) {
                ui_message_box("Browser", "Unable to restore selection", nullptr, 38, 12, 1);
                sleep_ms(1000);
                return CH_BROWSER_ERROR;
            }
            offset = window.offset();
        }
        restore_location = false;
        auto selection = [&]() -> ch_browser_selection_t {
            const file_item_t *item = window.count() ? &window.at(current_item) : nullptr;
            request.path_valid = item &&
                build_path(request.path, sizeof(request.path), basepath, item->filename);
            return {basepath, item ? item->filename : nullptr,
                    request.path_valid ? request.path : nullptr, item && item->is_directory};
        };
        auto remember = [&]() {
            const auto sel = selection();
            strcpy(request.location.directory, basepath);
            strcpy(request.location.filename, sel.filename ? sel.filename : "");
            request.is_directory = sel.is_directory;
        };
        footer.draw(options, context, selection());

        while (true) {
            // The service itself checks ownership; this is a no-op when
            // the resident fallback/core1 already polls the gamepads.
            ch_services_gamepad_poll();
#ifdef HID
            ch_services_keyboard_poll();
#endif
            sleep_ms(1);
#ifdef HID
            for (int i = 0; i < 99; ++i) {
                ch_services_keyboard_poll();
                sleep_ms(1);
            }
#else
            sleep_ms(99);
#endif

            bool help_requested = false;
            bool view_requested = false;
            bool edit_requested = false;
            bool delete_requested = false;
            bool footer_requested = false;
            const auto sel = selection();
            const ch_browser_hotkey_t *hotkey = nullptr;
            ui_key_event_t ui_event;
            while (ui_input_poll(&ui_event)) {
                if (ui_event.type != UI_KEY_PRESS)
                    continue;
                if (const auto *binding = ch_browser_key_binding(options, ui_event.scancode)) {
                    if (!hotkey && !ui_event.repeat &&
                        (!binding->enabled || binding->enabled(context, &sel)))
                        hotkey = binding;
                    continue;
                }
                if (ui_event.scancode == 0x003B)
                    help_requested = true;
                else if (ui_event.scancode == 0x000F)
                    footer_requested = true;
                else if (ui_event.scancode == 0x003D)
                    view_requested = true;
                else if (ui_event.scancode == 0x003E)
                    edit_requested = true;
                else if (ui_event.scancode == 0x0042 ||
                         ui_event.scancode == 0x0053 || ui_event.scancode == 0xE053)
                    delete_requested = true;
            }

            const uint32_t held = nespad_state;
            if (const auto *binding = ch_browser_pad_binding(options, held)) {
                if (!hotkey && (held & ~previous_pad & binding->gamepad) &&
                    (!binding->enabled || binding->enabled(context, &sel)))
                    hotkey = binding;
            }
            previous_pad = held;
            latched_pad &= held;
            latched_pad |= held & ~ch_browser_unclaimed_pad(options, held);
            if (hotkey) {
                remember();
                request.action = nullptr;
                request.hotkey = hotkey->run;
                input = 0;
                ui_input_flush();
                return CH_BROWSER_ACTION;
            }

            if (footer_requested && ui_browser_footer_next())
                footer.draw(options, context, selection());

            if (help_requested) {
                browser_help(callbacks);
                draw_filebrowser_header(basepath, tmp, sizeof(tmp));
            }

            if (view_requested && total_files > 0) {
                const auto &file_at_cursor = window.at(current_item);
                if (!file_at_cursor.is_directory &&
                    build_path(tmp, sizeof(tmp), basepath, file_at_cursor.filename)) {
                    input = 0;
                    file_viewer_run(tmp);
                    input = 0;
                    draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                }
            }

            if (edit_requested && total_files > 0) {
                const auto &file_at_cursor = window.at(current_item);
                if (!file_at_cursor.is_directory &&
                    build_path(tmp, sizeof(tmp), basepath, file_at_cursor.filename)) {
                    input = 0;
                    file_editor_run(tmp);
                    input = 0;
                    draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                }
            }

            if (delete_requested && total_files > 0) {
                const auto &file_at_cursor = window.at(current_item);

                if (strcmp(file_at_cursor.filename, "..") != 0) {
                    char prompt[161];
                    snprintf(prompt, sizeof(prompt), "%s '%.140s'?",
                             file_at_cursor.is_directory ? "Delete directory" : "Delete file",
                             file_at_cursor.filename);

                    const bool confirmed = ch_browser_confirm(
                        "Delete", prompt,
                        file_at_cursor.is_directory
                            ? "Enter/Y Delete directory tree  Esc/N Cancel"
                            : "Enter/Y Delete file  Esc/N Cancel");

                    if (confirmed && build_path(tmp, sizeof(tmp), basepath, file_at_cursor.filename)) {
                        ui_disk_guard_begin(file_at_cursor.is_directory
                                                ? "Deleting directory..."
                                                : "Deleting file...");
                        const FRESULT result = browser_delete_tree(tmp, file_at_cursor.is_directory);
                        ui_disk_guard_end();
                        if (result != FR_OK) {
                            ui_message_box("Delete failed",
                                           "Unable to delete selected object",
                                           file_at_cursor.filename, 46, 12, 1);
                            sleep_ms(1000);
                        }
                        // Even a failed recursive deletion may have changed the directory.
                        input = 0;
                        ui_input_flush();
                        debounce = false;
                        break; // rebuild the sorted window from SD
                    }
                    input = 0;
                    ui_input_flush();
                    draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                }
            }

            const uint32_t pad = ch_browser_unclaimed_pad(options, nespad_state) & ~latched_pad;
            const uint32_t raw_key = input;
            // The legacy held-key value drops E0, but registrations use the
            // real make code. Suppress either registered form only if down.
            const bool claimed_key =
                (ch_browser_key_binding(options, raw_key) && ui_input_key_down(raw_key)) ||
                (ch_browser_key_binding(options, 0xe000u | raw_key) &&
                 ui_input_key_down(0xe000u | raw_key));
            const uint32_t key = claimed_key ? 0u : raw_key;
            if (!debounce) {
                debounce = !(nespad_state & DPAD_START) && raw_key != 0x1C &&
                           !ui_input_key_down(0x001c) && !ui_input_key_down(0xe01c);
            }

            // ESCAPE
            if (pad & DPAD_B || key == 0x01) {
                remember();
                return CH_BROWSER_CLOSED;
            }

#ifndef HID
            // F10 / gamepad A: expose the SD card as a USB MSC device.
            if (pad & DPAD_A || key == 0x44) {
                ui_message_box("SD Cardreader mode",
                               "Mounting SD Card. Use safe eject",
                               "to continue...", 40, 13, 1);

                sleep_ms(500);

                // The PC owns the card until safe eject. No stale FAT cache.
                if (!ch_services_sd_unmount()) {
                    ui_message_box("USB", "Unable to unmount SD", nullptr, 30, 12, 1);
                    sleep_ms(1000);
                    draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                    continue;
                }
                init_pico_usb_drive();

                while (!tud_msc_ejected()) {
                    pico_usb_drive_heartbeat();
                }

                pico_usb_drive_finish_eject();
                if (!ch_services_sd_mount()) {
                    ui_message_box("USB", "Unable to remount SD", nullptr, 30, 12, 1);
                    sleep_ms(1500);
                    return CH_BROWSER_ERROR;
                }
                debounce = true;
                break;
            }
#endif

            if (pad & DPAD_DOWN || key == 0x50 || key == 0x1f) {
                if (offset + (current_item + 1) < total_files) {
                    if (current_item + 1 < per_page) {
                        current_item++;
                    }
                    else {
                        offset++;
                    }
                }
            }

            if (pad & DPAD_UP || key == 0x48 || key == 0x11) {
                if (current_item > 0) {
                    current_item--;
                }
                else if (offset > 0) {
                    offset--;
                }
            }

            int per_page2 = per_page >> 1;

            // PageDown
            if (key == 0x51) {

                int max_visible = total_files - offset;              // сколько реально видно
                int max_cursor  = max_visible > per_page ? per_page : max_visible;

                if (current_item + per_page2 < max_cursor) {
                    // Курсор помещается в пределах текущего окна
                    current_item += per_page2;
                } else {
                    // Нужно прокрутить окно
                    int new_offset = offset + per_page2;

                    if (new_offset + per_page > total_files)
                        new_offset = total_files > per_page ? total_files - per_page : 0;

                    offset = new_offset;

                    // удерживаем курсор внутри страницы
                    if (current_item >= total_files - offset)
                        current_item = total_files - offset - 1;
                }
            }
            // PageUp
            if (key == 0x49) {

                if (current_item >= per_page2) {
                    current_item -= per_page2;
                } else {
                    int shift = per_page2 - current_item;

                    if (offset >= shift) {
                        offset -= shift;
                    } else {
                        offset = 0;
                    }

                    current_item = 0;
                }
            }
            // Home
            if (key == 0x47) {
                offset = 0;
                current_item = 0;
            }
            // End
            if (key == 0x4F) {
                if (total_files > 0) {
                    if (total_files > per_page) {
                        offset = total_files - per_page;
                        current_item = per_page - 1;
                    } else {
                        offset = 0;
                        current_item = total_files - 1;
                    }
                }
            }

            if (pad & DPAD_RIGHT || key == 0x4D || key == 0x7A || key == 0x20) {
                offset += per_page;
                if (offset + (current_item + 1) > total_files) {
                    offset = total_files - (current_item + 1);
                }
            }

            if (pad & DPAD_LEFT || key == 0x4B || key == 0x1e) {
                if (offset > per_page) {
                    offset -= per_page;
                }
                else {
                    offset = 0;
                    current_item = 0;
                }
            }

            // Navigation never refers to an invisible/out-of-range entry.
            const int last_offset = total_files > per_page ? total_files - per_page : 0;
            if (offset < 0) offset = 0;
            if (offset > last_offset) offset = last_offset;
            if (!window.seek(offset, scan)) break; // directory changed or read failed
            const int visible = window.count();
            if (current_item >= visible) current_item = visible ? visible - 1 : 0;
            if (current_item < 0) current_item = 0;

            if (visible && debounce && ((pad & DPAD_START) != 0 || key == 0x1C)) {
                const auto &file_at_cursor = window.at(current_item);

                if (file_at_cursor.is_directory) {
                    if (strcmp(file_at_cursor.filename, "..") == 0) {
                        const char* lastBackslash = strrchr(basepath, '\\');
                        if (lastBackslash != nullptr) {
                            strcpy(request.location.filename, lastBackslash + 1);
                            const size_t length = lastBackslash - basepath;
                            basepath[length] = '\0';
                            restore_location = true;
                        }
                    }
                    else {
                        if (!build_path(tmp, sizeof(tmp), basepath, file_at_cursor.filename)) {
                            ui_message_box("Directory", "Path is too long", nullptr, 34, 12, 1);
                            sleep_ms(800);
                            debounce = false;
                            draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                            continue;
                        }
                        strcpy(basepath, tmp);
                    }
                    debounce = false;
                    break;
                }

                if (!build_path(tmp, sizeof(tmp), basepath, file_at_cursor.filename)) {
                    ui_message_box("File", "Path is too long", file_at_cursor.filename, 42, 12, 1);
                    sleep_ms(800);
                    draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                } else if (file_at_cursor.is_executable) {
                    const auto action = ch_browser_file_action(callbacks, options, file_at_cursor.filename);
                    input = 0;
                    ui_input_flush();
                    if (action) {
                        remember();
                        request.action = action;
                        request.hotkey = nullptr;
                        // Returning destroys the workspace and page before
                        // executing any ROM/UF2 callback.
                        return CH_BROWSER_ACTION;
                    }
                    ui_message_box("File", "Action unavailable", nullptr, 34, 12, 1);
                    sleep_ms(1000);
                    debounce = false;
                    break;
                } else {
                    input = 0;
                    file_viewer_run(tmp);
                    input = 0;
                    debounce = false;
                    draw_filebrowser_header(basepath, tmp, sizeof(tmp));
                }
            }

            footer.draw(options, context, selection());
            if (!visible) ui_status_draw("Empty directory", 11, 1);
            for (int i = 0; i < per_page; i++) {
                uint8_t color = 11;
                uint8_t bg_color = 1;
                const uint32_t width = TEXTMODE_COLS - 2u;
                if (i < visible) {
                    const auto &item = window.at(i);
                    if (i == current_item) {
                        color = 0;
                        bg_color = 3;
                        snprintf(tmp, sizeof(tmp), "Size: %lu KiB, File %d of %d",
                                 (unsigned long)(item.size / 1024), offset + i + 1, total_files);
                        ui_status_draw(tmp, 11, 1);
                    }
                    color = item.is_directory ? 15 : color;
                    color = item.is_executable ? 10 : color;
                    const auto len = strlen(item.filename);
                    memset(tmp, ' ', width);
                    memcpy(tmp, item.filename, len < width ? len : width);
                } else {
                    memset(tmp, ' ', width);
                }
                tmp[width] = '\0';
                draw_text(tmp, 1, i + 1, color, bg_color);
            }
        }
    }
}

ch_browser_result_t ch_browser_run_ex(const ch_browser_callbacks_t *callbacks,
                                      const ch_browser_options_t *options) {
    if (!ch_browser_options_valid(options)) return CH_BROWSER_ERROR;
    // Keep the two path buffers and remembered filename off the small core0
    // stack (2 KiB in standalone Resident). No persistent allocation.
    std::unique_ptr<browser_request> storage(new (std::nothrow) browser_request{});
    if (!storage) return CH_BROWSER_ERROR;
    auto &request = *storage;
    // An emulator can enter from a menu with buttons still held. Do not
    // deliver those buttons to the browser until they have been released.
    if (options) request.latched_pad = nespad_state;
    if (options && options->location) {
        request.location = *options->location;
        request.location.directory[sizeof(request.location.directory) - 1] = '\0';
        request.location.filename[sizeof(request.location.filename) - 1] = '\0';
    }
    bool resumed = false;
    void *const context = callbacks ? callbacks->context : nullptr;
    for (;;) {
        const auto result = browser_run_impl(callbacks, options, request, resumed);
        if (options && options->location && result != CH_BROWSER_ERROR)
            *options->location = request.location;
        if (result != CH_BROWSER_ACTION) return result;
        bool close;
        if (request.hotkey) {
            const ch_browser_selection_t sel = {request.location.directory,
                *request.location.filename ? request.location.filename : nullptr,
                request.path_valid ? request.path : nullptr, request.is_directory};
            close = request.hotkey(context, &sel);
        } else {
            close = request.action(context, request.path);
        }
        if (close) return CH_BROWSER_ACTION;
        input = 0;
        ui_input_flush();
        resumed = true;
    }
}

ch_browser_result_t ch_browser_run(const ch_browser_callbacks_t *callbacks) {
    return ch_browser_run_ex(callbacks, nullptr);
}

#ifndef CH_LAUNCHER_COMMON
static bool resident_flash_action(void *, const char *path) {
    return load_firmware(path);
}

void filebrowser(void) {
    const ch_browser_callbacks_t callbacks = {nullptr, nullptr, nullptr,
                                              resident_flash_action, nullptr};
    (void)ch_browser_run(&callbacks);
}

static bool application_has_menu(void) {
    const uint32_t marker = ((const uint32_t*)ZERO_BLOCK_ADDRESS)[1023];
    if (marker != 0x3836d91a && marker != 0x3836d91b)
        return false;
    ch_launcher_abi_v1 abi;
    memcpy(&abi, (const void*)(ZERO_BLOCK_ADDRESS + CH_LAUNCHER_ABI_OFFSET), sizeof(abi));
    return uf2_policy::valid_abi(abi) && (abi.capabilities & CH_LAUNCHER_CAP_MENU);
}

__attribute__((constructor))
static void before_main(void) {
    volatile uint32_t *const ui_magic = (volatile uint32_t*)(mailbox_end - 4);
    volatile uint32_t *const boot_magic = (volatile uint32_t*)(mailbox_end - 8);
    const uint32_t command = ch_handoff_pending();
    if (command == CH_HANDOFF_FLASH) {
        // Explicit app request takes precedence over stale legacy SRAM words.
        *ui_magic = 0;
        *boot_magic = 0;
        return; // consumed by main(), after the launcher runtime is initialized
    }
    const bool menu = command == CH_HANDOFF_ENTER_MENU && application_has_menu();
    ch_handoff_clear(); // also discard stale MENU_READY / invalid requests
    if (command == CH_HANDOFF_ENTER_MENU && !menu) {
        *ui_magic = 0x17F00FFF; // invalidated app: fall back to stock browser
        *boot_magic = 0;
        return;
    }
    if (menu || (*ui_magic != 0x17F00FFF && *boot_magic == 0x383da910)) {
        *boot_magic = 0;
        const uint32_t marker = ((const uint32_t*)ZERO_BLOCK_ADDRESS)[1023];
        if (marker != 0x3836d91a && marker != 0x3836d91b)
            return; // no valid archived application; stay in the launcher
        ch_launcher_abi_v1 abi;
        memcpy(&abi, (const void*)(ZERO_BLOCK_ADDRESS + CH_LAUNCHER_ABI_OFFSET), sizeof(abi));
        if (menu) *ui_magic = 0;
        if (marker == 0x3836d91a && !watchdog_hw->scratch[0] && uf2_policy::valid_abi(abi) &&
            (abi.capabilities & CH_LAUNCHER_CAP_OWNER_HANDOFF)) {
            const uint32_t app_reset = *(const uint32_t *)(ZERO_BLOCK_ADDRESS + app_vector_offset + 4);
            ch_handoff_set(menu ? CH_HANDOFF_OWNER_MENU_READY : CH_HANDOFF_OWNER_READY, app_reset);
        } else if (menu) {
            ch_handoff_set(CH_HANDOFF_MENU_READY, 0);
        }
        if (marker == 0x3836d91b) {  // magic 5
            asm volatile (
                "mov r0, %[start]\n"
                "ldr r1, =%[vtable]\n"
                "str r0, [r1]\n"
                "ldmia r0, {r0, r1}\n"
                "msr msp, r0\n"
                "bx r1\n"
                :: [start] "r" (XIP_BASE + (64ul << 10)), [vtable] "X" (PPB_BASE + CH_APP_VTOR_OFFSET)
            );
        } else {
            // The application's flash vectors remain at the low address.
            // Reset is taken from its archived original first sector.
            asm volatile (
#if CH_EXPERIMENTAL_HIGH_VECTORS || PICO_RP2040
                "ldr r0, =%[app_vtor]\n"
                "ldr r1, =%[vtor_reg]\n"
                "str r0, [r1]\n"
                "dsb\n"
                "isb\n"
#endif
                "ldr r0, =%[zb_addr]\n"
                "ldmia r0, {r0, r1}\n"
                "msr msp, r0\n"
                "bx r1\n"
                :: [zb_addr] "X" (ZERO_BLOCK_ADDRESS + app_vector_offset)
#if CH_EXPERIMENTAL_HIGH_VECTORS || PICO_RP2040
                , [app_vtor] "X" (XIP_BASE + app_vector_offset), [vtor_reg] "X" (PPB_BASE + CH_APP_VTOR_OFFSET)
                : "r0", "r1", "memory"
#endif
            );
        }
        __unreachable();
    }
}

const uint8_t erase_blok[4096]
    __aligned(4096)
    __attribute__((section(".erase_block"), used)) = { 0 };

static void start_browser_video(void) {
    // Standalone fallback only. Application-owned video does not use this path.
    if (!ch_fallback_video_start()) {
        // No framebuffer, hence no safe UI for reporting allocation failure.
        // No flash has been modified; leave USB recovery available.
        reset_usb_boot(0, 0);
        while (true) tight_loop_contents();
    }
}

/* Called with SD mounted. Consume the file even on malformed input; the
 * scratch request has already been consumed, so stale files never trigger it. */
static bool read_flash_request(char path[256], uint32_t expected_hash) {
    FIL file;
    if (f_open(&file, CH_HANDOFF_REQUEST_FILE, FA_READ) != FR_OK)
        return false;
    const auto size = f_size(&file);
    UINT count = 0;
    bool ok = size > 0 && size <= CH_HANDOFF_PATH_MAX &&
              f_read(&file, path, (UINT)size, &count) == FR_OK && count == size;
    if (f_close(&file) != FR_OK)
        ok = false;
    if (f_unlink(CH_HANDOFF_REQUEST_FILE) != FR_OK)
        ok = false;
    if (!ok || !ch_handoff_valid_path(path, count) ||
        ch_handoff_path_hash(path, count) != expected_hash)
        return false;
    path[count] = 0;
    return true;
}

extern "C" void ch_resident_activity_led_init(void);

int main() {
    // The LED: SD card and flash erase/program only (resident_activity_led.c)
    ch_resident_activity_led_init();
#if PICO_RP2040
    // HDMI needs 252 MHz; raise the core voltage before changing clk_sys.
    vreg_set_voltage(VREG_VOLTAGE_1_30);
    sleep_ms(10);
#endif
    set_sys_clock_khz(252 * KHZ, 0);

    // Core1 has not been started yet. Probe the same service used by UF2.
    const uint32_t ints = save_and_disable_interrupts();
    const bool flash_ready = ch_resident_service_api.flash_capacity_locked() != 0;
    restore_interrupts(ints);
    const bool psram_present = ch_resident_psram_probe();
    ui_browser_set_storage_services((flash_ready ? CH_UI_STORAGE_FLASH : 0u) |
                                    (psram_present ? CH_UI_STORAGE_PSRAM : 0u));

    ch_resident_service_api.input_init();

    if (ch_handoff_pending() == CH_HANDOFF_FLASH) {
        const uint32_t expected_hash = watchdog_hw->scratch[2];
        ch_handoff_clear(); // single shot, before mounting or writing flash
        static char path[256];
        start_browser_video();
        if (ch_services_sd_mount()) {
            if (read_flash_request(path, expected_hash))
                load_firmware(path); // success resets; failure returns
            else {
                draw_text("[ Invalid UF2 request ]", 1, 0, 12, 1);
                sleep_ms(2500);
            }
            ch_services_sd_unmount();
        }
        // Failure must expose the stock browser, not re-enter the app menu.
        filebrowser();
    }

    // external magic to force UI
	bool magic = *(uint32_t*)(mailbox_end - 4) == 0x17F00FFF;
    if (magic) {
        *(uint32_t*)(mailbox_end - 4) = 0;
    } else {
        // not yet flashed (internal magics)
        magic = ((uint32_t*)ZERO_BLOCK_ADDRESS)[1023] != 0x3836d91a // MAGIC 2
                && ((uint32_t*)ZERO_BLOCK_ADDRESS)[1023] != 0x3836d91b; // MAGIC 5
    }
    
    if (ch_services_sd_mount()) {
        static FIL f;
        if (f_open(&f, "/.firmware", FA_READ) == FR_OK) {
            f_close(&f);
        } else {
            magic = true; // we have no SD card marker (may be removed to force pass into UI)
        }
        ch_services_sd_unmount();
    } // else no-sdcard mode

    for (int i = 20; i--;) {
        ch_services_gamepad_poll();
#ifdef HID
        for (int j = 0; j < 50; ++j) {
            ch_services_keyboard_poll();
            sleep_ms(1);
        }
#else
        sleep_ms(50);
#endif

        // F12 Boot to USB FIRMWARE UPDATE mode
        if (((nespad_state & DPAD_START) && !(nespad_state & DPAD_SELECT)) || input == 0x58) {
            reset_usb_boot(0, 0);
        }

        // ABI-aware firmware owns its menu and file associations. Legacy
        // applications continue to use the original resident browser.
        if (magic || (nespad_state && !(nespad_state & DPAD_START)) || (input && input != 0x58)) {
            if (application_has_menu()) {
                ch_handoff_set(CH_HANDOFF_ENTER_MENU, 0);
                watchdog_enable(100, true);
                while (1) { }
            }
            start_browser_video();
            filebrowser();
        }
    }

    *(uint32_t*)(mailbox_end - 8) = 0x383da910; // magic 3
    watchdog_enable(100, true);
    while(1);
    __unreachable();
}
#endif // !CH_LAUNCHER_COMMON: resident boot and main
