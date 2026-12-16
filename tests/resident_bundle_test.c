#include "resident_bundle.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *buf = malloc(CH_BUNDLE_MAX);
    assert(buf);
    size_t n = fread(buf, 1, CH_BUNDLE_MAX, f);
    assert(!ferror(f)); fclose(f);
    ch_bundle_view_t v = {0};
    assert(ch_bundle_validate(buf, n, &v));
    assert(v.profile == CH_BUNDLE_M2P2 && v.video == CH_BUNDLE_HDMI);
    assert(v.flags == CH_BUNDLE_HID && v.flash_kib == 4096u);
    assert(v.initial_msp == 0x20082000u && (v.reset & 1u));
    assert(v.total_size == n && v.high_data == buf + CH_BUNDLE_HEADER_SIZE);
    assert(ch_bundle_crc32((const uint8_t *)"123456789", 9) == 0xcbf43926u);
    ch_bundle_view_t old = v;
    for (size_t i = 0; i < n; i++) {
        if (i >= CH_BUNDLE_HEADER_SIZE + v.high_size && i < (size_t)(v.boot_template - buf)) continue;
        if (i >= (size_t)(v.boot_template - buf) + v.boot_size) continue;
        buf[i] ^= 1;
        assert(!ch_bundle_validate(buf, n, &v));
        assert(v.high_data == old.high_data && v.total_size == old.total_size);
        buf[i] ^= 1;
    }
    assert(!ch_bundle_validate(buf, n-1, &v));
    assert(ch_bundle_validate(buf, n, &v));
    free(buf);
    return 0;
}
