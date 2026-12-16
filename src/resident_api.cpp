#include "resident_api.h"
#include "resident_services.h"

static uint32_t held_key(void) {
    return ch_services::input;
}

extern "C" const ch_service_api_v1 ch_resident_service_api
    __attribute__((used, aligned(4))) = {
        CH_SERVICE_MAGIC, CH_SERVICE_VERSION, sizeof(ch_service_api_v1),
        CH_RUNTIME_LOCAL_CRT_ONLY,
        ch_services_input_init,
        ch_services_keyboard_poll,
        ch_services_gamepad_poll,
        ch_services_gamepad_use_core1,
        ch_services_sd_mount,
        ch_services_sd_unmount,
        ch_services_flash_capacity_locked,
        held_key
    };
