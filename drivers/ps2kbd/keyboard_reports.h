#ifndef CH_KEYBOARD_REPORTS_H
#define CH_KEYBOARD_REPORTS_H
#include <stddef.h>
#include <stdint.h>

// Valid boot reports contain at most six keys. An error/rollover frame
// does not say which keys were released; keep the last known source state.
template<class Report>
static bool ch_keyboard_report_valid(const Report &report) {
    for (uint8_t key : report.keycode)
        if (key >= 1 && key <= 3) return false;
    return true;
}

// All sources use the boot keyboard layout. PS/2 may also carry modifier
// usages in its key array; the modifier byte is authoritative.
template<class Report, size_t N>
static Report ch_merge_keyboard_reports(const Report (&sources)[N]) {
    Report next{};
    unsigned used = 0;
    for (const auto &source : sources) {
        next.modifier |= source.modifier;
        for (uint8_t key : source.keycode) {
            if (key <= 3u || key >= 0xe0u) continue;
            bool duplicate = false;
            for (unsigned i = 0; i < used; ++i) duplicate |= next.keycode[i] == key;
            if (!duplicate && used < sizeof(next.keycode)) next.keycode[used++] = key;
        }
    }
    return next;
}
#endif
