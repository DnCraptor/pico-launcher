#include "ui_video.h"
#ifndef CH_LAUNCHER_COMMON
#include "graphics.h"
#endif

static ui_video_backend_t active;
static uint32_t cols, rows;

bool ui_video_bind(const ui_video_backend_t *backend) {
    ui_video_info_t info = {0};
    if (!backend || !backend->get_info || !backend->draw_text ||
        !backend->get_info(backend->context, &info) ||
        info.cols < 16u || info.cols > 160u || info.rows < 8u || info.rows > 100u)
        return false;
    active = *backend;
    cols = info.cols;
    rows = info.rows;
    return true;
}

void ui_video_unbind(void) {
    active = (ui_video_backend_t){0};
    cols = rows = 0;
}

#ifdef CH_LAUNCHER_COMMON
uint32_t ui_video_cols(void) { return cols; }
uint32_t ui_video_rows(void) { return rows; }
#else
uint32_t ui_video_cols(void) { return cols ? cols : TEXTMODE_COLS; }
uint32_t ui_video_rows(void) { return rows ? rows : TEXTMODE_ROWS; }
#endif

void ui_video_draw_text(const char *text, uint32_t x, uint32_t y, uint8_t fg, uint8_t bg) {
    const uint32_t width = ui_video_cols();
    if (!text || x >= width || y >= ui_video_rows()) return;
    uint32_t length = 0;
    while (length < width - x && text[length]) ++length;
    if (!length) return;
    if (active.draw_text) {
        active.draw_text(active.context, text, length, x, y, fg, bg);
    }
#ifndef CH_LAUNCHER_COMMON
    else {
        /* Fallback draw_text is also clipped at the framebuffer boundary. */
        draw_text(text, x, y, fg, bg);
    }
#endif
}
