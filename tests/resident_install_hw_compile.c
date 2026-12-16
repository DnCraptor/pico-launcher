/* Compile-only: no real XIP access on a host. SDK-shaped declarations test
 * the C and C++ integration surface; this is NOT a Pico SDK target build. */
#include "resident_install_hw.h"
ch_install_result_t installer_compile_probe(ch_install_owner_t owner, uint32_t reset) {
    return ch_resident_stage_embedded(owner, reset, CH_BUNDLE_M2P2, CH_BUNDLE_HDMI, CH_BUNDLE_HID);
}
