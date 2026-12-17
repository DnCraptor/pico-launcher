#ifndef CH_RESIDENT_KEYBOARD_H
#define CH_RESIDENT_KEYBOARD_H
#include "tusb.h"

#ifdef __cplusplus
extern "C" {
#endif

/* HID Common only. Install before starting input. The observer receives
 * merged keyboard reports on the assigned polling core, including releases
 * on USB disconnect. It does not replace the UI's set-1 event translator.
 * Both pointers are borrowed for this call; do NOT poll another driver. */
typedef void (*ch_keyboard_report_hook_t)(const hid_keyboard_report_t *,
                                         const hid_keyboard_report_t *);
void ch_keyboard_set_report_hook(ch_keyboard_report_hook_t hook);

/* Internal USB driver entry. Slots 0..CFG_TUH_HID-1, null = unplugged. */
void ch_keyboard_usb_report(unsigned slot, const hid_keyboard_report_t *report);

#ifdef __cplusplus
}
#endif
#endif
