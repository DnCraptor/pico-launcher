#ifndef UI_INPUT_H
#define UI_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ui_key_event_type {
    UI_KEY_PRESS = 1,
    UI_KEY_RELEASE = 2,
} ui_key_event_type_t;

enum {
    UI_MOD_SHIFT = 1u << 0,
    UI_MOD_CTRL  = 1u << 1,
    UI_MOD_ALT   = 1u << 2,
    UI_MOD_CAPS  = 1u << 3,
};

typedef struct ui_key_event {
    uint16_t scancode;
    uint8_t type; /* ui_key_event_type_t; keep the input queue compact */
    uint8_t modifiers;
    char character;
    bool repeat; /* typematic make received while already down */
} ui_key_event_t;

/* Core0 before starting a producer on core1; single-core Resident uses IRQ
 * masking as before. The claim lasts for this image's CRT lifetime. */
void ui_input_enable_multicore(void);
void ui_input_handle_scancode(uint32_t raw_scancode);
bool ui_input_poll(ui_key_event_t *event);
void ui_input_flush(void);
void ui_input_set_blocked(bool blocked);
bool ui_input_is_blocked(void);
bool ui_input_key_down(uint16_t scancode);
uint8_t ui_input_modifiers(void);

#ifdef __cplusplus
}
#endif

#endif
