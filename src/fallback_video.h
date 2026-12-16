#ifndef CH_FALLBACK_VIDEO_H
#define CH_FALLBACK_VIDEO_H
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Standalone only, core0, before core1/PIO/DMA ownership is assigned.
 * Successful start is permanent until reset (drivers have no stop ABI).
 * False means allocation failed before hardware was touched. */
bool ch_fallback_video_start(void);
#ifdef __cplusplus
}
#endif
#endif
