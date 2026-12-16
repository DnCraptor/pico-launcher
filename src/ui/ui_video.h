#ifndef CH_UI_VIDEO_H
#define CH_UI_VIDEO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Internal text surface contract; not yet an exported launcher ABI. A bound
 * application has already entered text mode and owns its framebuffer.
 * Geometry stays stable until unbind/rebind, and no PSRAM is allocated here. */
typedef struct ui_video_info {
    uint32_t cols, rows;
    uint32_t pixel_width, pixel_height;
    uint32_t cell_width, cell_height;
} ui_video_info_t;

typedef struct ui_video_backend {
    void *context;
    bool (*get_info)(void *context, ui_video_info_t *info);
    void (*draw_text)(void *context, const char *text, uint32_t length,
                      uint32_t x, uint32_t y, uint8_t fg, uint8_t bg);
} ui_video_backend_t;

/* A rejected bind leaves the current backend unchanged. NULL is not a bind.
 * Caller handles driver lifecycle; unbind selects resident fallback, or
 * disables output in Common (geometry is then 0x0). */
bool ui_video_bind(const ui_video_backend_t *backend);
void ui_video_unbind(void);
uint32_t ui_video_cols(void);
uint32_t ui_video_rows(void);
void ui_video_draw_text(const char *text, uint32_t x, uint32_t y, uint8_t fg, uint8_t bg);

#ifdef __cplusplus
}
#endif
#endif
