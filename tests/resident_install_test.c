#include "resident_install.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define HIGH_N  (4096u * 2u + 117u)
#define APP_OFF 0x20000u
#define APP_RST (CH_INSTALL_XIP_BASE + 0x1001u)
#define BOOT_N  12u
#define BOOT_OFF ((CH_BUNDLE_HEADER_SIZE + HIGH_N + 3u) & ~3u)
#define BUNDLE_N ((BOOT_OFF + BOOT_N + 4095u) & ~4095u)
#define SPAN ((HIGH_N + 4095u) & ~4095u)

static void word(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(n >> (i * 8));
}
static void make_bundle(uint8_t *p, uint32_t kib) {
    memset(p, 0xff, BUNDLE_N);
    uint8_t *high = p + 64, *boot = p + BOOT_OFF;
    for (uint32_t i = 0; i < HIGH_N; ++i) high[i] = (uint8_t)(i * 37u + 1u);
    const uint32_t h[] = {CH_RESIDENT_MAGIC0, CH_RESIDENT_MAGIC1, 2, 24,
        CH_RESIDENT_ABI_ADDRESS + 228, CH_RESIDENT_ABI_ADDRESS + HIGH_N,
        0x54524843u, 1, 108, 1, CH_RESIDENT_ABI_ADDRESS, CH_RESIDENT_ABI_ADDRESS + HIGH_N};
    for (unsigned i = 0; i < sizeof(h)/sizeof(h[0]); ++i) word(high + i * 4, h[i]);
    word(boot, 0x20082000u); word(boot+4, CH_RESIDENT_ABI_ADDRESS + 229u);
    word(boot+8, 0x12345678u);
    const uint32_t v[] = {CH_BUNDLE_MAGIC, 1, 64, BUNDLE_N, CH_RESIDENT_ABI_ADDRESS,
        HIGH_N, ch_bundle_crc32(high, HIGH_N), BOOT_OFF, BOOT_N,
        ch_bundle_crc32(boot, BOOT_N), CH_BUNDLE_M2P2, CH_BUNDLE_HDMI, CH_BUNDLE_HID, kib, 0};
    for (unsigned i = 0; i < sizeof(v)/sizeof(v[0]); ++i) word(p+i*4, v[i]);
    word(p+60, ch_bundle_crc32(p,60));
}

typedef struct mock {
    uint8_t *flash;
    uint32_t size, reads, writes, erases, fail_at;
    bool bad_alias, corrupt_program;
    uint8_t mismapped[4096];
} mock;

static const uint8_t *rd(void *ctx, uint32_t off, size_t n) {
    mock *m = ctx; ++m->reads;
    assert(off <= CH_INSTALL_XIP_SIZE && n <= CH_INSTALL_XIP_SIZE - off);
    if (m->bad_alias && off >= CH_INSTALL_HIGH_OFFSET) { assert(n <= sizeof(m->mismapped)); return m->mismapped; }
    off %= m->size;
    assert(n <= m->size - off);
    return m->flash + off;
}
static bool wr_ok(mock *m, uint32_t off, uint32_t n) {
    assert(off >= m->size - CH_BUNDLE_HIGH_MAX && off + n <= m->size);
    return ++m->writes != m->fail_at;
}
static bool er(void *ctx, uint32_t off) {
    mock *m = ctx;
    assert(!(off & 4095));
    ++m->erases;
    if (!wr_ok(m, off, 4096)) { memset(m->flash+off,0xff,2039); return false; }
    memset(m->flash+off,0xff,4096);
    return true;
}
static bool pg(void *ctx, uint32_t off, const uint8_t *page) {
    mock *m = ctx;
    assert(!(off & 255) && !((uintptr_t)page & 3u));
    assert((uintptr_t)page < (uintptr_t)m->flash || (uintptr_t)page >= (uintptr_t)m->flash + m->size);
    if (!wr_ok(m, off, 256)) {
        for (unsigned i=0;i<127;++i) m->flash[off+i] &= page[i];
        return false;
    }
    for (unsigned i=0;i<256;++i) { assert((m->flash[off+i] & page[i]) == page[i]); m->flash[off+i] &= page[i]; }
    if (m->corrupt_program) m->flash[off] ^= 1;
    return true;
}

