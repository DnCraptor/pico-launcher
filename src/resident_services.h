#ifndef CH_RESIDENT_SERVICES_H
#define CH_RESIDENT_SERVICES_H

#include <stdbool.h>
#include <stdint.h>

/* Internal service boundary. The caller must have initialized this image's
 * CRT and SDK state. Not an independently linked application ABI yet. */
#ifdef __cplusplus
namespace ch_services { extern volatile uint32_t input; }
extern "C" {
#endif

/* Core0, once, before launching the input polling loop. */
void ch_services_input_init(void);
void ch_services_keyboard_poll(void); /* assigned core; no-op in PS/2 IRQ build */
void ch_services_gamepad_poll(void); /* only the assigned core polls */
void ch_services_gamepad_use_core1(void); /* before launching core1 */
/* HID build: select core1 for both keyboard and gamepad BEFORE input_init.
 * PS/2 PIO is prepared on core0, USB host is started on its polling core. */
void ch_services_input_use_core1(void);
/* Core0 after clk_sys changes, with the polling core paused (if started)
 * and no SD transfers in flight. */
void ch_services_reclock(void);

/* One FatFS volume owner, serialized on core0. All files must be closed
 * before unmount; no FatFS operations while the card is exposed via MSC. */
bool ch_services_sd_mount(void);
bool ch_services_sd_unmount(void);

/* Caller must exclude other-core XIP accesses and disable IRQs. */
uint32_t ch_services_flash_capacity_locked(void);

#ifdef __cplusplus
}
#endif
#endif
