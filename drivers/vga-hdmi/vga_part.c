/* The VGA driver of a VGA-HDMI image */
#undef HDMI
#define CH_PART_PREFIX vga_
#include "part.h"
#include "../vga-nextgen/vga.c"
