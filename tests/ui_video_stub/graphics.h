#pragma once
#include <stdint.h>
#define TEXTMODE_COLS 53u
#define TEXTMODE_ROWS 30u
void draw_text(const char *text, uint32_t x, uint32_t y, uint8_t fg, uint8_t bg);
