#pragma once
/* Pure decoders of the murmulator I2C joysticks (host-testable).
 * Every pad is reduced to the (S)NES bits of nespad.h by position, like the
 * GPIO NES pad and the USB pads: the k-th bit a (S)NES pad shifts out is
 * bit 2k of nespad_state (A/B, Select, Start, Up, Down, Left, Right, then the
 * SNES A, X, L, R). */
#include <stdint.h>
#include <stdbool.h>

#define CH_I2CJOY_A      0x000001u /* NES A, SNES B, south */
#define CH_I2CJOY_B      0x000004u /* NES B, SNES Y, west */
#define CH_I2CJOY_SELECT 0x000010u
#define CH_I2CJOY_START  0x000040u
#define CH_I2CJOY_UP     0x000100u
#define CH_I2CJOY_DOWN   0x000400u
#define CH_I2CJOY_LEFT   0x001000u
#define CH_I2CJOY_RIGHT  0x004000u
#define CH_I2CJOY_EAST   0x010000u /* SNES A (DPAD_Y) */
#define CH_I2CJOY_NORTH  0x040000u /* SNES X (DPAD_X) */
#define CH_I2CJOY_LT     0x100000u
#define CH_I2CJOY_RT     0x200000u
#define CH_I2CJOY_ZL     0x400000u
#define CH_I2CJOY_ZR     0x800000u

/* The joysticks library word: bit 15 is the first bit shifted out of a
 * (S)NES pad, bit 4 the twelfth; 1 = pressed. The PCF8574/PCF8575 and
 * MCP23017 button boards are wired in this order (P0/GPA = the Dendy byte). */
static inline uint32_t ch_i2cjoy_from_word(uint16_t pressed) {
    uint32_t out = 0;
    for (unsigned k = 0; k < 12; ++k)
        if (pressed & (0x8000u >> k)) out |= 1u << (2 * k);
    return out;
}

static inline uint32_t ch_i2cjoy_from_i16(uint16_t pressed) {
    const uint8_t hi = (uint8_t)(pressed>>8), lo = (uint8_t)(pressed & 0xff00u);
    uint32_t out = 0;
    if (hi & 0x01) out |= CH_I2CJOY_RIGHT;
    if (hi & 0x02) out |= CH_I2CJOY_LEFT;
    if (hi & 0x04) out |= CH_I2CJOY_DOWN;
    if (hi & 0x08) out |= CH_I2CJOY_UP;
    if (hi & 0x10) out |= CH_I2CJOY_START;
    if (hi & 0x20) out |= CH_I2CJOY_SELECT;
    if (hi & 0x40) out |= CH_I2CJOY_A;
    if (hi & 0x80) out |= CH_I2CJOY_B;
    if (lo & 0x01) out |= CH_I2CJOY_NORTH;
    if (lo & 0x02) out |= CH_I2CJOY_EAST;
    if (lo & 0x04) out |= CH_I2CJOY_LT;
    if (lo & 0x08) out |= CH_I2CJOY_RT;
    return out;   
}

/* One (S)NES pad read through an expander, 13 clocks; line[k] is the data
 * line level of clock k (0 = pressed). A NES pad shifts out its grounded
 * serial input after 8 bits: the 13th bit then reads "pressed" and only the
 * first 8 bits are real. An SNES pad reads 1 there. */
static inline uint32_t ch_i2cjoy_from_serial(uint16_t pressed13) {
    uint16_t word = (uint16_t)(pressed13 << 3);
    if (word & 0x0008u) word &= 0xff00u;
    return ch_i2cjoy_from_word(word);
}

/* SEGA pad through an expander: raw[0..15] are the four select-high/low
 * reads of both ports in turn (cycle i: high = raw[4i + port],
 * low = raw[4i + 2 + port]); lines are active low.
 * Up D0, Down D1, Left D2, Right D3, B/A D4, C/Start D5; a six-button pad
 * reads all directions low in the third low phase and Z Y X Mode in the
 * fourth high phase. B -> A, A -> B (their places), C -> Select. */
