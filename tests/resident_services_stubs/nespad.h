#pragma once
#include <stdint.h>
#define NES_GPIO_CLK 20
#define NES_GPIO_DATA 26
#define NES_GPIO_LAT 21
bool nespad_begin(uint32_t,uint8_t,uint8_t,uint8_t);
void nespad_read();
void nespad_reclock(uint32_t);
extern uint32_t nespad_state, nespad_state2;
