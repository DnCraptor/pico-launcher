#ifndef CH_UI_VIDEO_SURFACE_H
#define CH_UI_VIDEO_SURFACE_H

/* Transitional adapter for the existing launcher UI sources only. Do not
 * include this in hardware drivers or before declaring their buffers. */
#ifndef CH_LAUNCHER_COMMON
#include "graphics.h"
#endif
#include "ui_video.h"
#undef TEXTMODE_COLS
#undef TEXTMODE_ROWS
#define TEXTMODE_COLS (ui_video_cols())
#define TEXTMODE_ROWS (ui_video_rows())
#define draw_text ui_video_draw_text

#endif
