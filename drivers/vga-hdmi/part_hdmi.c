/* The HDMI driver of a VGA-HDMI image. The file name ends in "hdmi.c": the
 * RP2040 linker script keeps the constants of such objects in RAM. */
#undef VGA
#define CH_PART_PREFIX hdmi_
#include "part.h"
#include "../hdmi/hdmi.c"
