#include "../src/launcher_owner.h"
#include <cassert>
#include <cstdio>

static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i));
}

static void check(bool rp2040, uint8_t *low, uint8_t *archive,
                  const ch_resident_abi_v2 &abi, const ch_runtime_layout_v1 &runtime) {
    const uint32_t vector = rp2040 ? 256u : 0u;
    const ch_launcher_owner_t owner = {CH_HANDOFF_OWNER_READY, ch_owner_word(archive + vector + 4)};
    assert(ch_owner_matches(owner, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    auto menu = owner;
    menu.command = CH_HANDOFF_OWNER_MENU_READY;
    assert(ch_owner_matches(menu, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    assert(!ch_owner_matches({0, owner.app_reset}, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    assert(!ch_owner_matches(owner, rp2040, 0x10010000u, low, archive, &abi, &runtime));
    assert(!ch_owner_matches({owner.command, owner.app_reset + 2}, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    assert(!ch_owner_matches(owner, !rp2040, 0x10000000u, low, archive, &abi, &runtime));
    low[0x800] ^= 1;
    assert(!ch_owner_matches(owner, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    low[0x800] ^= 1;
    archive[4092] ^= 1;
    assert(!ch_owner_matches(owner, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    archive[4092] ^= 1;
    low[CH_LAUNCHER_ABI_OFFSET + 16] ^= 4;
    archive[CH_LAUNCHER_ABI_OFFSET + 16] ^= 4;
    assert(!ch_owner_matches(owner, rp2040, 0x10000000u, low, archive, &abi, &runtime));
    low[CH_LAUNCHER_ABI_OFFSET + 16] ^= 4;
    archive[CH_LAUNCHER_ABI_OFFSET + 16] ^= 4;
    uint8_t direct[4096];
    memcpy(direct, archive, sizeof(direct));
    assert(!ch_owner_matches(owner, rp2040, 0x10000000u, direct, archive, &abi, &runtime));
}

static void synthetic(bool rp2040) {
    unsigned char low[4096]{}, archive[4096]{};
    ch_launcher_abi_v1 app{CH_LAUNCHER_MAGIC0, CH_LAUNCHER_MAGIC1, 1, sizeof(app), 5, 0, 0, 0};
    memcpy(archive + CH_LAUNCHER_ABI_OFFSET, &app, sizeof(app));
    put32(archive + 4092, 0x3836d91au);
    uint32_t vector = rp2040 ? 256u : 0u;
    uint32_t scratch = rp2040 ? 0x20040000u : 0x20080000u;
    put32(archive + vector, scratch + 8192);
    put32(archive + vector + 4, 0x10001001u);
    memcpy(low, archive, sizeof(low));
    ch_resident_abi_v2 abi{CH_RESIDENT_MAGIC0, CH_RESIDENT_MAGIC1, 2, sizeof(abi), 0x10fc0100, 0x10fd0000};
    if (rp2040) low[0] = 1; else put32(low + 4, 0x10fc0201);
    ch_runtime_layout_v1 runtime{
        CH_RUNTIME_MAGIC, 1, sizeof(runtime), CH_RUNTIME_LOCAL_CRT_ONLY,
        CH_RESIDENT_ABI_ADDRESS, 0x10fe0000, CH_RUNTIME_ADDRESS + sizeof(runtime), 48,
        0x20000000, 0x20004000, 0x20004000, scratch - (rp2040 ? 8u : 0u),
        0x20000100, 0x20001000, 0x10fd0000, 0x20001000, 0x20004000,
        scratch, scratch + 256, 0x10fd1000, scratch + 2048, scratch + 4096,
        scratch + 4096, scratch + 4096, scratch + 4096, scratch + 6144, scratch + 8192
    };
    check(rp2040, low, archive, abi, runtime);
}

int main(int argc, char **argv) {
    synthetic(false);
    synthetic(true);
    // Optional real linked image fixture: low sector, archive, ABI, runtime.
    if (argc == 3) {
        uint8_t low[4096], archive[4096];
        ch_resident_abi_v2 abi;
        ch_runtime_layout_v1 runtime;
        FILE *f = fopen(argv[2], "rb");
        assert(f && fread(low, 1, sizeof(low), f) == sizeof(low));
        assert(fread(archive, 1, sizeof(archive), f) == sizeof(archive));
        assert(fread(&abi, sizeof(abi), 1, f) == 1);
        assert(fread(&runtime, sizeof(runtime), 1, f) == 1);
        fclose(f);
        check(!strcmp(argv[1], "rp2040"), low, archive, abi, runtime);
    }
    puts("launcher_owner_test: OK");
}
