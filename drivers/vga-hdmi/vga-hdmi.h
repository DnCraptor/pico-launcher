#pragma once
#include <stdbool.h>
#include <stdint.h>

/* VGA and HDMI in one image, on the same pins: the output is found at
 * power-on. Both drivers are used as they are (vga_part.c, hdmi_part.c);
 * the text width depends on the output that was found. */
#ifdef __cplusplus
extern "C" {
#endif
extern bool SELECT_VGA; /* set by video_detect_output(), before graphics_init() */
void video_detect_output(void);
uint32_t video_text_cols(void);
#ifdef __cplusplus
}
#endif

#define TEXTMODE_COLS (video_text_cols())
#define TEXTMODE_ROWS 30
#define RGB888(r, g, b) ((r<<16) | (g << 8 ) | b )
