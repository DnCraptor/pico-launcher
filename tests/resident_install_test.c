#include "resident_activate.h"
#include "launcher_owner.h"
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

typedef struct mock mock;
static void activation_prepare(mock *m, bool version);
struct mock {
    uint8_t *flash;
    uint32_t size, reads, writes, erases, fail_at;
    bool bad_alias, corrupt_program, bad_zero_alias;
    uint32_t replaces, replace_fail, corrupt_replace;
    uint32_t real_bundle_off, real_reset;
    uint8_t mismapped[4096];
};

static const uint8_t *rd(void *ctx, uint32_t off, size_t n) {
    mock *m = ctx; ++m->reads;
    assert(off <= CH_INSTALL_XIP_SIZE && n <= CH_INSTALL_XIP_SIZE - off);
    if (m->bad_alias && off >= CH_INSTALL_HIGH_OFFSET) { assert(n <= sizeof(m->mismapped)); return m->mismapped; }
    if (m->bad_zero_alias && off == CH_INSTALL_ZERO_OFFSET) {
        assert(n <= sizeof(m->mismapped)); return m->mismapped;
    }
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
    m->bad_alias=m->corrupt_program=m->bad_zero_alias=false;
    m->replaces=m->replace_fail=m->corrupt_replace=0;
    memset(m->flash, 0xa5, size);
    memset(m->flash + size - CH_INSTALL_RESERVED, 0xff, CH_INSTALL_RESERVED); // empty top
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
        APP_RST,CH_BUNDLE_M2P2,CH_BUNDLE_HDMI,CH_BUNDLE_HID,false};
    uint32_t lowcrc=ch_bundle_crc32(m.flash,size-CH_BUNDLE_HIGH_MAX);
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED);
    assert(!ch_install_can_reclaim(CH_INSTALL_STAGED));
    assert(m.erases==3 && m.writes>m.erases);
    assert(!memcmp(m.flash+size-CH_BUNDLE_HIGH_MAX,m.flash+APP_OFF+64,HIGH_N));
    for (uint32_t i=HIGH_N;i<SPAN;++i) assert(m.flash[size-CH_BUNDLE_HIGH_MAX+i]==0xff);
    assert(ch_high_identify(rd,&m)==CH_HIGH_LAUNCHER);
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

static void mos_table(mock *m) {
    for (uint32_t i=0;i<CH_HIGH_MOS_ENTRIES;++i)
        word(m->flash+m->size-4096+i*4, (i&1 ? 0x10fc4001u : 0x20001001u)+i*32u);
}
static bool replace_sector(void *ctx,uint32_t off,const uint8_t *sector);

