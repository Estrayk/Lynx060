/* gamedrive.c - the SD card of the Lynx GameDrive cartridge, for programs
 * that come with a data file next to their .lnx
 *
 * The program writes a command and its arguments to RCART1, one byte at a
 * time, and reads the answer from RCART0. AUDIN, bit 4 of IODAT, is high while
 * a byte of the answer is ready. A file, or a part of it, can also be copied
 * to the memory of the cartridge, 256 blocks of 2K, that is then read as any
 * other cartridge. Files are only read; they are in memory all the time. */
#include <stdlib.h>
#include <string.h>
#include "lynx.h"

enum { OPENDIR, READDIR, OPENFILE, GETSIZE, SEEK, READ, WRITE, CLOSE, PROGRAM, CLEAR, SLEEP };
enum { R_OK, R_DISK, R_NOTREADY, R_NOFILE, R_NOTOPEN, R_NOTENABLED };
enum { G_COMMAND, G_ARGS, G_NAME, G_SKIP };
#define BYTE_TICKS 120          /* between two bytes of a file */
#define PROG_TICKS 34           /* for each byte copied to the cartridge */
#define BLOCKS 256

const u8 *(*lynx_file)(const char *name, u32 *size);

static u8 *flash;

/* n bytes of the file and then the result, ready after some ticks */
static void answer(u32 n, int result, u32 t)
{
	struct gamedrive *g = &L.gd;
	g->state = G_COMMAND; g->left = n; g->tail[0] = result; g->ntail = 1; g->tailp = 0;
	g->ready = t; g->out = 1;
}

static u32 arg16(int i) { return L.gd.arg[i] | L.gd.arg[i + 1] << 8; }

static void program(u32 t)
{
	struct gamedrive *g = &L.gd;
	u32 start = arg16(0), unit = (g->arg[2] & 15) * 256, n = arg16(3), i;
	if (!g->file) { answer(0, R_NOTOPEN, t); return; }
	if (!unit || unit > 2048 || start >= BLOCKS || n > BLOCKS - start || !flash) { answer(0, R_DISK, t); return; }
	for (i = 0; i < n; i++) {
		u8 *d = flash + (start + i) * 2048; u32 k = g->pos < g->size ? g->size - g->pos : 0;
		if (k > unit) k = unit;
		memcpy(d, g->file + g->pos, k); memset(d + k, 0, 2048 - k);
		g->pos += unit;
	}
	L.cart = flash; L.mask0 = BLOCKS * 2048 - 1; L.shift0 = 11;
	answer(0, R_OK, t + n * unit * PROG_TICKS);
}

static void run(u32 t)
{
	struct gamedrive *g = &L.gd; u32 a, b;
	switch (g->cmd) {
	case OPENFILE: {
		char *n = (char *)g->arg;
		while (*n == '/') n++;
		g->pos = 0; g->size = 0;
		/* only what is in the drawer of the program */
		g->file = lynx_file && *n && !strchr(n, ':') && !strstr(n, "//") ? lynx_file(n, &g->size) : 0;
		answer(0, g->file ? R_OK : R_NOFILE, t);
		break; }
	case GETSIZE:
		answer(0, 0, t);
		for (a = 0; a < 4; a++) g->tail[a] = g->size >> (8 * a);
		g->ntail = 4;
		break;
	case SEEK:
		if (!g->file) { answer(0, R_NOTOPEN, t); break; }
		g->pos = arg16(0) | arg16(2) << 16;
		answer(0, R_OK, t);
		break;
	case READ: answer(arg16(0), g->file ? R_OK : R_NOTOPEN, t + BYTE_TICKS); break;
	case WRITE:
		g->skip = arg16(0); g->state = G_SKIP;
		if (!g->skip) answer(0, R_NOTENABLED, t);
		break;
	case CLOSE: answer(0, g->file ? R_OK : R_NOTOPEN, t); g->file = 0; g->size = g->pos = 0; break;
	case PROGRAM: program(t); break;
	case CLEAR:
		a = arg16(0); b = arg16(2) & 0x7fff;
		if (!flash || a >= BLOCKS || b > BLOCKS - a) { answer(0, R_DISK, t); break; }
		memset(flash + a * 2048, 0, b * 2048);
		answer(0, R_OK, t);
		break;
	default: answer(0, R_NOTENABLED, t);
	}
}

/* a byte written to RCART1 */
void gd_write(int v, u32 t)
{
	static const s8 args[] = { -1, 0, -1, 0, 4, 2, 2, 0, 5, 4, 0 };
	struct gamedrive *g = &L.gd;
	if (g->out) return;             /* first it wants to be read */
	switch (g->state) {
	case G_COMMAND:
		g->cmd = v; g->n = 0; g->need = v < (int)sizeof args ? args[v] : 0;
		if (!g->need) run(t); else g->state = g->need < 0 ? G_NAME : G_ARGS;
		break;
	case G_NAME:
		if (g->n < (int)sizeof g->arg - 1) g->arg[g->n++] = v;
		if (!v) { g->arg[g->n] = 0; run(t); }
		break;
	case G_ARGS:
		g->arg[g->n++] = v;
		if (g->n == g->need) run(t);
		break;
	case G_SKIP:
		if (!--g->skip) answer(0, R_NOTENABLED, t);
		break;
	}
}

/* the next byte of the answer; only if gd_ready() */
int gd_read(u32 t)
{
	struct gamedrive *g = &L.gd; int v;
	if (g->left) {
		v = g->pos < g->size ? g->file[g->pos++] : 0;
		if (--g->left) t += BYTE_TICKS;
		g->ready = t;
		return v;
	}
	v = g->tail[g->tailp++];
	if (g->tailp == g->ntail) g->out = 0;
	g->ready = t;
	return v;
}

int gd_init(void) { L.gd.on = 1; return (flash = calloc(BLOCKS, 2048)) != 0; }
void gd_reset(void) { memset(&L.gd, 0, sizeof L.gd); L.gd.on = 1; }
void gd_exit(void) { free(flash); flash = 0; }
