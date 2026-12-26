#include "fallback_video.h"
#include "resident_services.h"
#include "graphics.h"
#include <cstdlib>
#include <pico.h>
#include <pico/multicore.h>
#include <pico/sem.h>
#include <pico/stdlib.h>

namespace {
uint8_t *screen;
semaphore_t ready;

void __time_critical_func(fallback_render_core)() {
    multicore_lockout_victim_init();
    graphics_init();
    graphics_set_bgcolor(0x000000);
    graphics_set_offset(0, 0);
    graphics_set_mode(TEXTMODE_DEFAULT);
    graphics_set_buffer(screen, TEXTMODE_COLS, TEXTMODE_ROWS);
    graphics_set_textbuffer(screen);
    clrScr(1);
    sem_release(&ready);

    constexpr uint64_t frame_tick = 16666;
    uint64_t tick = time_us_64();
#ifdef TFT
    uint64_t last_renderer_tick = tick;
#endif
    uint64_t last_input_tick = tick;
    while (true) {
#ifdef TFT
        if (tick >= last_renderer_tick + frame_tick) {
            refresh_lcd();
            last_renderer_tick = tick;
        }
#endif
        if (tick >= last_input_tick + frame_tick * 5) {
            ch_services_gamepad_poll();
            last_input_tick = tick;
        }
        tick = time_us_64();
        tight_loop_contents();
    }
}
}

bool ch_fallback_video_start(void) {
    if (screen) return true;
#if defined(VGA) && defined(HDMI)
    video_detect_output(); // before the text width is used
#endif
    // Core0 allocates before launching core1. Never free while video DMA is live.
    screen = static_cast<uint8_t *>(calloc(TEXTMODE_COLS * TEXTMODE_ROWS, 2));
    if (!screen) return false;
    sem_init(&ready, 0, 1);
    ch_services_gamepad_use_core1();
    multicore_launch_core1(fallback_render_core);
    sem_acquire_blocking(&ready);
    // Preserve the previous settling delay, but only after initialization.
    sleep_ms(250);
    return true;
}
