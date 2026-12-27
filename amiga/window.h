/* window.h - the Lynx screen in a window of the Workbench */
#ifndef WINDOW_H
#define WINDOW_H
#include "../src/lynx.h"

/* Opens a window for w x h Lynx pixels, `scale' times as big, smaller if the
 * screen has no room. WW_OVERLAY: let the graphics card scale it, if it can.
 * WW_CONSOLE: twice as big, in the picture of a Lynx, if there is room for it. turn:
 * 1 or 2 for a console held upright. */
enum { WW_PLAIN, WW_OVERLAY, WW_CONSOLE };
struct Window *ww_open(int w, int h, int scale, int how, int turn, ULONG idcmp, const char *title);
/* after IDCMP_MOUSEBUTTONS; returns 1: the console was switched off */
int  ww_button(int code, int x, int y, ULONG secs, ULONG mics);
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
