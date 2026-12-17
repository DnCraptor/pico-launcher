#include "../src/ui/ui_browser_chrome.h"
#include "../src/ui/ui_video.h"
#include "../src/ui/ui_widgets.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Isolate the layout from Pico hardware. Mock the text surface and widgets. */
static uint32_t cols = 53, rows = 30;
static char top[161], bottom[161];

uint32_t ui_video_cols(void) { return cols; }
uint32_t ui_video_rows(void) { return rows; }
void ui_video_draw_text(const char *s, uint32_t x, uint32_t y, uint8_t fg, uint8_t bg) {
    (void)fg; (void)bg;
    assert(s && x < cols && y < rows && strlen(s) <= cols - x);
    assert(y == 0 || y == rows - 1);
    memcpy((y == 0 ? top : bottom) + x, s, strlen(s));
}
void ui_fill_row(uint32_t y, uint8_t fg, uint8_t bg) {
    (void)fg; (void)bg;
    assert(y == rows - 1);
    memset(bottom, ' ', cols); bottom[cols] = '\0';
}
void ui_draw_box(const char *title, uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    assert(x == 0 && y == 0 && width == cols && height == rows - 1);
    memset(top, '=', cols); top[cols] = '\0';
    top[0] = '['; top[cols - 1] = ']';
    if (title) {
        size_t n = strlen(title);
        if (n > cols - 2) n = cols - 2;
        memcpy(top + 1, title, n);
    }
}

int main(void) {
    const uint32_t modes[] = {16, 40, 53, 60, 80, 160};
    const ui_footer_item_t left[] = {
        {"Enter/START", "Run "}, {"F1", "Help "}, {"F3", "View "},
        {"F4", "Edit "}, {"F8", "Del "}
    };
    const ui_footer_item_t extra[] = {{"R", "Rec "}, {"P", "Play "}, {"B", "Demo "}};
    const ui_footer_item_t right[] = {{"F10/A", "USB"}};
    for (size_t m = 0; m < sizeof(modes)/sizeof(modes[0]); ++m) {
        cols = modes[m]; rows = m == 0 ? 8 : 30;
        const char *title = "SD:\\very long directory name with FLASH and PSRAM in the name";
        ui_browser_set_storage_services(0);
        ui_browser_draw_header("SD:\\");
        assert(!strstr(top, "FLASH") && !strstr(top, "PSRAM"));
        ui_browser_set_storage_services(CH_UI_STORAGE_FLASH);
        ui_browser_draw_header("SD:\\");
        assert(!memcmp(top + cols - 8, "[FLASH]", 7));
        assert(!strstr(top, "PSRAM"));
        ui_browser_set_storage_services(CH_UI_STORAGE_PSRAM);
        ui_browser_draw_header("SD:\\");
        assert(!memcmp(top + cols - 8, "[PSRAM]", 7));
        assert(!strstr(top, "FLASH"));
        ui_browser_set_storage_services(CH_UI_STORAGE_FLASH | CH_UI_STORAGE_PSRAM);
        ui_browser_draw_header(title);
        assert(top[0] == '[' && top[cols - 1] == ']');
        assert(!memcmp(top + cols - 14, "[FLASH/PSRAM]", 13));
        ui_browser_set_footer_items(extra, sizeof(extra)/sizeof(extra[0]));
        ui_browser_draw_footer(left, 5, right, 1);
        char first[161]; strcpy(first, bottom);
        unsigned seen = 0, pages = 0;
        do {
            if (strstr(bottom, "Rec")) seen |= 1;
            if (strstr(bottom, "Play")) seen |= 2;
            if (strstr(bottom, "Demo")) seen |= 4;
            if (strstr(bottom, "USB")) seen |= 8;
            if (strstr(bottom, "Enter/START")) seen |= 16;
            if (!ui_browser_footer_next()) break;
            assert(!strcmp(bottom + cols - 4, "Tab+"));
            ui_browser_draw_footer(left, 5, right, 1);
            assert(++pages <= 10);
        } while (strcmp(first, bottom));
        assert(seen == 31);
        if (cols >= 80) assert(pages == 0);
        else assert(pages > 0);
        ui_browser_set_footer_items(NULL, 0);
        ui_browser_draw_footer(NULL, 0, right, 1);
        assert(!ui_browser_footer_next());
        assert(!strcmp(bottom + cols - 9, "F10/A USB"));
        assert(!strstr(bottom, "Rec"));
    }
    cols = 16;
    const ui_footer_item_t padded[] = {{"12345678901", ""}, {"abcdefghijk", ""}, {NULL, NULL}};
    ui_browser_set_footer_items(NULL, 0);
    ui_browser_draw_footer(padded, 3, NULL, 0);
    assert(!memcmp(bottom, "12345678901", 11));
    assert(ui_browser_footer_next());
    ui_browser_draw_footer(padded, 3, NULL, 0);
    assert(!memcmp(bottom, "abcdefghijk", 11));
    assert(ui_browser_footer_next());
    ui_browser_draw_footer(padded, 3, NULL, 0);
    assert(!memcmp(bottom, "12345678901", 11));
    puts("ui_browser_chrome_test: OK");
    return 0;
}
