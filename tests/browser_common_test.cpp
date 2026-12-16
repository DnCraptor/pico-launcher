#include "browser_api.h"
#include "ui/browser_dispatch.h"
#include <cassert>
#include <cstring>

struct test_context {
    unsigned classified = 0;
    unsigned actions = 0;
    unsigned drawn = 0;
    uint32_t length = 0;
    uint32_t width = 40;
};

static bool classify(void *p, const char *name) {
    auto &ctx = *static_cast<test_context *>(p);
    ++ctx.classified;
    const char *ext = strrchr(name, '.');
    return ext && strcmp(ext, ".gb") == 0;
}
static bool open_rom(void *p, const char *name) {
    ++static_cast<test_context *>(p)->actions;
    return strcmp(name, "\\games\\test.gb") == 0;
}
static bool flash_firmware(void *, const char *) { return false; }
static const char *const *custom_help(void *, size_t *count) {
    static const char *const lines[] = {"ROM Help", nullptr, "Run"};
    *count = 3;
    return lines;
}
static const char *const *empty_help(void *, size_t *count) {
    *count = 0;
    return nullptr;
}
static bool geometry(void *p, ui_video_info_t *info) {
    info->cols = static_cast<test_context *>(p)->width;
    info->rows = 30;
    return true;
}
static void draw(void *p, const char *, uint32_t length,
                 uint32_t x, uint32_t y, uint8_t, uint8_t) {
    auto &ctx = *static_cast<test_context *>(p);
    assert(y < 30 && x + length <= ctx.width);
    ctx.length = length;
    ++ctx.drawn;
}

int main() {
    test_context ctx;
    ch_browser_callbacks_t cb{&ctx, classify, open_rom, flash_firmware, custom_help};
    assert(ch_browser_file_kind(&cb, "test.uf2") == CH_BROWSER_FIRMWARE);
    assert(ch_browser_file_kind(&cb, "TEST.UF2") == CH_BROWSER_FIRMWARE);
    assert(ch_browser_file_kind(&cb, "test.m2p2") == CH_BROWSER_FIRMWARE);
    assert(ctx.classified == 0); // application cannot override firmware association
    assert(ch_browser_file_kind(&cb, "test.gb") == CH_BROWSER_APPLICATION);
    assert(ch_browser_file_kind(&cb, "readme.txt") == CH_BROWSER_VIEW);
    assert(ch_browser_action(&cb, CH_BROWSER_APPLICATION) == open_rom);
    assert(ch_browser_action(&cb, CH_BROWSER_FIRMWARE) == flash_firmware);
    assert(ch_browser_action(&cb, CH_BROWSER_VIEW) == nullptr);
    assert(ch_browser_action(&cb, CH_BROWSER_APPLICATION)(cb.context, "\\games\\test.gb"));
    assert(ctx.actions == 1);
    cb.open_file = nullptr;
    assert(ch_browser_file_kind(&cb, "test.gb") == CH_BROWSER_VIEW);
    assert(ch_browser_file_kind(nullptr, "test.gb") == CH_BROWSER_VIEW);
    assert(ch_browser_file_kind(nullptr, "test.uf2") == CH_BROWSER_FIRMWARE);
    assert(ch_browser_action(nullptr, CH_BROWSER_FIRMWARE) == nullptr);
    const char *const defaults[] = {"Default Help"};
    auto help = ch_browser_help_lines(&cb, defaults, 1);
    assert(help.count == 3 && !strcmp(help.lines[0], "ROM Help") && !help.lines[1]);
    cb.get_help = empty_help;
    help = ch_browser_help_lines(&cb, defaults, 1);
    assert(help.lines == defaults && help.count == 1);
    cb.get_help = nullptr;
    assert(ch_browser_help_lines(&cb, defaults, 1).lines == defaults);

    // Common must link and operate without graphics.h or a draw_text symbol.
    assert(ui_video_cols() == 0 && ui_video_rows() == 0);
    ui_video_draw_text("nothing", 0, 0, 1, 0);
    assert(ctx.drawn == 0);
    ui_video_backend_t backend{&ctx, geometry, draw};
    assert(ui_video_bind(&backend));
    assert(ui_video_cols() == 40 && ui_video_rows() == 30);
    ui_video_draw_text("ABCDE", 38, 29, 1, 0);
    assert(ctx.drawn == 1 && ctx.length == 2);
    ui_video_draw_text("invalid", 40, 0, 1, 0);
    assert(ctx.drawn == 1);
    ctx.width = 8;
    assert(!ui_video_bind(&backend));
    assert(ui_video_cols() == 40);
    ui_video_unbind();
    assert(ui_video_cols() == 0 && ui_video_rows() == 0);
    ui_video_draw_text("nothing", 0, 0, 1, 0);
    assert(ctx.drawn == 1);
}
