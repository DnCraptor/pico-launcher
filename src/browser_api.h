#ifndef CH_BROWSER_API_H
#define CH_BROWSER_API_H

#include <stdbool.h>
#include <stddef.h>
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

ch_browser_result_t ch_browser_run(const ch_browser_callbacks_t *callbacks);

#ifdef __cplusplus
}
#endif
#endif
