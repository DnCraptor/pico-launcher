#include "ui_browser_chrome.h"
#include "ui_video.h"
#include "ui_widgets.h"
#include <string.h>

static uint32_t storage_services;
static const ui_footer_item_t *extra_items;
static size_t extra_count, first_item, next_item;
static bool multiple_pages;

void ui_browser_set_storage_services(uint32_t services) {
    storage_services = services & (CH_UI_STORAGE_FLASH | CH_UI_STORAGE_PSRAM);
}

void ui_browser_draw_header(const char *title) {
    const uint32_t cols = ui_video_cols();
    const uint32_t rows = ui_video_rows();
    const char *badge = "";
    switch (storage_services) {
        case CH_UI_STORAGE_FLASH: badge = "[FLASH]"; break;
        case CH_UI_STORAGE_PSRAM: badge = "[PSRAM]"; break;
        case CH_UI_STORAGE_FLASH | CH_UI_STORAGE_PSRAM: badge = "[FLASH/PSRAM]"; break;
    }
    if (!*badge) {
        ui_draw_box(title, 0, 0, cols, rows - 1u);
        return;
    }
    ui_draw_box(NULL, 0, 0, cols, rows - 1u);
    const uint32_t badge_len = (uint32_t)strlen(badge);
    const uint32_t badge_x = cols - 1u - badge_len;
    ui_video_draw_text(badge, badge_x, 0, 10, 1);
    /* Preserve both frame corners and one cell between title and badge. */
    if (title && *title && badge_x > 2u) {
        char caption[161]; /* ui_video_bind accepts at most 160 columns. */
        const uint32_t room = badge_x - 2u;
        uint32_t len = 0;
        while (len < room && title[len]) {
            caption[len] = title[len];
            ++len;
        }
        caption[len] = '\0';
        ui_video_draw_text(caption, 1u + (room - len) / 2u, 0, 14, 3);
    }
}

void ui_browser_set_footer_items(const ui_footer_item_t *items, size_t count) {
    extra_items = items;
    extra_count = items ? count : 0;
    ui_browser_footer_reset();
}

void ui_browser_footer_reset(void) {
    first_item = next_item = 0;
    multiple_pages = false;
}

/* Labels supplied by older callers may include trailing separator spaces.
 * Normalize them here so layout and drawing use the same cell count. */
static size_t text_width(const char *text) {
    size_t n = text ? strlen(text) : 0u;
    while (n && text[n - 1] == ' ') --n;
    return n;
}

static size_t item_width(const ui_footer_item_t *item) {
    const size_t key = text_width(item->key), label = text_width(item->label);
    return key + label + (key && label ? 1u : 0u);
}

static const ui_footer_item_t *item_at(size_t index,
                                      const ui_footer_item_t *left, size_t left_count,
                                      const ui_footer_item_t *right, size_t right_count) {
    if (index < left_count) return left + index;
    index -= left_count;
    if (index < extra_count) return extra_items + index;
    index -= extra_count;
    return index < right_count ? right + index : NULL;
}

/* Clip to the page limit, not merely the screen edge. */
static uint32_t draw_part(const char *s, uint32_t x, uint32_t limit, uint8_t bg) {
    if (!s || x >= limit) return x;
    char part[161];
    size_t len = text_width(s);
    if (len > limit - x) len = limit - x;
    memcpy(part, s, len);
    part[len] = '\0';
    if (len) ui_video_draw_text(part, x, ui_video_rows() - 1u, 0, bg);
    return x + (uint32_t)len;
}

static uint32_t draw_item(const ui_footer_item_t *item, uint32_t x, uint32_t limit) {
    x = draw_part(item->key, x, limit, 7);
    if (x < limit && text_width(item->key) && text_width(item->label)) ++x;
    return draw_part(item->label, x, limit, 3);
}

void ui_browser_draw_footer(const ui_footer_item_t *left, size_t left_count,
                            const ui_footer_item_t *right, size_t right_count) {
    if (!left) left_count = 0;
    if (!right) right_count = 0;
    const uint32_t cols = ui_video_cols();
    const size_t total = left_count + extra_count + right_count;
    size_t width = 0, right_width = 0;
    for (size_t i = 0; i < total; ++i) {
        const size_t w = item_width(item_at(i, left, left_count, right, right_count));
        if (!w) continue;
        width += w + (width ? 1u : 0u);
        if (i >= left_count + extra_count)
            right_width += w + (right_width ? 1u : 0u);
    }
    ui_fill_row(ui_video_rows() - 1u, 0, 3);
    multiple_pages = width > cols;
    if (!multiple_pages) {
        first_item = next_item = 0;
        uint32_t x = 0;
        const uint32_t right_x = cols - (uint32_t)right_width;
        for (size_t i = 0; i < left_count + extra_count; ++i) {
            const ui_footer_item_t *item = item_at(i, left, left_count, right, right_count);
            if (!item_width(item)) continue;
            if (x) ++x;
            x = draw_item(item, x, right_x);
        }
        x = right_x;
        for (size_t i = 0; i < right_count; ++i) {
            if (!item_width(right + i)) continue;
            if (x != right_x) ++x;
            x = draw_item(right + i, x, cols);
        }
        return;
    }
    /* Keep a visible, fixed navigation hint even on narrow TV modes. */
    const uint32_t limit = cols - 5u;
    if (first_item >= total) first_item = 0;
    uint32_t x = 0;
    size_t i = first_item;
    for (; i < total; ++i) {
        const ui_footer_item_t *item = item_at(i, left, left_count, right, right_count);
        const size_t w = item_width(item);
        if (!w) continue;
        if (x && w + 1u > limit - x) break;
        if (x) ++x;
        x = draw_item(item, x, limit);
        if (x >= limit) { ++i; break; }
    }
    while (i < total && !item_width(item_at(i, left, left_count, right, right_count))) ++i;
    next_item = i < total ? i : 0;
    ui_video_draw_text("Tab", cols - 4u, ui_video_rows() - 1u, 0, 7);
    ui_video_draw_text("+", cols - 1u, ui_video_rows() - 1u, 0, 3);
}

bool ui_browser_footer_next(void) {
    if (!multiple_pages) return false;
    first_item = next_item;
    return true;
}