static inline uint32_t ch_i2cjoy_sega(const uint8_t raw[16], unsigned port) {
    const uint8_t hi = (uint8_t)~raw[port], lo = (uint8_t)~raw[2 + port];
    uint32_t out = 0;
    if (hi & 0x01) out |= CH_I2CJOY_UP;
    if (hi & 0x02) out |= CH_I2CJOY_DOWN;
    if (hi & 0x04) out |= CH_I2CJOY_LEFT;
    if (hi & 0x08) out |= CH_I2CJOY_RIGHT;
    if (hi & 0x10) out |= CH_I2CJOY_A;      /* B */
    if (hi & 0x20) out |= CH_I2CJOY_SELECT; /* C */
    if (lo & 0x10) out |= CH_I2CJOY_B;      /* A */
    if (lo & 0x20) out |= CH_I2CJOY_START;
    if (((uint8_t)~raw[10 + port] & 0x0f) == 0x0f) { /* six buttons */
        const uint8_t x = (uint8_t)~raw[12 + port];
        if (x & 0x01) out |= CH_I2CJOY_RT;    /* Z */
        if (x & 0x02) out |= CH_I2CJOY_EAST;  /* Y */
        if (x & 0x04) out |= CH_I2CJOY_NORTH; /* X */
        if (x & 0x08) out |= CH_I2CJOY_LT;    /* Mode */
    }
    return out;
}

/* Wii extension report (unencrypted). fmt 0: Nunchuk (6 bytes);
 * 1, 2, 3: Classic Controller data formats (6, 9, 8 bytes). cx/cy: the left
 * stick centre read at start. Classic buttons by place, like a SNES pad:
 * b -> A, y -> B, a -> East, x -> North; L/ZL -> LT, R/ZR -> RT,
 * + -> Start, - -> Select. The left stick moves the directions too. */
static inline uint32_t ch_i2cjoy_wii(unsigned fmt, const uint8_t *r, uint8_t cx, uint8_t cy) {
    uint32_t out = 0;
    int x, y, dead;
    if (fmt == 0) {
        if (!(r[5] & 0x01)) out |= CH_I2CJOY_B; /* Z */
        if (!(r[5] & 0x02)) out |= CH_I2CJOY_A; /* C */
        x = r[0]; y = r[1]; dead = 48;
    } else {
        const unsigned o = fmt == 1 ? 4 : fmt == 2 ? 7 : 6;
        const uint8_t b0 = (uint8_t)~r[o], b1 = (uint8_t)~r[o + 1];
        if (b0 & 0x02) out |= CH_I2CJOY_RT;     /* R */
        if (b0 & 0x04) out |= CH_I2CJOY_START;  /* + */
        if (b0 & 0x10) out |= CH_I2CJOY_SELECT; /* - */
        if (b0 & 0x20) out |= CH_I2CJOY_LT;     /* L */
        if (b0 & 0x40) out |= CH_I2CJOY_DOWN;
        if (b0 & 0x80) out |= CH_I2CJOY_RIGHT;
        
        if (b1 & 0x01) out |= CH_I2CJOY_UP;
        if (b1 & 0x02) out |= CH_I2CJOY_LEFT;
        if (b1 & 0x04) out |= CH_I2CJOY_ZR;     /* ZR */
        if (b1 & 0x08) out |= CH_I2CJOY_NORTH;  /* x */
        if (b1 & 0x10) out |= CH_I2CJOY_A;      /* a */
        if (b1 & 0x20) out |= CH_I2CJOY_EAST;   /* y */
        if (b1 & 0x40) out |= CH_I2CJOY_B;      /* b */
        if (b1 & 0x80) out |= CH_I2CJOY_ZL;     /* ZL */
        if (fmt == 1) { x = r[0] & 0x3f; y = r[1] & 0x3f; dead = 12; }
        else { x = r[0]; y = r[2]; dead = 48; }
    }
    x -= cx; y -= cy;
    if (x > dead) out |= CH_I2CJOY_RIGHT;
    if (x < -dead) out |= CH_I2CJOY_LEFT;
    if (y > dead) out |= CH_I2CJOY_UP;
    if (y < -dead) out |= CH_I2CJOY_DOWN;
    return out;
}
