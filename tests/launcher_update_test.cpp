// g++ -std=c++17 -Wall -Wextra -Werror tests/launcher_update_test.cpp -o /tmp/lut && /tmp/lut [launcher.uf2 ...]
// Without arguments: synthetic images. Each argument: the .uf2 of a launcher.
#include "../src/launcher_update.h"
#include <cassert>
#include <cstdio>
#include <vector>

static void put(uint8_t *p, uint32_t w) { memcpy(p, &w, 4); }

struct image_t {
    std::vector<uint8_t> low, high;
    ch_update_image_t u;
    image_t() : low(4096, 0xff), high(CH_UPDATE_HIGH_MAX, 0xff),
        u{low.data(), high.data(), CH_UPDATE_HIGH_MAX, 0, 0} {}
};

static const uint32_t size = 0x3000;

static std::vector<uint8_t> make_low(bool p1) {
    std::vector<uint8_t> low(4096, 0);
    if (p1) {
        put(&low[0x80], 0x10fc0100u);
        put(&low[0x84], 0x10fc0201u);
        put(&low[252], ch_bundle_boot2_crc(low.data()));
    } else {
        put(&low[0], 0x20082000u);
        put(&low[4], 0x10fc1001u);
        put(&low[0x114], 0xffffded3u);
    }
    return low;
}

static std::vector<uint8_t> make_high(bool p1, const char *board) {
    std::vector<uint8_t> h(size, 0x55);
    const uint32_t x = p1 ? 0x20040000u : 0x20080000u;
    const uint32_t words[] = {
        CH_RESIDENT_MAGIC0, CH_RESIDENT_MAGIC1, 2, 24, 0x10fc00e8u, 0x10fc2000u,
        CH_RUNTIME_MAGIC, 1, 108, 1, 0x10fc0000u, 0x10fc0000u + size - 20u, 0x10fc0084u, 48,
        0x20000000u, 0x20003000u, 0x20002000u, p1 ? 0x2003fff8u : 0x20080000u,
        0x20000000u, 0x20001000u, 0x10fc1000u, 0x20001000u, 0x20002000u,
        x, x, 0, x + 2048, x + 4096, x + 4096, x + 4096, 0, x + 6144, x + 8192};
    memcpy(h.data(), words, sizeof words);
    if (board) strcpy((char *)&h[0x2100], board);
    return h;
}

static bool add(image_t &i, const std::vector<uint8_t> &low, const std::vector<uint8_t> &high) {
    const std::vector<uint8_t> zero(256, 0);
    for (uint32_t n = 0; n < low.size(); n += 256)
        if (!ch_update_add(&i.u, 0x10000000u + n, &low[n])) return false;
    for (uint32_t n = 0; n < 4096; n += 256)
        if (!ch_update_add(&i.u, 0x10fbf000u + n, zero.data())) return false;
    for (uint32_t n = 0; n < high.size(); n += 256)
        if (!ch_update_add(&i.u, 0x10fc0000u + n, &high[n])) return false;
    return true;
}

static void synthetic(bool p1) {
    const char *const mark = CH_UPDATE_BOARD_MARK "m1p1";
    const auto low = make_low(p1), high = make_high(p1, mark);
    image_t i;
    assert(add(i, low, high) && i.u.high_size == size);
    assert(ch_update_valid(&i.u, p1) && !ch_update_valid(&i.u, !p1));
    assert(ch_update_board(&i.u, mark) == 1);
    assert(ch_update_board(&i.u, CH_UPDATE_BOARD_MARK "m1p") == -1);
    assert(ch_update_board(&i.u, CH_UPDATE_BOARD_MARK "m2p1") == -1);
    { image_t v4; assert(add(v4, low, make_high(p1, nullptr)) && !ch_update_board(&v4.u, mark)); }

    // Pages of an ordinary firmware, of an old launcher; a gap; too long
    uint8_t page[256] = {0};
    assert(!ch_update_add(&i.u, 0x10001000u, page) && !ch_update_add(&i.u, 0x101f0000u, page));
    assert(!ch_update_add(&i.u, 0x20000000u, page) && !ch_update_add(&i.u, 0x11000000u, page));
    assert(!ch_update_add(&i.u, 0x10fc0000u + size + 256, page));
    { image_t s; s.u.high_capacity = size - 256; assert(!add(s, low, high)); }

    // Cut short, damaged, an operating system with the descriptor of a launcher
    { image_t b; auto h = high; h.resize(size - 256); assert(add(b, low, h) && !ch_update_valid(&b.u, p1)); }
    { image_t b; auto h = high; h[0] ^= 1; assert(add(b, low, h) && !ch_update_valid(&b.u, p1)); }
    { image_t b; auto l = low; l[p1 ? 9 : 7] ^= 1; assert(add(b, l, high) && !ch_update_valid(&b.u, p1)); }
    { image_t b; auto h = high; put(&h[0xc0], CH_HIGH_MOS_OWNER_MAGIC);
      assert(add(b, low, h) && !ch_update_valid(&b.u, p1)); }

    // The first sector: an application stays, with the start of the new launcher
    std::vector<uint8_t> app(4096), flash, archive, own(4096);
    for (size_t n = 0; n < app.size(); ++n) app[n] = (uint8_t)(n * 7 + 3);
    if (p1) { memset(app.data(), 0, 256); put(&app[0x80], 0x10000100u); put(&app[252], ch_bundle_boot2_crc(app.data())); }
    archive = flash = app;
    put(&archive[4092], CH_UPDATE_ARCHIVE_APP);
    if (p1) memset(flash.data(), 0x11, 256); else put(&flash[4], 0x10fc0555u);
    assert(ch_update_first_sector(&i.u, flash.data(), archive.data(), p1, own.data()));
    assert(own == app);
    const uint32_t from = p1 ? 0 : 4, to = p1 ? 256 : 8;
    for (uint32_t n = 0; n < 4096; ++n) assert(i.low[n] == (n >= from && n < to ? low[n] : app[n]));
    // an archive that is not of this application: not used to start it
    { image_t b; add(b, low, high); auto a = archive; a[900] ^= 1;
      assert(!ch_update_first_sector(&b.u, flash.data(), a.data(), p1, own.data()));
      assert(b.low[900] == app[900] && b.low[from] == low[from]); }
    // no application: the launcher's own first sector
    { image_t b; add(b, low, high); std::vector<uint8_t> none(4096, 0);
      assert(!ch_update_first_sector(&b.u, flash.data(), none.data(), p1, own.data()) && b.low == low); }
}

int main(int argc, char **argv) {
    synthetic(true);
    synthetic(false);
    for (int n = 1; n < argc; ++n) {
        FILE *f = fopen(argv[n], "rb");
        assert(f);
        uint32_t b[128];
        image_t i;
        bool ok = true, p1 = false;
        while (ok && fread(b, 1, 512, f) == 512) {
            if (b[7] == 0xe48bff57u) continue; // the RP2350 absolute block
            p1 = b[7] == 0xe48bff56u;
            ok = ch_update_add(&i.u, b[3], (const uint8_t *)&b[8]);
        }
        fclose(f);
        const int board = ch_update_board(&i.u, CH_UPDATE_BOARD_MARK "m1p1");
        printf("%s: %s, board %s\n", argv[n], ok && ch_update_valid(&i.u, p1) ? "launcher" : "not a launcher",
               board > 0 ? "m1p1" : board ? "another" : "not given");
    }
    puts("launcher_update: passed");
}
