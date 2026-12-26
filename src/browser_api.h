#ifndef CH_BROWSER_API_H
#define CH_BROWSER_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ui/ui_video.h"
#include "ui/ui_browser_chrome.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Same-CRT source interface, not the cross-image ABI. The caller initializes
 * input and owns the video mode. Common requires ui_video_bind() first;
 * geometry must remain stable until ch_browser_run() returns. Core0 only,
 * non-reentrant; close all application files before entering the browser.
 * The service owns the mounted SD volume and leaves it mounted on return.
 */
typedef bool (*ch_browser_action_fn)(void *context, const char *path);
typedef struct ch_browser_callbacks {
    void *context;
    /* Pure filename classification during a FatFS directory scan. No I/O. */
    bool (*can_open)(void *context, const char *filename);
    /* A true result closes the browser; false rebuilds the directory.
     * The callback must report its own failure and preserve the text surface
     * on false. The path is borrowed only for the call. */
    ch_browser_action_fn open_file;
    /* UF2 and the board's legacy firmware suffix always use this callback.
     * No resident writer in Common: caller must select a safe boot service.
     * NULL means the firmware action is unavailable. */
    ch_browser_action_fn flash_firmware;
    /* Borrowed array of NUL-terminated text lines, valid for the Help dialog.
     * NULL/zero means use the standard Help. NULL entries are blank lines. */
    const char *const *(*get_help)(void *context, size_t *count);
} ch_browser_callbacks_t;

typedef enum ch_browser_result {
    CH_BROWSER_CLOSED = 0,
    CH_BROWSER_ACTION = 1,
    CH_BROWSER_ERROR = 2
} ch_browser_result_t;

/* Declarative, per-invocation registrations. Arrays and strings are borrowed
 * until run_ex returns; no global registrations or cross-image pointers. */
typedef struct ch_browser_association {
    const char *extension; /* ASCII extension without the dot, case-insensitive */
    ch_browser_action_fn open;
    const char *label; /* optional Enter/START hint, e.g. "Import " */
} ch_browser_association_t;

typedef struct ch_browser_location {
    char directory[256]; /* empty for root, otherwise e.g. "\\GB" */
    char filename[256];  /* empty when nothing is selected */
} ch_browser_location_t;

typedef struct ch_browser_selection {
    const char *directory;
    const char *filename; /* NULL for an empty directory */
    const char *path;     /* NULL for no selection or a path longer than 255 bytes */
    bool is_directory;
} ch_browser_selection_t;

typedef bool (*ch_browser_hotkey_fn)(void *context, const ch_browser_selection_t *selection);
typedef struct ch_browser_hotkey {
    uint16_t scancode;    /* PS/2 set 1 make code (including E0); 0 = none */
    uint32_t gamepad;     /* DPAD_* mask; 0 = none; all bits must be held */
    ui_footer_item_t hint; /* omitted when key/label are both NULL */
    /* Optional pure availability predicate, evaluated on the current selection.
     * A disabled registration hides its hint AND consumes its binding.
     * Neither predicate nor classification may do I/O or change the UI. */
    ch_browser_hotkey_fn enabled;
    /* Same true=close, false=redraw contract as open_file. Called only after
     * the directory workspace is released; selection strings borrowed. */
    ch_browser_hotkey_fn run;
} ch_browser_hotkey_t;

typedef struct ch_browser_options {
    const ch_browser_association_t *associations;
    size_t association_count;
    const ch_browser_hotkey_t *hotkeys;
    size_t hotkey_count;
    /* Optional in/out directory and focus, updated on close and before any
     * action. A missing remembered entry selects the first available entry. */
    ch_browser_location_t *location;
} ch_browser_options_t;

/* Registrations override stock bindings (Tab is reserved for footer pages).
 * Longer gamepad chords take precedence over shorter bindings. Firmware
 * suffixes retain priority over application associations. All handlers use
 * callbacks->context (or NULL). No modifier-specific keyboard bindings. */
ch_browser_result_t ch_browser_run_ex(const ch_browser_callbacks_t *callbacks,
                                      const ch_browser_options_t *options);
ch_browser_result_t ch_browser_run(const ch_browser_callbacks_t *callbacks);

/* Yes/No box over the browser, for its callbacks: Enter / Y / START / A
 * or Esc / N / SELECT / B. */
bool ch_browser_confirm(const char *title, const char *line1, const char *line2);

#ifdef __cplusplus
}
#endif
#endif
