#include "../src/resident_api.h"
#include "../src/resident_services.h"
#include <cassert>
#include <cstdio>

namespace ch_services { volatile uint32_t input; }
static unsigned calls;
void ch_services_input_init() { calls |= 1; }
void ch_services_keyboard_poll() { calls |= 2; }
void ch_services_gamepad_poll() { calls |= 4; }
void ch_services_gamepad_use_core1() { calls |= 8; }
bool ch_services_sd_mount() { calls |= 16; return true; }
bool ch_services_sd_unmount() { calls |= 32; return true; }
uint32_t ch_services_flash_capacity_locked() { calls |= 64; return 4u << 20; }

int main() {
    const auto &a = ch_resident_service_api;
    assert(a.magic == CH_SERVICE_MAGIC && a.version == CH_SERVICE_VERSION);
    assert(a.size == sizeof(a) && a.flags == CH_RUNTIME_LOCAL_CRT_ONLY);
    a.input_init(); a.keyboard_poll(); a.gamepad_poll(); a.gamepad_use_core1();
    assert(a.sd_mount()); assert(a.sd_unmount());
    assert(a.flash_capacity_locked() == (4u << 20));
    ch_services::input = 0x50;
    assert(a.held_key() == 0x50 && calls == 127);
    puts("resident_api_test: OK");
}
