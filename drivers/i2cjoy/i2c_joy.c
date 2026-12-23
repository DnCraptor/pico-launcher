/* Murmulator I2C joysticks, after the murmulator "joysticks" library
 * (util_i2c_joy, util_i2c_PCF857X, util_i2c_MCP23017, util_Wii_Joy).
 * Differences: every transfer has a timeout (a held bus never hangs the
 * caller), MCP23017 writes are one transaction (register, data), the Wii
 * report is requested one poll ahead (no busy waits), and the pads are
 * mapped to nespad.h bits by position (i2c_joy_decode.h). */
#include "i2c_joy.h"
#include "i2c_joy_decode.h"
#include <hardware/gpio.h>
#include <hardware/i2c.h>
#include <pico/time.h>

enum {
    JOY_NONE,
    JOY_WII,
    JOY_PCF_8,
    JOY_PCF_16,
    JOY_PCF_NES,
    JOY_PCF_SEGA,
    JOY_MCP_16,
    JOY_MCP_NES,
    JOY_MCP_SEGA,
};

#define ADDR_PCF_16   0x20
#define ADDR_PCF_NES  0x21
#define ADDR_PCF_SEGA 0x22
#define ADDR_MCP_16   0x23
#define ADDR_MCP_NES  0x24
#define ADDR_MCP_SEGA 0x25
#define ADDR_PCF_8    0x26
#define ADDR_WII      0x52

#define MCP_IODIRA 0x00
#define MCP_IOCON  0x0a
#define MCP_GPPUA  0x0c
#define MCP_GPIOA  0x12

#define POLL_US 4000u

static i2c_inst_t *bus;
static uint8_t type;
static uint8_t addr;
static uint8_t wii_fmt, wii_len, wii_cx, wii_cy;
static uint32_t last_poll;
static uint32_t state1, state2;

static int wr(const uint8_t *src, size_t len) {
    return i2c_write_timeout_us(bus, addr, src, len, false, 1000 + 100 * len);
}

static int rd(uint8_t *dst, size_t len) {
    return i2c_read_timeout_us(bus, addr, dst, len, false, 1000 + 100 * len);
}

static bool present(uint8_t a) {
    uint8_t b;
    addr = a;
    return rd(&b, 1) == 1;
}

static bool mcp_set(uint8_t reg, uint8_t a, uint8_t b) {
    const uint8_t v[3] = {reg, a, b};
    return wr(v, 3) == 3;
}

static bool mcp_get(uint8_t *dst, size_t len) {
    const uint8_t reg = MCP_GPIOA;
    return wr(&reg, 1) == 1 && rd(dst, len) == (int)len;
}

static bool wii_start(void) {
    static const uint8_t init1[2] = {0xf0, 0x55}, init2[2] = {0xfb, 0x00};
    static const uint8_t id_reg = 0xfa, hires[2] = {0xfe, 0x03}, data_reg = 0x00;
    uint8_t id[6], r[9];
    if (wr(init1, 2) != 2) return false;
    sleep_ms(1);
    if (wr(init2, 2) != 2) return false;
    sleep_ms(1);
    if (wr(&id_reg, 1) != 1) return false;
    sleep_us(200);
    if (rd(id, 6) != 6 || id[2] != 0xa4 || id[3] != 0x20) return false;
    if (id[5] == 0x00) {
        wii_fmt = 0; /* Nunchuk */
    } else {
        /* Classic: ask for the 8-byte high resolution format, then take
           what the pad reports (clones may keep format 1 or 2). */
        wr(hires, 2);
        sleep_ms(1);
        if (wr(&id_reg, 1) == 1) {
            sleep_us(200);
            if (rd(id, 6) != 6) return false;
        }
        wii_fmt = id[4] >= 1 && id[4] <= 3 ? id[4] : 1;
    }
    wii_len = wii_fmt == 2 ? 9 : wii_fmt == 3 ? 8 : 6;
    wii_cx = wii_fmt == 1 ? 32 : 128;
    wii_cy = wii_cx;
    /* The stick centre: one report taken at start. */
    if (wr(&data_reg, 1) == 1) {
        sleep_us(200);
        if (rd(r, wii_len) == wii_len && !(r[0] == 0xff && r[1] == 0xff)) {
            if (wii_fmt == 1) { wii_cx = r[0] & 0x3f; wii_cy = r[1] & 0x3f; }
            else { wii_cx = r[0]; wii_cy = wii_fmt == 0 ? r[1] : r[2]; }
        }
    }
    wr(&data_reg, 1); /* the first report of the polls */
    return true;
}

