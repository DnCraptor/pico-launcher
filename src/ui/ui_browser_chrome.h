#ifndef CH_UI_BROWSER_CHROME_H
#define CH_UI_BROWSER_CHROME_H

#include "ui_footer.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CH_UI_STORAGE_FLASH = 1u,
    CH_UI_STORAGE_PSRAM = 2u
};

/* Report positively detected storage or application-initialized services. */
void ui_browser_set_storage_services(uint32_t services);
void ui_browser_draw_header(const char *title);

/* Borrowed array and strings, valid until replaced or cleared. No allocation.
 * This is presentation only: it does not register key/action handlers.
 * NULL/0 clears the extension and resets pagination. Call from the UI core. */
void ui_browser_set_footer_items(const ui_footer_item_t *items, size_t count);
void ui_browser_draw_footer(const ui_footer_item_t *left, size_t left_count,
                            const ui_footer_item_t *right, size_t right_count);
/* Restart paging after the set of visible shortcuts changes. */
void ui_browser_footer_reset(void);
/* Advance on Tab; returns false when there is only one page. */
bool ui_browser_footer_next(void);

#ifdef __cplusplus
}
#endif
#endif