/* What is in the top flash decides whether the copy may be made at all. */
static void check_occupied(uint32_t size) {
    mock m={0}; m.flash=malloc(size); assert(m.flash);
    const ch_install_io_t io={&m,rd,er,pg};
    ch_install_request_t r={CH_INSTALL_DIRECT,size,CH_INSTALL_XIP_BASE+APP_OFF,
        CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N,CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N+256,
        APP_RST,CH_BUNDLE_M2P2,CH_BUNDLE_HDMI,CH_BUNDLE_HID,false};
    uint32_t scratch[1024];
    uint8_t *high;
    prepare(&m,size); high=m.flash+size-CH_BUNDLE_HIGH_MAX;
    assert(ch_high_identify(rd,&m)==CH_HIGH_EMPTY);
    assert(ch_high_identify(NULL,NULL)==CH_HIGH_UNKNOWN);

    // Murmulator OS: refused, also with the user's consent for unknown data
    memset(high,0x5a,CH_BUNDLE_HIGH_MAX); mos_table(&m);
    assert(ch_high_identify(rd,&m)==CH_HIGH_MOS);
    uint32_t crc=ch_bundle_crc32(m.flash,size);
    for (unsigned over=0;over<2;++over) {
        r.overwrite_unknown=over;
        assert(ch_install_stage(&r,&io)==CH_INSTALL_OCCUPIED);
        assert(!m.writes && !m.replaces && ch_bundle_crc32(m.flash,size)==crc);
    }
    assert(!ch_install_can_reclaim(CH_INSTALL_OCCUPIED));
    r.overwrite_unknown=false;

    // The table alone (an OS in the last 128 KiB) is enough
    prepare(&m,size); mos_table(&m);
    assert(ch_high_identify(rd,&m)==CH_HIGH_MOS && ch_install_stage(&r,&io)==CH_INSTALL_OCCUPIED);

    // The OS as a boot owner: the descriptor of a Resident with its signature
    prepare(&m,size); mos_table(&m);
    word(high,CH_RESIDENT_MAGIC0); word(high+4,CH_RESIDENT_MAGIC1); word(high+8,2); word(high+12,24);
    word(high+16,CH_RESIDENT_ABI_ADDRESS+0x200); word(high+20,CH_RESIDENT_ABI_ADDRESS+0x1000);
    assert(ch_high_identify(rd,&m)==CH_HIGH_LAUNCHER);
    word(high+CH_HIGH_MOS_OWNER_OFFSET,CH_HIGH_MOS_OWNER_MAGIC);
    assert(ch_high_identify(rd,&m)==CH_HIGH_MOS && ch_install_stage(&r,&io)==CH_INSTALL_OCCUPIED);
    assert(!m.writes);

    // One foreign byte anywhere: only with consent; beyond the image it stays
    const uint32_t at[]={0,SPAN+5,CH_BUNDLE_HIGH_MAX-1};
    for (unsigned i=0;i<3;++i) {
        prepare(&m,size); high[at[i]]=0;
        assert(ch_high_identify(rd,&m)==CH_HIGH_UNKNOWN);
        assert(ch_install_stage(&r,&io)==CH_INSTALL_OCCUPIED && !m.writes);
        r.overwrite_unknown=true;
        assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED);
        r.overwrite_unknown=false;
        assert(ch_high_identify(rd,&m)==CH_HIGH_LAUNCHER);
        if (at[i]>=SPAN) assert(high[at[i]]==0);
    }

    // ZERO_BLOCK: data without a marker is not ours, a marked leftover is free
    prepare(&m,size); memset(m.flash+size-CH_INSTALL_RESERVED,0,4096);
    assert(ch_high_identify(rd,&m)==CH_HIGH_UNKNOWN);
    word(m.flash+size-CH_INSTALL_RESERVED+4092,0x3836d91bu);
    assert(ch_high_identify(rd,&m)==CH_HIGH_EMPTY);

    // Our older launcher is updated in place, also over a former OS
    prepare(&m,size);
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED);
    high[HIGH_N-1]^=0x10;
    const uint32_t erases=m.erases;
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED && m.erases==erases+1);
    mos_table(&m);
    assert(ch_high_identify(rd,&m)==CH_HIGH_LAUNCHER);
    assert(ch_install_stage(&r,&io)==CH_INSTALL_STAGED && m.erases==erases+1);

    // The full activation obeys the same rule: neither archive nor low sector
    activation_prepare(&m,false); mos_table(&m);
    crc=ch_bundle_crc32(m.flash,size);
    assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_OCCUPIED);
    assert(!m.writes && !m.replaces && ch_bundle_crc32(m.flash,size)==crc);
    free(m.flash);
}

static bool replace_sector(void *ctx, uint32_t off, const uint8_t *sector) {
    mock *m = ctx;
    assert(off == 0 || off == m->size-CH_INSTALL_RESERVED);
    assert(!(off & 4095u) && !((uintptr_t)sector & 3u));
    assert((uintptr_t)sector < (uintptr_t)m->flash ||
           (uintptr_t)sector >= (uintptr_t)m->flash + m->size);
    // The high resident was completely staged before any archive/low write.
    const uint8_t *bundle=m->flash+(m->real_bundle_off ? m->real_bundle_off : APP_OFF);
    assert(!memcmp(m->flash+m->size-CH_BUNDLE_HIGH_MAX, bundle+64, ch_bundle_le32(bundle+20)));
    if (off == 0) {
        assert(ch_bundle_le32(m->flash+m->size-CH_INSTALL_RESERVED+4092) == CH_INSTALL_ARCHIVE_MAGIC);
        assert(ch_bundle_le32(m->flash+m->size-CH_INSTALL_RESERVED+4) == (m->real_reset ? m->real_reset : APP_RST));
    }
    ++m->replaces;
    memset(m->flash+off, 0xff, 4096);
    if (m->replace_fail == m->replaces) {
        memcpy(m->flash+off, sector, 127);
        return false;
    }
    memcpy(m->flash+off, sector, 4096);
    if (m->corrupt_replace == m->replaces) m->flash[off+1024] ^= 1u;
    return true;
}

static void activation_prepare(mock *m, bool version) {
    prepare(m, m->size);
    uint8_t *bundle=m->flash+APP_OFF;
    word(bundle+56,CH_BUNDLE_INSTALLABLE);
    word(bundle+60,ch_bundle_crc32(bundle,60));
    const uint32_t at=0x138, end=APP_OFF+BUNDLE_N;
    uint8_t *image=m->flash+at, *tail=m->flash+end;
    word(image,0xffffded3u); word(image+4,0x10210142u);
    unsigned n=8;
    if (version) { word(image+n,0x248u); word(image+n+4,0x00010002u); n+=8; }
    word(image+n,version?0x3ffu:0x1ffu);
    word(image+n+4,end-at); word(image+n+8,0xab123579u);
    word(tail,0xffffded3u); word(tail+4,0x1feu); word(tail+8,0x1ffu);
    word(tail+12,at-end); word(tail+16,0xab123579u);
}