static bool configure(void) {
    switch (type) {
    case JOY_WII:      return wii_start();
    case JOY_MCP_16:   return mcp_set(MCP_IODIRA, 0xff, 0xff) && mcp_set(MCP_GPPUA, 0xff, 0xff);
    case JOY_MCP_NES:  return mcp_set(MCP_IOCON, 0x00, 0x00) && mcp_set(MCP_IODIRA, 0xf3, 0xf3) &&
                              mcp_set(MCP_GPPUA, 0xf3, 0xf3);
    case JOY_MCP_SEGA: return mcp_set(MCP_IOCON, 0x00, 0x00) && mcp_set(MCP_IODIRA, 0x3f, 0x3f) &&
                              mcp_set(MCP_GPPUA, 0x3f, 0x3f);
    default:           return true;
    }
}

static void release_pins(unsigned sda, unsigned scl) {
    i2c_deinit(bus);
    gpio_set_function(sda, GPIO_FUNC_NULL);
    gpio_set_function(scl, GPIO_FUNC_NULL);
    gpio_disable_pulls(sda);
    gpio_disable_pulls(scl);
}

bool ch_i2c_joy_begin(unsigned sda, unsigned scl) {
    /* The joysticks library order: Wii first, the PCF8574 board, then the
       400 kHz group, the last one found winning; here the first one found
       in that precedence. */
    static const uint8_t order[][2] = {
        {JOY_WII, ADDR_WII},           {JOY_MCP_SEGA, ADDR_MCP_SEGA},
        {JOY_MCP_NES, ADDR_MCP_NES},   {JOY_MCP_16, ADDR_MCP_16},
        {JOY_PCF_SEGA, ADDR_PCF_SEGA}, {JOY_PCF_NES, ADDR_PCF_NES},
        {JOY_PCF_16, ADDR_PCF_16},     {JOY_PCF_8, ADDR_PCF_8},
    };
    if (type != JOY_NONE) return true;
    if ((sda & 1) || scl != sda + 1) return false; /* not an I2C pin pair */
    bus = i2c_get_instance((sda >> 1) & 1);
    i2c_init(bus, 100 * 1000);
    gpio_set_function(sda, GPIO_FUNC_I2C);
    gpio_set_function(scl, GPIO_FUNC_I2C);
    gpio_pull_up(sda);
    gpio_pull_up(scl);
    for (unsigned i = 0; i < sizeof(order) / sizeof(order[0]); ++i) {
        if (!present(order[i][1])) continue;
        type = order[i][0];
        if (configure()) break;
        type = JOY_NONE;
    }
    if (type == JOY_NONE) {
        release_pins(sda, scl);
        return false;
    }
    ch_i2c_joy_reclock();
    last_poll = time_us_32() - POLL_US;
    return true;
}

void ch_i2c_joy_reclock(void) {
    if (type != JOY_NONE) i2c_set_baudrate(bus, type == JOY_WII || type == JOY_PCF_8 ? 100 * 1000 : 400 * 1000);
}

/* Two (S)NES pads on bits 0 (pad 1) and 1 (pad 2) of the expander's first
   port; LATCH bit 2, CLK bit 3. */
