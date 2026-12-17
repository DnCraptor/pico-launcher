#include "../drivers/ps2kbd/keyboard_reports.h"
#include <cassert>

struct report {
    uint8_t modifier, reserved, keycode[6];
};

int main() {
    report sources[3] = {
        {1, 0, {4, 5, 0xe0}},
        {4, 0, {5, 6}},
        {0, 0, {7}}
    };
    auto merged = ch_merge_keyboard_reports(sources);
    assert(merged.modifier == 5 && merged.keycode[0] == 4 &&
           merged.keycode[1] == 5 && merged.keycode[2] == 6 &&
           merged.keycode[3] == 7 && merged.keycode[4] == 0);
    sources[1] = {}; // USB unplug: shared '5' remains held on PS/2
    merged = ch_merge_keyboard_reports(sources);
    assert(merged.modifier == 1 && merged.keycode[1] == 5 &&
           merged.keycode[2] == 7 && merged.keycode[3] == 0);
    report rollover{0, 0, {1, 1, 1, 1, 1, 1}};
    assert(!ch_keyboard_report_valid(rollover));
    assert(ch_keyboard_report_valid(sources[0]));
    sources[0] = {0, 0, {4, 5, 6, 7, 8, 9}};
    sources[1] = {4, 0, {10, 11}};
    merged = ch_merge_keyboard_reports(sources);
    assert(merged.keycode[5] == 9 && merged.modifier == 4);
}
