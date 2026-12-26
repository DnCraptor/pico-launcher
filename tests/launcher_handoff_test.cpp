#include <cassert>
#include <cstring>
#include <initializer_list>
#include "../src/launcher_handoff.h"
#include "../src/launcher_abi.h"

int main() {
    ch_resident_abi_v2 resident = {CH_RESIDENT_MAGIC0, CH_RESIDENT_MAGIC1,
        CH_RESIDENT_VERSION, sizeof(ch_resident_abi_v2), 0x10fc0018, 0x10fc1000};
    assert(ch_resident_abi_matches(&resident, 0x10fc0019));
    assert(!ch_resident_abi_matches(&resident, 0x10fc0018));
    assert(!ch_resident_abi_matches(&resident, 0x10000101));
    assert(!ch_resident_abi_matches(&resident, 0x10fc1001));
    resident.version = 1;
    assert(!ch_resident_abi_matches(&resident, 0x10fc0019));
    resident.version = CH_RESIDENT_VERSION;
    resident.text_end = 0x11000004;
    assert(!ch_resident_abi_matches(&resident, 0x10fc0019));
    const char path[] = "/classic/GB.Uf2";
    const auto len = strlen(path);
    assert(ch_handoff_valid_path(path, len));
    assert(ch_handoff_valid_path("\\a.uf2", 6));
    assert(!ch_handoff_valid_path("a.uf2", 5));
    assert(!ch_handoff_valid_path("/a.rom", 6));
    assert(!ch_handoff_valid_path("/a\0.uf2", 7));
    assert(!ch_handoff_valid_path("/a:b.uf2", 8));
    assert(!ch_handoff_valid_path(nullptr, 5));
    char maximum[256];
    memset(maximum, 'x', 255);
    maximum[0] = '/';
    memcpy(maximum + 251, ".uf2", 4);
    maximum[255] = 0;
    assert(ch_handoff_valid_path(maximum, 255));
    assert(!ch_handoff_valid_path(maximum, 256));
    const auto hash = ch_handoff_path_hash(path, len);
    assert(ch_handoff_path_hash("hello", 5) == 0x4f9f2cabu);
    assert(hash != ch_handoff_path_hash(path, len - 1));
    assert(ch_handoff_decode(CH_HANDOFF_MAGIC, CH_HANDOFF_FLASH, hash,
                            ch_handoff_check(CH_HANDOFF_FLASH, hash)) == CH_HANDOFF_FLASH);
    for (uint32_t cmd : {CH_HANDOFF_INSTALL, CH_HANDOFF_INSTALL_OVER}) {
        assert(ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, hash, ch_handoff_check(cmd, hash)) == cmd);
        assert(!ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, hash, ch_handoff_check(cmd, hash ^ 1)));
    }
    for (uint32_t cmd : {CH_HANDOFF_ENTER_MENU, CH_HANDOFF_MENU_READY}) {
        assert(ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, 0, ch_handoff_check(cmd, 0)) == cmd);
        assert(!ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, 1, ch_handoff_check(cmd, 1)));
    }
    for (uint32_t cmd : {CH_HANDOFF_OWNER_READY, CH_HANDOFF_OWNER_MENU_READY}) {
        assert(ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, 0x10001001u,
                                 ch_handoff_check(cmd, 0x10001001u)) == cmd);
        assert(!ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, 0x10001000u,
                                  ch_handoff_check(cmd, 0x10001000u)));
        assert(!ch_handoff_decode(CH_HANDOFF_MAGIC, cmd, 0x10fc0201u,
                                  ch_handoff_check(cmd, 0x10fc0201u)));
    }
    assert(!ch_handoff_decode(0, CH_HANDOFF_FLASH, hash, ch_handoff_check(CH_HANDOFF_FLASH, hash)));
    assert(!ch_handoff_decode(CH_HANDOFF_MAGIC, CH_HANDOFF_FLASH, hash ^ 1, ch_handoff_check(CH_HANDOFF_FLASH, hash)));
    assert(!ch_handoff_decode(CH_HANDOFF_MAGIC, 99, 0, ch_handoff_check(99, 0)));
}
