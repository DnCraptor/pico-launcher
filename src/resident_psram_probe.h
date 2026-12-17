#ifndef CH_RESIDENT_PSRAM_PROBE_H
#define CH_RESIDENT_PSRAM_PROBE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Standalone Resident only, core0 before starting any peripheral/DMA/core1.
 * QMI read-ID probe; no memory allocation, mapped accesses or PSRAM writes.
 * RP2040 has no QMI CS1; reports false. */
bool ch_resident_psram_probe(void);

#ifdef __cplusplus
}
#endif
#endif
