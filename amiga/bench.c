/* bench.c - speed of the emulator without a screen: bench boot.img game.lnx [frames] [from] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#define NO_TYPES
#include "../src/lynx.h"
struct Device *TimerBase;
static struct timerequest treq;
static ULONG efreq;
static ULONG tick(void) { struct EClockVal e; efreq = ReadEClock(&e); return e.ev_lo; }
ULONG t_suzy, t_aud, t_io, n_tick; static int inner = 1;
int bench_suzy(void) { ULONG a; if (!inner) return suzy_paint(); n_tick++; a = tick(); int r = suzy_paint(); t_suzy += tick() - a; return r; }
void bench_aud(ULONG a) { if (inner) t_aud += tick() - a; }
ULONG bench_tick(void) { if (!inner) return 0; n_tick++; return tick(); }
static UBYTE *load(const char *n, ULONG *z) { BPTR f = Open((STRPTR)n, MODE_OLDFILE); UBYTE *p; LONG s; if (!f) return 0; Seek(f, 0, OFFSET_END); s = Seek(f, 0, OFFSET_BEGINNING); p = malloc(s); Read(f, p, s); Close(f); *z = s; return p; }
static void script(int f) { static unsigned rnd = 1; static u8 dir; int k = f % 40; static const u8 d[] = { JOY_RIGHT, JOY_LEFT, JOY_DOWN, JOY_UP };
 rnd = rnd * 1103515245 + 12345; if (k == 0) L.joy |= f / 40 % 5 == 4 ? JOY_OPT1 : JOY_A; if (k == 8) L.joy &= ~(JOY_A | JOY_OPT1);
 if (f % 70 == 0) { L.joy &= ~dir; dir = d[(rnd >> 16) & 3]; L.joy |= dir; } }
static char dir_[300]; static const u8 *file(const char *n, u32 *z) { char b[420]; ULONG k; const u8 *p; sprintf(b, "%s%s", dir_, n); p = load(b, &k); *z = k; return p; }
int main(int c, char **v)
{
	ULONG a, b, i, n = c > 3 ? atoi(v[3]) : 1800, from = c > 4 ? atoi(v[4]) : 1200, t0 = 0, t, worst = 0, us; UBYTE *r, *g; u32 T0 = 0;
	if (c > 5) inner = 0;
	OpenDevice((STRPTR)"timer.device", UNIT_ECLOCK, (struct IORequest *)&treq, 0); TimerBase = treq.tr_node.io_Device;
	r = load(v[1], &a); g = load(v[2], &b);
	strcpy(dir_, v[2]); if (strrchr(dir_, '/')) strrchr(dir_, '/')[1] = 0; lynx_file = file;
	if (!r || !g || !lynx_init(r, g, b, 22050, 2048)) { puts("no carga"); return 10; }
	for (i = 0; i < n; i++) {
		ULONG x; if (i == from) { t_suzy = t_aud = 0; t0 = tick(); T0 = L.T; L.stat_io = L.stat_slices = 0; }
		script(i); L.aud_pos = 0; x = tick(); lynx_frame(); x = tick() - x; if (i >= from && x > worst) worst = x;
	}
	t = tick() - t0; { ULONG q = tick(), k; for (k = 0; k < 1000; k++) tick(); q = tick() - q; printf("tick %lu ns, %lu por f\n", q * 1000 / (efreq / 1000), n_tick / n); } n -= from; us = efreq / 1000;
#define MS100(x) (ULONG)((x) * 100 / us / n)
	{ ULONG lynxms = (L.T - T0) / 16000, realms = t / us;
	printf("%-26.26s ms/f x100: total %4lu suzy %4lu audio %4lu peor %5lu | %lu%% de velocidad real, io/f %lu\n", strrchr(v[2], '/') + 1, MS100(t), MS100(t_suzy), MS100(t_aud), worst * 100 / us, lynxms * 100 / realms, (ULONG)L.stat_io / n); }
	CloseDevice((struct IORequest *)&treq); return 0;
}
