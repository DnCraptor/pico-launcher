#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void flash_range_erase(uint32_t off, size_t size);
void flash_range_program(uint32_t off, const uint8_t *data, size_t size);
#ifdef __cplusplus
}
#endif