static void prepare(mock *m, uint32_t size) {
    m->size=size;
    m->reads=m->writes=m->erases=m->fail_at=0;
    m->bad_alias=m->corrupt_program=false;
    memset(m->flash, 0xa5, size);
    memset(m->mismapped, 0x77, sizeof(m->mismapped));
    word(m->flash, 0x20082000u); word(m->flash+4, APP_RST);
    make_bundle(m->flash+APP_OFF,size/1024);
}
static void protected_same(const mock *m, uint32_t crc) {
    assert(ch_bundle_crc32(m->flash,m->size-CH_BUNDLE_HIGH_MAX)==crc);
}
static void check_capacity(uint32_t size) {
    mock m = {0}; m.flash=malloc(size); assert(m.flash);
    prepare(&m,size);
    ch_install_io_t io={&m,rd,er,pg};
    ch_install_request_t r={CH_INSTALL_DIRECT,size,CH_INSTALL_XIP_BASE+APP_OFF,
        CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N,CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N+256,
        APP_RST,CH_BUNDLE_M2P2,CH_BUNDLE_HDMI,CH_BUNDLE_HID};
    uint32_t lowcrc=ch_bundle_crc32(m.flash,size-CH_BUNDLE_HIGH_MAX);
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED);
    assert(!ch_install_can_reclaim(CH_INSTALL_STAGED));
    assert(m.erases==3 && m.writes>m.erases);
    assert(!memcmp(m.flash+size-CH_BUNDLE_HIGH_MAX,m.flash+APP_OFF+64,HIGH_N));
    for (uint32_t i=HIGH_N;i<SPAN;++i) assert(m.flash[size-CH_BUNDLE_HIGH_MAX+i]==0xff);
    assert(m.flash[size-CH_BUNDLE_HIGH_MAX+SPAN]==0xa5);
    protected_same(&m,lowcrc);
    uint32_t writes=m.writes;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED && m.writes==writes);

    // Active resident's low bundle may already contain cartridge data.
    memcpy(m.flash+size-CH_INSTALL_RESERVED,m.flash,4096);
    word(m.flash+size-CH_INSTALL_RESERVED+4092,CH_INSTALL_ARCHIVE_MAGIC);
    word(m.flash+4,CH_RESIDENT_ABI_ADDRESS+229u);
    memset(m.flash+APP_OFF,0,BUNDLE_N);
    r.owner=CH_INSTALL_RESIDENT;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_ACTIVE && m.writes==writes);
    assert(ch_install_can_reclaim(CH_INSTALL_ACTIVE));
    r.owner=CH_INSTALL_DIRECT; // a false direct classification cannot overwrite active hook
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && m.writes==writes);
    r.owner=CH_INSTALL_RESIDENT;
    word(m.flash+size-CH_INSTALL_RESERVED+4,APP_RST+2);
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && m.writes==writes);
    r.owner=CH_INSTALL_MOS;
    const uint32_t reads=m.reads;
    assert(ch_install_stage(&r,NULL)==CH_INSTALL_EXTERNAL);
    r.owner=CH_INSTALL_KICKSTARTER;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_EXTERNAL && m.reads==reads && m.writes==writes);
    assert(ch_install_can_reclaim(CH_INSTALL_EXTERNAL));
    r.owner=CH_INSTALL_UNKNOWN;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_DENIED && m.reads==reads);
    assert(!ch_install_can_reclaim(CH_INSTALL_DENIED));
    free(m.flash);
}

int main(void) {
    for(uint32_t size=1u<<20;size<=16u<<20;size*=2) check_capacity(size);
    mock m={0}; m.flash=malloc(2u<<20); assert(m.flash);
    prepare(&m,2u<<20);
    ch_install_io_t io={&m,rd,er,pg};
    ch_install_request_t r={CH_INSTALL_DIRECT,m.size,CH_INSTALL_XIP_BASE+APP_OFF,
        CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N,CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N+256,
        APP_RST,CH_BUNDLE_M2P2,CH_BUNDLE_HDMI,CH_BUNDLE_HID};
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED);
    unsigned writes=m.writes;
    // Fail at each erase/program callback, then retry. Boot, ZERO and bundle stay intact.
    for(unsigned fail=1;fail<=writes;++fail) {
        prepare(&m,2u<<20); m.fail_at=fail;
        uint32_t lowcrc=ch_bundle_crc32(m.flash,m.size-CH_BUNDLE_HIGH_MAX);
        assert(ch_install_stage(&r,&io)==CH_INSTALL_IO_ERROR);
        protected_same(&m,lowcrc);
        assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED);
        protected_same(&m,lowcrc);
    }
    prepare(&m,2u<<20); m.bad_alias=true;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && !m.writes);
    m.bad_alias=false; m.corrupt_program=true;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_IO_ERROR);
    assert(!ch_install_can_reclaim(CH_INSTALL_IO_ERROR));
    prepare(&m,2u<<20);
    r.flash_bytes=1u<<20;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && !m.writes);
    r.flash_bytes=m.size; r.profile=CH_BUNDLE_Z0P2;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && !m.writes);
    r.profile=CH_BUNDLE_M2P2; r.image_end=CH_INSTALL_XIP_BASE+m.size-CH_INSTALL_RESERVED+1;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && !m.writes);
    r.image_end=r.bundle_end+256; m.flash[APP_OFF+64]^=1;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_INVALID && !m.writes);
    free(m.flash);
    printf("resident install: five capacities; %u interruption points; owner, CRC, geometry and alias checks passed\n",writes);
}
