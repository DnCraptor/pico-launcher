#ifndef CH_BROWSER_DISPATCH_H
#define CH_BROWSER_DISPATCH_H

#include "browser_api.h"
#include <string.h>

enum ch_browser_kind { CH_BROWSER_VIEW, CH_BROWSER_FIRMWARE, CH_BROWSER_APPLICATION };

static inline ch_browser_kind ch_browser_file_kind(const ch_browser_callbacks_t *cb,
                                                    const char *filename) {
    if (!filename) return CH_BROWSER_VIEW;
    const char *ext = strrchr(filename, '.');
    if (ext) {
        ++ext;
        if (strcmp(ext, "uf2") == 0 || strcmp(ext, "UF2") == 0 || strcmp(ext, DEP_EXT) == 0)
            return CH_BROWSER_FIRMWARE;
    }
    if (cb && cb->can_open && cb->open_file && cb->can_open(cb->context, filename))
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
