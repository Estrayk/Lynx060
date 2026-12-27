/* console.h - the picture of a Lynx around the game */
#ifndef CONSOLE_H
#define CONSOLE_H
#include "../src/lynx.h"

struct console {
	int w, h;               /* as it is seen, turned or not */
	int x, y;               /* where the game goes, 320 x 204 or 204 x 320 */
	int ox0, oy0, ox1, oy1; /* the button OFF */
	int turn;               /* 0, 1: held upright, clockwise, 2: the other way */
	int fw, fh; const u8 *pal, *pix; /* in the file: red, green, blue, alpha */
};
/* data: the file, in memory. 0: it is not one of these */
int  con_open(struct console *c, const u8 *data, u32 size, int turn);
/* Draws it over what there is in `mem', a bitmap with `n' bytes per pixel. enc: the
 * colours of the file in its format; decode: the other way round, for the edges */
void con_draw(const struct console *c, u8 *mem, int pitch, int n, const u8 enc[256][4], int (*encode)(int r, int g, int b, u8 *d), void (*decode)(const u8 *s, int *rgb));
int  con_solid(const struct console *c, int x, int y);  /* is there console here? */
#endif
