/* console.c - draws the console over a background: console file turn bytes out.ppm */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../amiga/console.h"
static int n; static u8 m[1100 * 1100 * 4], f[600000];
static int enc_(int r, int g, int b, u8 *d) { int v; if (n == 4) { d[0] = b; d[1] = g; d[2] = r; d[3] = 0; return 4; } if (n == 3) { d[0] = b; d[1] = g; d[2] = r; return 3; } v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; d[0] = v; d[1] = v >> 8; return 2; }
static void dec_(const u8 *s, int *o) { if (n > 2) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; } else { int v = s[1] << 8 | s[0]; o[0] = (v >> 11) * 255 / 31; o[1] = (v >> 5 & 63) * 255 / 63; o[2] = (v & 31) * 255 / 31; } }
int main(int c, char **v)
{
	struct console k; u8 e[256][4]; FILE *i = fopen(v[1], "rb"); u32 z = fread(f, 1, sizeof f, i); int x, y, pitch;
	n = atoi(v[3]); if (!con_open(&k, f, z, atoi(v[2]))) return puts("bad file"), 1;
	pitch = k.w * n + 6;
	for (y = 0; y < k.h; y++) for (x = 0; x < k.w; x++) enc_(120 + (x >> 4 & 1) * 60, 150, 190 - (y >> 4 & 1) * 60, m + y * pitch + x * n);
	for (x = 0; x < 256; x++) enc_(k.pal[4 * x], k.pal[4 * x + 1], k.pal[4 * x + 2], e[x]);
	con_draw(&k, m, pitch, n, (const u8 (*)[4])e, enc_, dec_);
	for (y = k.oy0; y < k.oy1; y++) for (x = k.ox0; x < k.ox1; x++) if (x == k.ox0 || y == k.oy0) enc_(255, 0, 0, m + y * pitch + x * n);
	for (y = 0; y < (k.turn ? 320 : 204); y++) for (x = 0; x < (k.turn ? 204 : 320); x++) enc_(x, y / 2, 255, m + (k.y + y) * pitch + (k.x + x) * n);
	i = fopen(v[4], "wb"); fprintf(i, "P6 %d %d 255\n", k.w, k.h);
	for (y = 0; y < k.h; y++) for (x = 0; x < k.w; x++) { int o[3], j; dec_(m + y * pitch + x * n, o); for (j = 0; j < 3; j++) fputc(o[j], i); }
	return 0;
}