static void serial_pads(bool mcp) {
    /* PCF: both ports, the inputs kept high; MCP: GPIOA outputs only. */
    const uint8_t latch = mcp ? 0x0c : 0xff, high = mcp ? 0x08 : 0xfb, low = mcp ? 0x00 : 0xf3;
    uint16_t p1 = 0, p2 = 0;
    uint8_t d = 0xff;
    #define OUT(v) (mcp ? mcp_set(MCP_GPIOA, (v), (v)) : wr((const uint8_t[2]){(v), (v)}, 2) == 2)
    if (!OUT(latch)) { state1 = state2 = 0; return; }
    for (unsigned k = 0; k < 13; ++k) {
        OUT(high);
        if (!(mcp ? mcp_get(&d, 1) : rd(&d, 1) == 1)) d = 0xff;
        OUT(low);
        if (!(d & 0x01)) p1 |= 1u << (12 - k);
        if (!(d & 0x02)) p2 |= 1u << (12 - k);
    }
    OUT(high);
    #undef OUT
    state1 = ch_i2cjoy_from_serial(p1);
    state2 = ch_i2cjoy_from_serial(p2);
}

static void sega_pads(bool mcp) {
    uint8_t raw[16];
    for (unsigned i = 0; i < 16; ++i) raw[i] = 0xff;
    for (unsigned i = 0; i < 4; ++i) {
        if (mcp) {
            mcp_set(MCP_GPIOA, 0xc0, 0xc0);
            mcp_get(&raw[4 * i], 2);
            mcp_set(MCP_GPIOA, 0x80, 0x80);
            mcp_get(&raw[4 * i + 2], 2);
        } else {
            static const uint8_t high[2] = {0x7f, 0x7f}, low[2] = {0x3f, 0x3f};
            wr(high, 2);
            rd(&raw[4 * i], 2);
            wr(low, 2);
            rd(&raw[4 * i + 2], 2);
        }
    }
    if (mcp) mcp_set(MCP_GPIOA, 0xc0, 0xc0);
    else wr((const uint8_t[2]){0x7f, 0x7f}, 2);
    state1 = ch_i2cjoy_sega(raw, 0);
    state2 = ch_i2cjoy_sega(raw, 1);
}

static void buttons(unsigned n, bool mcp) {
    uint8_t d[2] = {0xff, 0xff};
    const bool ok = mcp ? mcp_get(d, 2) : rd(d, n) == (int)n;
	//state1 = ok ? ch_i2cjoy_from_word((uint16_t)~(d[0] << 8 | d[1])) : 0;
    state1 = ok ? ch_i2cjoy_from_i16((uint16_t)~(d[0] << 8 | d[1])) : 0;
    state2 = 0;
}

static void wii(void) {
    static const uint8_t data_reg = 0x00;
    uint8_t r[9];
    /* The report asked for at the previous poll */
    const bool ok = rd(r, wii_len) == wii_len && !(r[0] == 0xff && r[1] == 0xff && r[2] == 0xff);
    state1 = ok ? ch_i2cjoy_wii(wii_fmt, r, wii_cx, wii_cy) : 0;
    state2 = 0;
    wr(&data_reg, 1);
}

void ch_i2c_joy_read(uint32_t *pad1, uint32_t *pad2) {
    const uint32_t now = time_us_32();
    if (type != JOY_NONE && now - last_poll >= POLL_US) {
        last_poll = now;
        switch (type) {
        case JOY_WII:      wii(); break;
        case JOY_PCF_8:    buttons(1, false); break;
        case JOY_PCF_16:   buttons(2, false); break;
        case JOY_MCP_16:   buttons(2, true); break;
        case JOY_PCF_NES:  serial_pads(false); break;
        case JOY_MCP_NES:  serial_pads(true); break;
        case JOY_PCF_SEGA: sega_pads(false); break;
        case JOY_MCP_SEGA: sega_pads(true); break;
        default: break;
        }
    }
    *pad1 = state1;
    *pad2 = state2;
}