static void check_activation(uint32_t size) {
    mock m={0}; m.flash=malloc(size); assert(m.flash); m.size=size;
    const ch_install_io_t io={&m,rd,er,pg};
    ch_install_request_t r={CH_INSTALL_DIRECT,size,CH_INSTALL_XIP_BASE+APP_OFF,
        CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N,CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N+256,
        APP_RST,CH_BUNDLE_M2P2,CH_BUNDLE_HDMI,CH_BUNDLE_HID,false};
    uint32_t scratch[1024];
    uint8_t original[4096];
    activation_prepare(&m, size == (2u<<20));
    memcpy(original,m.flash,4096);
    const uint32_t rest=ch_bundle_crc32(m.flash+4096,size-CH_INSTALL_RESERVED-4096);
    assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_ACTIVATED);
    assert(m.replaces==2 && !ch_install_can_reclaim(CH_INSTALL_ACTIVATED));
    assert(ch_bundle_le32(m.flash+4)==CH_RESIDENT_ABI_ADDRESS+229u);
    assert(!memcmp(original,m.flash,4) && !memcmp(original+8,m.flash+8,4088));
    assert(ch_bundle_crc32(m.flash+4096,size-CH_INSTALL_RESERVED-4096)==rest);
    const uint8_t *archive=m.flash+size-CH_INSTALL_RESERVED;
    assert(!memcmp(original,archive,4092) && ch_bundle_le32(archive+4092)==CH_INSTALL_ARCHIVE_MAGIC);
    const uint32_t writes=m.writes;
    assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_INVALID);
    assert(m.writes==writes && m.replaces==2); // stale DIRECT cannot re-activate
    r.owner=CH_INSTALL_RESIDENT;
    memset(m.flash+APP_OFF,0,BUNDLE_N);
    assert(ch_install_activate(&r,&io,NULL,NULL)==CH_INSTALL_ACTIVE);
    assert(m.writes==writes && m.replaces==2);
    m.flash[128]^=1;
    assert(ch_install_activate(&r,&io,NULL,NULL)==CH_INSTALL_INVALID);
    r.owner=CH_INSTALL_DIRECT;

    activation_prepare(&m,false); memcpy(original,m.flash,4096); m.fail_at=1;
    assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_IO_ERROR);
    assert(!m.replaces && !memcmp(original,m.flash,4096));

    // Before low commit every failure leaves the old application bootable.
    for (unsigned fail=1;fail<=2;++fail) {
        activation_prepare(&m,false); memcpy(original,m.flash,4096);
        m.replace_fail=fail;
        const ch_install_result_t got=ch_install_activate(&r,&io,replace_sector,scratch);
        assert(got==(fail==1?CH_INSTALL_IO_ERROR:CH_INSTALL_BOOT_ERROR));
        assert(!ch_install_can_reclaim(got));
        if (fail==1) {
            assert(!memcmp(original,m.flash,4096));
            assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_ACTIVATED);
        } else {
            assert(!memcmp(original,m.flash+size-CH_INSTALL_RESERVED,4092));
        }
    }
    for (unsigned fail=1;fail<=2;++fail) {
        activation_prepare(&m,false); m.corrupt_replace=fail;
        assert(ch_install_activate(&r,&io,replace_sector,scratch)==
               (fail==1?CH_INSTALL_IO_ERROR:CH_INSTALL_BOOT_ERROR));
    }
    if (size < CH_INSTALL_XIP_SIZE) { // physical and logical addresses differ
        activation_prepare(&m,false); m.bad_zero_alias=true;
        assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_INVALID && !m.writes && !m.replaces);
        activation_prepare(&m,false); m.bad_alias=true;
        assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_INVALID && !m.writes && !m.replaces);
    }

    // Reject stage-only payloads, dissimilar MSP and nonstandard boot metadata.
    for (unsigned variant=0;variant<7;++variant) {
        activation_prepare(&m,false);
        uint8_t *bundle=m.flash+APP_OFF;
        switch (variant) {
        case 0: word(bundle+56,0); word(bundle+60,ch_bundle_crc32(bundle,60)); break;
        case 1: word(m.flash,0x20081000); break;
        case 2: word(m.flash+0x140,0x00000344); break; // explicit entry
        case 3: word(m.flash+0x140,0x00000203); break; // explicit vector table
        case 4: word(m.flash+APP_OFF+BUNDLE_N+4,0x00000147); break; // hash
        case 5: word(m.flash+0x144,0xfffffffc); break; // wrapped end
        case 6: word(m.flash+0x100,0xffffded3); break; // earlier malformed marker
        }
        assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_INVALID);
        assert(!m.writes && !m.replaces);
    }
    activation_prepare(&m,false);
    r.owner=CH_INSTALL_MOS;
    assert(ch_install_activate(&r,&io,NULL,NULL)==CH_INSTALL_EXTERNAL && !m.reads && !m.writes);
    r.owner=CH_INSTALL_KICKSTARTER;
    assert(ch_install_activate(&r,&io,NULL,NULL)==CH_INSTALL_EXTERNAL && !m.reads && !m.writes);
    r.owner=CH_INSTALL_UNKNOWN;
    assert(ch_install_activate(&r,&io,NULL,NULL)==CH_INSTALL_DENIED && !m.reads && !m.writes);
    free(m.flash);
}

