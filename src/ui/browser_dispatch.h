#ifndef CH_BROWSER_DISPATCH_H
#define CH_BROWSER_DISPATCH_H

#include "browser_api.h"
#include <string.h>

enum ch_browser_kind { CH_BROWSER_VIEW, CH_BROWSER_FIRMWARE, CH_BROWSER_APPLICATION };

static inline bool ch_browser_extension_equal(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        const char x = *a >= 'A' && *a <= 'Z' ? *a + ('a' - 'A') : *a;
        const char y = *b >= 'A' && *b <= 'Z' ? *b + ('a' - 'A') : *b;
        if (x != y) return false;
        ++a; ++b;
    }
    return !*a && !*b;
}

static inline bool ch_browser_is_firmware(const char *filename) {
    const char *ext = filename ? strrchr(filename, '.') : nullptr;
    return ext && (ch_browser_extension_equal(ext + 1, "uf2") ||
                   ch_browser_extension_equal(ext + 1, DEP_EXT));
}

static inline const ch_browser_association_t *ch_browser_association(
        const ch_browser_options_t *options, const char *filename) {
    const char *ext = filename ? strrchr(filename, '.') : nullptr;
    if (ext && options) {
        for (size_t i = 0; i < options->association_count; ++i) {
            const auto &a = options->associations[i];
            if (a.open && ch_browser_extension_equal(ext + 1, a.extension)) return &a;
        }
    }
    return nullptr;
}

static inline ch_browser_kind ch_browser_file_kind(const ch_browser_callbacks_t *cb,
                                                    const char *filename,
                                                    const ch_browser_options_t *options = nullptr) {
    if (!filename) return CH_BROWSER_VIEW;
    if (ch_browser_is_firmware(filename)) return CH_BROWSER_FIRMWARE;
    if (ch_browser_association(options, filename) ||
        (cb && cb->can_open && cb->open_file && cb->can_open(cb->context, filename)))
        return CH_BROWSER_APPLICATION;
    return CH_BROWSER_VIEW;
}

static inline ch_browser_action_fn ch_browser_action(const ch_browser_callbacks_t *cb,
                                                     ch_browser_kind kind) {
    if (!cb) return nullptr;
    if (kind == CH_BROWSER_FIRMWARE) return cb->flash_firmware;
    if (kind == CH_BROWSER_APPLICATION) return cb->open_file;
    return nullptr;
}

static inline ch_browser_action_fn ch_browser_file_action(
        const ch_browser_callbacks_t *cb, const ch_browser_options_t *options,
        const char *filename) {
    if (ch_browser_is_firmware(filename))
        return cb ? cb->flash_firmware : nullptr;
    if (const auto *association = ch_browser_association(options, filename)) return association->open;
    return ch_browser_action(cb, ch_browser_file_kind(cb, filename));
}

static inline const ch_browser_hotkey_t *ch_browser_key_binding(
        const ch_browser_options_t *options, uint16_t scancode) {
    if (options && scancode) {
        for (size_t i = 0; i < options->hotkey_count; ++i) {
            const auto &key = options->hotkeys[i];
            if (key.scancode == scancode) return &key;
        }
    }
    return nullptr;
}

static inline const ch_browser_hotkey_t *ch_browser_pad_binding(
        const ch_browser_options_t *options, uint32_t held) {
    const ch_browser_hotkey_t *best = nullptr;
    unsigned bits = 0;
    if (options) {
        for (size_t i = 0; i < options->hotkey_count; ++i) {
            const auto &key = options->hotkeys[i];
            if (!key.gamepad || (held & key.gamepad) != key.gamepad) continue;
            const unsigned n = __builtin_popcount(key.gamepad);
            if (n > bits) { best = &key; bits = n; }
        }
    }
    return best;
}

/* All matching registrations claim their buttons, not just the one selected
 * for dispatch. This also prevents a disabled custom action falling through
 * to the stock action on the same button. */
static inline uint32_t ch_browser_unclaimed_pad(const ch_browser_options_t *options,
                                                uint32_t held) {
    uint32_t claimed = 0;
    if (options) {
        for (size_t i = 0; i < options->hotkey_count; ++i) {
            const uint32_t mask = options->hotkeys[i].gamepad;
            if (mask && (held & mask) == mask) claimed |= mask;
        }
    }
    return held & ~claimed;
}

static inline bool ch_browser_options_valid(const ch_browser_options_t *opts) {
    if (!opts) return true;
    if ((opts->association_count && !opts->associations) ||
        (opts->hotkey_count && !opts->hotkeys) ||
        opts->hotkey_count > SIZE_MAX / sizeof(ui_footer_item_t) - 5u)
        return false;
    for (size_t i = 0; i < opts->association_count; ++i) {
        const auto &a = opts->associations[i];
        if (!a.extension || !*a.extension || strchr(a.extension, '.') || !a.open)
            return false;
        for (size_t j = 0; j < i; ++j)
            if (ch_browser_extension_equal(opts->associations[j].extension, a.extension))
                return false;
    }
    for (size_t i = 0; i < opts->hotkey_count; ++i) {
        const auto &k = opts->hotkeys[i];
        if ((!k.scancode && !k.gamepad) || k.scancode == 0x000f || !k.run)
            return false;
        for (size_t j = 0; j < i; ++j) {
            const auto &prev = opts->hotkeys[j];
            if ((k.scancode && k.scancode == prev.scancode) ||
                (k.gamepad && k.gamepad == prev.gamepad)) return false;
        }
    }
    return true;
}

struct ch_browser_help_view {
    const char *const *lines;
    size_t count;
};

static inline ch_browser_help_view ch_browser_help_lines(const ch_browser_callbacks_t *cb,
                                                        const char *const *defaults,
                                                        size_t default_count) {
    size_t count = 0;
    if (cb && cb->get_help) {
        const char *const *lines = cb->get_help(cb->context, &count);
        if (lines && count) return {lines, count};
    }
    return {defaults, default_count};
}

#endif
