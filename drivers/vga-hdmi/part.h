/* The public names of one driver, prefixed: see vga-hdmi.c */
#define CH_PART_JOIN2(a, b) a##b
#define CH_PART_JOIN(a, b) CH_PART_JOIN2(a, b)
#define CH_PART(name) CH_PART_JOIN(CH_PART_PREFIX, name)
#define text_buffer CH_PART(text_buffer)
#define graphics_init CH_PART(graphics_init)
#define graphics_set_mode CH_PART(graphics_set_mode)
#define graphics_set_buffer CH_PART(graphics_set_buffer)
#define graphics_set_offset CH_PART(graphics_set_offset)
#define graphics_set_palette CH_PART(graphics_set_palette)
#define graphics_set_textbuffer CH_PART(graphics_set_textbuffer)
#define graphics_set_bgcolor CH_PART(graphics_set_bgcolor)
#define graphics_set_flashmode CH_PART(graphics_set_flashmode)
#define clrScr CH_PART(clrScr)