/* Optional real SDK IMAGE_DEF / bundle fixture, using the binary and the
 * two linker addresses. Tests four physical flash capacities and verifies
 * the actual low hook, archive and owner handoff; no hardware needed. */
static void check_real_image(const char *path, uint32_t bundle_start, uint32_t bundle_end) {
    FILE *fp = fopen(path, "rb"); assert(fp);
    assert(fseek(fp, 0, SEEK_END) == 0);
    long length = ftell(fp);
    assert(length > 4096 && length < (2u<<20) - CH_INSTALL_RESERVED);
    rewind(fp);
    uint8_t *image = malloc((size_t)length); assert(image);
    assert(fread(image, 1, (size_t)length, fp) == (size_t)length);
    fclose(fp);
    assert(bundle_start >= CH_INSTALL_XIP_BASE+4096 && bundle_end > bundle_start &&
           bundle_end-CH_INSTALL_XIP_BASE <= (uint32_t)length);
    ch_bundle_view_t view;
    assert(ch_bundle_validate(image+bundle_start-CH_INSTALL_XIP_BASE,
                              bundle_end-bundle_start,&view));
    uint32_t reset = ch_bundle_le32(image+4), scratch[1024];
    for (uint32_t size=2u<<20; size<=16u<<20; size*=2) {
        mock m={0}; m.flash=malloc(size); assert(m.flash); m.size=size;
        memset(m.flash,0xff,size); memcpy(m.flash,image,(size_t)length);
        m.real_bundle_off=bundle_start-CH_INSTALL_XIP_BASE; m.real_reset=reset;
        ch_install_io_t io={&m,rd,er,pg};
        ch_install_request_t r={CH_INSTALL_DIRECT,size,bundle_start,bundle_end,
            CH_INSTALL_XIP_BASE+(uint32_t)length,reset,view.profile,view.video,view.flags,false};
        assert(ch_install_activate(&r,&io,replace_sector,scratch)==CH_INSTALL_ACTIVATED);
        assert(m.replaces==2 && ch_bundle_le32(m.flash+4)==view.reset);
        assert(!memcmp(image,m.flash,4) && !memcmp(image+8,m.flash+8,(size_t)length-8));
        const uint8_t *archive=m.flash+size-CH_INSTALL_RESERVED;
        const uint8_t *high=m.flash+size-CH_BUNDLE_HIGH_MAX;
        assert(!memcmp(image,archive,4092) && ch_bundle_le32(archive+4092)==CH_INSTALL_ARCHIVE_MAGIC);
        assert(!memcmp(high,view.high_data,view.high_size));
        const ch_launcher_owner_t owner={CH_HANDOFF_OWNER_READY,reset};
        assert(ch_owner_matches(owner,false,CH_INSTALL_XIP_BASE,m.flash,archive,
            (const ch_resident_abi_v2 *)high,(const ch_runtime_layout_v1 *)(high+24)));
        r.owner=CH_INSTALL_RESIDENT;
        assert(ch_install_activate(&r,&io,NULL,NULL)==CH_INSTALL_ACTIVE);
        printf("real image: %u KiB flash, activation + owner verified\n",size/1024);
        free(m.flash);
    }
    free(image);
}

int main(int argc, char **argv) {
    if (argc == 4) {
        check_real_image(argv[1], (uint32_t)strtoul(argv[2],NULL,0),
                        (uint32_t)strtoul(argv[3],NULL,0));
        return 0;
    }
    assert(argc == 1);
    for(uint32_t size=1u<<20;size<=16u<<20;size*=2) {
        check_capacity(size);
        check_occupied(size);
        check_activation(size);
    }
    mock m={0}; m.flash=malloc(2u<<20); assert(m.flash);
    prepare(&m,2u<<20);
    ch_install_io_t io={&m,rd,er,pg};
    ch_install_request_t r={CH_INSTALL_DIRECT,m.size,CH_INSTALL_XIP_BASE+APP_OFF,
        CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N,CH_INSTALL_XIP_BASE+APP_OFF+BUNDLE_N+256,
        APP_RST,CH_BUNDLE_M2P2,CH_BUNDLE_HDMI,CH_BUNDLE_HID,false};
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
    printf("resident install: five capacities; %u interruption points; activation/owner, CRC, geometry and alias checks passed\n",writes);
}
