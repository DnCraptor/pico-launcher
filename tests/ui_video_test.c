#include "../src/ui/ui_video.h"
#include <assert.h>
#include <string.h>
#include "graphics.h"

static uint32_t cols = 40, rows = 30;
static unsigned hits;
static uint32_t last_length, last_x, last_y;
static uint8_t last_fg, last_bg;
static bool query(void *context, ui_video_info_t *info) {
    assert(context == &cols);
    *info = (ui_video_info_t){cols, rows, 320, 240, 8, 8};
    return true;
}
static void draw(void *context, const char *text, uint32_t length,
                 uint32_t x, uint32_t y, uint8_t fg, uint8_t bg) {
    assert(context == &cols);
    assert(text && length && length <= strlen(text));
    ++hits; last_length = length; last_x = x; last_y = y; last_fg = fg; last_bg = bg;
}
static unsigned fallback_hits;
void draw_text(const char *text, uint32_t x, uint32_t y, uint8_t fg, uint8_t bg) {
    assert(text && x < TEXTMODE_COLS && y < TEXTMODE_ROWS);
    (void)fg; (void)bg; ++fallback_hits;
}
int main(void) {
    const ui_video_backend_t backend = {&cols, query, draw};
    assert(ui_video_cols() == TEXTMODE_COLS && ui_video_rows() == TEXTMODE_ROWS);
    ui_video_draw_text("fallback", 0, 0, 1, 2);
    assert(fallback_hits == 1);
    const uint32_t modes[] = {40, 53, 60, 80};
    for (unsigned i = 0; i < sizeof(modes)/sizeof(modes[0]); ++i) {
        cols = modes[i];
        assert(ui_video_bind(&backend));
        assert(ui_video_cols() == cols && ui_video_rows() == rows);
        unsigned before = hits;
        ui_video_draw_text("abcdef", cols-2, rows-1, 15, 1);
        assert(hits == before+1 && last_length == 2 && last_x == cols-2 && last_y == rows-1);
        assert(last_fg == 15 && last_bg == 1);
        ui_video_draw_text("abcdef", cols, 0, 0, 0);
        ui_video_draw_text("abcdef", 0, rows, 0, 0);
        ui_video_draw_text("", 0, 0, 0, 0);
        ui_video_draw_text(0, 0, 0, 0, 0);
        assert(hits == before+1);
    }
    cols = 0;
    assert(!ui_video_bind(&backend));
    assert(ui_video_cols() == 80);
    ui_video_unbind();
    assert(ui_video_cols() == TEXTMODE_COLS);
    ui_video_draw_text("fallback", 0, 0, 1, 2);
    assert(fallback_hits == 2);
    return 0;
}
