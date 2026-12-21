/* cc -std=c11 -Wall -Wextra -Werror tests/i2c_joy_decode_test.c -o /tmp/i2cjoy && /tmp/i2cjoy */
#include "../drivers/i2cjoy/i2c_joy_decode.h"
#include "../drivers/nespad/nespad.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

uint32_t nespad_state, nespad_state2;

int main(void) {
    /* the library word: 0x8000 is the first bit a pad shifts out */
    assert(ch_i2cjoy_from_word(0x8000) == DPAD_A);
    assert(ch_i2cjoy_from_word(0x4000) == DPAD_B);
    assert(ch_i2cjoy_from_word(0x2000) == DPAD_SELECT);
    assert(ch_i2cjoy_from_word(0x1000) == DPAD_START);
    assert(ch_i2cjoy_from_word(0x0800) == DPAD_UP);
    assert(ch_i2cjoy_from_word(0x0400) == DPAD_DOWN);
    assert(ch_i2cjoy_from_word(0x0200) == DPAD_LEFT);
    assert(ch_i2cjoy_from_word(0x0100) == DPAD_RIGHT);
    assert(ch_i2cjoy_from_word(0x0080) == DPAD_Y);
    assert(ch_i2cjoy_from_word(0x0040) == DPAD_X);
    assert(ch_i2cjoy_from_word(0x0020) == DPAD_LT);
    assert(ch_i2cjoy_from_word(0x0010) == DPAD_RT);
    assert(ch_i2cjoy_from_word(0x000f) == 0);
    /* PCF8575 Dendy byte on P0, active low: Start + Right pressed */
    {
        const uint8_t d0 = (uint8_t)~(0x10 | 0x01), d1 = 0xff;
        assert(ch_i2cjoy_from_word((uint16_t)~(d0 << 8 | d1)) == (DPAD_START | DPAD_RIGHT));
    }
    /* serial: bit 12 is the first clock. A NES pad reads its grounded
       serial input from the 9th clock on: only 8 bits are kept. */
    assert(ch_i2cjoy_from_serial(1u << 12 | 1u << 4 | 1u << 0) == DPAD_A);
    /* SNES pad: the 13th bit is released, all 12 bits */
    assert(ch_i2cjoy_from_serial(1u << 11 | 1u << 4 | 1u << 1) == (DPAD_B | DPAD_Y | DPAD_RT));
    /* SEGA, pad 1 on port A: B + Start, three buttons */
    {
        uint8_t raw[16];
        memset(raw, 0xff, sizeof raw);
        raw[0] = (uint8_t)~0x10; raw[2] = (uint8_t)~0x20;
        assert(ch_i2cjoy_sega(raw, 0) == (DPAD_A | DPAD_START));
        assert(ch_i2cjoy_sega(raw, 1) == 0);
        raw[10] = 0xf0;                      /* six buttons */
        raw[12] = (uint8_t)~(0x04 | 0x08);   /* X + Mode */
        assert(ch_i2cjoy_sega(raw, 0) == (DPAD_A | DPAD_START | DPAD_X | DPAD_LT));
        raw[13] = (uint8_t)~0x01; raw[1] = (uint8_t)~0x08;
        assert(ch_i2cjoy_sega(raw, 1) == DPAD_RIGHT); /* pad 2 is a three-button pad */
    }
    /* Wii Classic, high resolution: b, + and the stick to the left */
    {
        uint8_t r[8] = {128 - 60, 128, 128, 128, 0, 0, 0xff, 0xff};
        r[6] &= (uint8_t)~0x04; r[7] &= (uint8_t)~0x40;
        assert(ch_i2cjoy_wii(3, r, 128, 128) == (DPAD_A | DPAD_START | DPAD_LEFT));
        r[0] = 128; r[6] = 0xff; r[7] = (uint8_t)~(0x01 | 0x10);
        assert(ch_i2cjoy_wii(3, r, 128, 128) == (DPAD_UP | DPAD_Y));
    }
    /* Wii Classic format 1: buttons at 4/5, 6-bit stick */
    {
        uint8_t r[6] = {32, 32 + 20, 0, 0, (uint8_t)~0x10, 0xff};
        assert(ch_i2cjoy_wii(1, r, 32, 32) == (DPAD_SELECT | DPAD_UP));
    }
    /* Nunchuk: Z, stick down */
    {
        uint8_t r[6] = {128, 128 - 70, 0, 0, 0, (uint8_t)~0x01};
        assert(ch_i2cjoy_wii(0, r, 128, 128) == (DPAD_A | DPAD_DOWN));
    }
    puts("i2c_joy_decode_test: OK");
    return 0;
}
