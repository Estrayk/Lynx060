/* window.h - the Lynx screen in a window of the Workbench */
#ifndef WINDOW_H
#define WINDOW_H
#include "../src/lynx.h"

/* Opens a window for w x h Lynx pixels, `scale' times as big, smaller if the
 * screen has no room. overlay: let the graphics card scale it, if it can. */
struct Window *ww_open(int w, int h, int scale, int overlay, ULONG idcmp, const char *title);
void ww_close(void);
/* A frame. Returns 0: no drawing now, 1: go on, 2: go on, and draw it all. */
int  ww_begin(void);
/* The colours of the lines that follow: green << 8 | blue << 4 | red */
void ww_colours(const u16 *c);
/* `longs' groups of 8 pixels of line y, from group `first' on. src: two
 * pixels in each byte, points to the first one to draw. */
void ww_line(int y, const u8 *src, int first, int longs);
void ww_end(void);
void ww_refresh(void);          /* after IDCMP_REFRESHWINDOW */
const char *ww_info(void);
#endif
