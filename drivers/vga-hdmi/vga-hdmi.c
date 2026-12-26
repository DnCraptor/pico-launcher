#include "graphics.h"
#include "hardware/gpio.h"
#include "pico/time.h"

bool SELECT_VGA = true;
uint8_t *text_buffer;

#define DRIVER(p) \
    void p##graphics_init(void); \
    void p##graphics_set_mode(enum graphics_mode_t mode); \
    void p##graphics_set_buffer(uint8_t *buffer, uint16_t width, uint16_t height); \
    void p##graphics_set_offset(int x, int y); \
    void p##graphics_set_palette(uint8_t i, uint32_t color); \
    void p##graphics_set_textbuffer(uint8_t *buffer); \
    void p##graphics_set_bgcolor(uint32_t color888); \
    void p##clrScr(uint8_t color);
DRIVER(vga_)
DRIVER(hdmi_)
void vga_graphics_set_flashmode(bool flash_line, bool flash_frame);

#define PIN_A VGA_BASE_PIN
#define PIN_B (VGA_BASE_PIN + 1)

/* Both pins as inputs under the same pull: bit 0 is A, bit 1 is B */
static uint32_t levels(bool up) {
    for (uint pin = PIN_A; pin <= PIN_B; ++pin) {
        gpio_init(pin);
        gpio_set_pulls(pin, up, !up);
    }
    sleep_ms(33);
    return gpio_get(PIN_A) | (uint32_t)gpio_get(PIN_B) << 1;
}

/* A is driven to the level, B is pulled to the opposite one: does B follow? */
static bool linked(bool level) {
    gpio_init(PIN_A);
    gpio_put(PIN_A, level);
    gpio_set_dir(PIN_A, GPIO_OUT);
    gpio_init(PIN_B);
    gpio_set_pulls(PIN_B, !level, level);
    sleep_ms(33);
    return gpio_get(PIN_B) == level;
}

/* The same decision as in Murmulator OS 2 and pico-nes: VGA holds both pins
 * low against the pull-up, each on its own, or both high and tied together.
 * The pins are left without pulls: these disturb the HDMI clock pair. */
void video_detect_output(void) {
    const uint32_t down = levels(false), up = levels(true);
    SELECT_VGA = (down == 0 && up == 0 && !linked(true)) ||
                 (down == 3 && up == 3 && linked(false));
    for (uint pin = PIN_A; pin <= PIN_B; ++pin) {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
}

uint32_t video_text_cols(void) { return SELECT_VGA ? 80u : 53u; }

#define CALL(name, ...) do { if (SELECT_VGA) vga_##name(__VA_ARGS__); else hdmi_##name(__VA_ARGS__); } while (0)

void graphics_init(void) { CALL(graphics_init); }
void graphics_set_mode(enum graphics_mode_t mode) { CALL(graphics_set_mode, mode); }
void graphics_set_buffer(uint8_t *buffer, uint16_t width, uint16_t height) {
    CALL(graphics_set_buffer, buffer, width, height);
}
void graphics_set_offset(int x, int y) { CALL(graphics_set_offset, x, y); }
void graphics_set_palette(uint8_t i, uint32_t color) { CALL(graphics_set_palette, i, color); }
void graphics_set_bgcolor(uint32_t color888) { CALL(graphics_set_bgcolor, color888); }
void graphics_set_textbuffer(uint8_t *buffer) {
    text_buffer = buffer;
    CALL(graphics_set_textbuffer, buffer);
}
void graphics_set_flashmode(bool flash_line, bool flash_frame) {
    if (SELECT_VGA) vga_graphics_set_flashmode(flash_line, flash_frame);
}
void clrScr(uint8_t color) { CALL(clrScr, color); }
