/* console.c - the picture of a Lynx around the game. Made by mkconsole.py */
#include <string.h>
#include "console.h"

static int word(const u8 *p) { return p[0] << 8 | p[1]; }

int con_open(struct console *c, const u8 *d, u32 size, int turn)
{
	int x, y, x0, y0, x1, y1;
	if (size < 1044 || memcmp(d, "LXC1", 4)) return 0;
	c->fw = word(d + 4); c->fh = word(d + 6); x = word(d + 8); y = word(d + 10);
	x0 = word(d + 12); y0 = word(d + 14); x1 = word(d + 16); y1 = word(d + 18);
	if (!c->fw || !c->fh || c->fw > 2048 || c->fh > 2048 || size < 1044 + (u32)c->fw * c->fh || x + 320 > c->fw || y + 204 > c->fh) return 0;
	c->pal = d + 20; c->pix = d + 1044; c->turn = turn;
	c->w = turn ? c->fh : c->fw; c->h = turn ? c->fw : c->fh;
	switch (turn) {
	case 0: c->x = x; c->y = y; c->ox0 = x0; c->oy0 = y0; c->ox1 = x1; c->oy1 = y1; break;
	case 1: c->x = c->fh - y - 204; c->y = x; c->ox0 = c->fh - y1; c->ox1 = c->fh - y0; c->oy0 = x0; c->oy1 = x1; break;
	default: c->x = y; c->y = c->fw - x - 320; c->ox0 = y0; c->ox1 = y1; c->oy0 = c->fw - x1; c->oy1 = c->fw - x0;
	}
	return 1;
}

/* the first pixel of a line, and how far it is from one to the next */
static const u8 *start(const struct console *c, int y, int *step)
{
	if (c->turn == 1) { *step = -c->fw; return c->pix + (c->fh - 1) * c->fw + y; }
	if (c->turn) { *step = c->fw; return c->pix + c->fw - 1 - y; }
	*step = 1; return c->pix + y * c->fw;
}

int con_solid(const struct console *c, int x, int y)
{
	int step; const u8 *p;
	if (x < 0 || y < 0 || x >= c->w || y >= c->h) return 0;
	p = start(c, y, &step);
	return c->pal[4 * p[x * step] + 3] > 127;
}

void con_draw(const struct console *c, u8 *mem, int pitch, int n, const u8 enc[256][4], int (*encode)(int r, int g, int b, u8 *d), void (*decode)(const u8 *s, int *rgb))
{
	static u32 line[2048]; int y, x, x0, k, step, i;
	for (y = 0; y < c->h; y++, mem += pitch) {
		const u8 *p = start(c, y, &step);
		for (x = 0; x < c->w; ) {
			u8 *b = (u8 *)line, *d; const u32 *s = line;
			if (!c->pal[4 * *p + 3]) { x++; p += step; continue; }
			/* what is seen goes to memory first, then to the card in longs */
			for (x0 = x; x < c->w && c->pal[4 * *p + 3]; x++, p += step, b += n) {
				const u8 *q = c->pal + 4 * *p, *e = enc[*p]; int a = q[3];
				if (a == 255 || !decode) { if (a < 128) e = mem + x * n; for (i = 0; i < n; i++) b[i] = e[i]; }
				else {          /* the edge is mixed with what is behind */
					int o[3];
					decode(mem + x * n, o);
					for (i = 0; i < 3; i++) o[i] = (q[i] * a + o[i] * (255 - a) + 127) / 255;
					encode(o[0], o[1], o[2], b);
				}
			}
			d = mem + x0 * n; k = b - (u8 *)line;
			for (; k >= 4; k -= 4, d += 4) *(u32 *)d = *s++;
			for (i = 0; i < k; i++) d[i] = ((const u8 *)s)[i];
		}
	}
}
