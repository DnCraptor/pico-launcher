#include "../src/resident_runtime.h"
#include <cassert>
#include <cstdio>

int main() {
    ch_runtime_layout_v1 p = {
        CH_RUNTIME_MAGIC, CH_RUNTIME_VERSION, sizeof(p), CH_RUNTIME_LOCAL_CRT_ONLY,
        CH_RESIDENT_ABI_ADDRESS, 0x10FE0000u,
        CH_RUNTIME_ADDRESS + sizeof(p), 48,
        0x20000000u, 0x20004000u, 0x20004000u, 0x20080000u,
        0x20000100u, 0x20001000u, 0x10FD0000u,
        0x20001000u, 0x20004000u,
        0x20080000u, 0x20080100u, 0x10FD1000u,
        0x20080800u, 0x20081000u,
        0x20081000u, 0x20081000u, 0x20081000u,
        0x20081800u, 0x20082000u
    };
    assert(ch_runtime_layout_valid(&p));
    assert(!ch_runtime_layout_valid(nullptr));
    auto q = p; q.flags = 0; assert(!ch_runtime_layout_valid(&q));
    q = p; q.size -= 4; assert(!ch_runtime_layout_valid(&q));
    q = p; q.api_address++; assert(!ch_runtime_layout_valid(&q));
    q = p; q.api_size = UINT32_MAX; assert(!ch_runtime_layout_valid(&q));
    q = p; q.flash_end = 0x11000001u; assert(!ch_runtime_layout_valid(&q));
    q = p; q.ram_static_end = p.heap_limit + 4; assert(!ch_runtime_layout_valid(&q));
    q = p; q.data_load = p.flash_end - 1; assert(!ch_runtime_layout_valid(&q));
    q = p; q.bss_start = p.data_end - 1; assert(!ch_runtime_layout_valid(&q));
    q = p; q.scratch_x_end = p.stack1_bottom + 4; assert(!ch_runtime_layout_valid(&q));
    q = p; q.scratch_y_end += 4; assert(!ch_runtime_layout_valid(&q));
    q = p; q.stack0_top = 0x20083000u; assert(!ch_runtime_layout_valid(&q));
    puts("resident_runtime_test: OK");
}
