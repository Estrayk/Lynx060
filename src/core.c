/* core.c - Lynx system: memory map, Mikey, cartridge, scheduler.
 *
 * Nothing here runs per CPU cycle or per scan line. The 65C02 runs until the
 * next event that can be noticed; timers are brought up to date only then or
 * when the game looks at them.
 */
#include <string.h>
#include <stdlib.h>
#include "lynx.h"

struct lynx L __attribute__((aligned(8)));
int lynx_read_a(int a); void lynx_write_a(int a, int v); /* io_060.asm: the usual cases, the rest comes here */

/* a 65C02 cycle takes 4.75 ticks on average (5, or 4 in page mode) */
#define CYC2TICK(c) (((c) * 19) >> 2)
#define TICK2CYC(t) ((((u32)(t) * 13797) >> 16) + 1)      /* t up to 300000; no division */
#define FAR_AWAY 0x3fffffff
#define UART_BITS 11

#ifdef BENCH
int bench_suzy(void); unsigned long bench_tick(void); void bench_aud(unsigned long);
#define suzy_paint bench_suzy
#endif

static u8 *membase;
static void schedule(void);

static __inline__ u32 now(void) { return L.slice_t + CYC2TICK(L.slice_c - L.cpu.cycles); }

/* ---- timers ---------------------------------------------------------- */

static const u8 tlink[8] = { 255, 255, 0, 1, 2, 3, 255, 5 };

static __inline__ int trunning(struct timer *t)
{
	return (t->ctla & 8) && ((t->ctla & 0x10) || !t->done);
}

static int framepend;             /* timer 2 ended: a new frame begins */

/* Brings timer i up to time t, and the one that clocks it */
static void timer_sync(int i, u32 t)
{
	struct timer *p = &L.tm[i]; u32 n, b;
	if (!(p->ctla & 8)) return;
	if ((p->ctla & 7) == 7) {
		struct timer *q;
		if (p->link == 255) return;
		q = &L.tm[p->link];
		timer_sync(p->link, t);
		if (!(n = q->carry)) return;
		q->carry = 0;
	} else {
		int s = 4 + (p->ctla & 7);
		if (!(n = (t - p->last) >> s)) return;
		p->last += n << s;
	}
	if (!(p->ctla & 0x10) && p->done) return;
	if (n <= (u32)p->cur) { p->cur -= n; return; }
	n -= p->cur + 1; b = 1;
	if (p->ctla & 0x10) {
		u32 per = p->bk + 1;
		if (n >= per) { u32 q = n / per; b += q; n -= q * per; }
		p->cur = p->bk - n;
	} else p->cur = 0;
	p->done = 8;
	p->carry += b;
	if (i == 2) framepend = 1;
	if ((p->ctla & 0x80) && i != 4) L.irqf |= 1 << i;
}

/* ticks from T until the next borrow of timer i, and its period */
static u32 tnext(int i, u32 t, u32 *period)
{
	struct timer *p = &L.tm[i]; u32 f, per;
	if (!trunning(p)) { *period = FAR_AWAY; return FAR_AWAY; }
	if ((p->ctla & 7) == 7) {
		u32 sp;
		if (p->link == 255) { *period = FAR_AWAY; return FAR_AWAY; }
		f = tnext(p->link, t, &sp);
		if (f >= FAR_AWAY) { *period = FAR_AWAY; return FAR_AWAY; }
		if (sp >= FAR_AWAY >> 8) { *period = FAR_AWAY; return p->cur ? FAR_AWAY : f; }
		f += p->cur * sp;
		per = (p->bk + 1) * sp;
	} else {
		int s = 4 + (p->ctla & 7);
		f = p->last + ((p->cur + 1) << s) - t;
		if ((s32)f < 0) f = 0;
		per = (p->bk + 1) << s;
	}
	*period = (p->ctla & 0x10) ? per : FAR_AWAY;
	return f;
}

/* ---- interrupts and UART --------------------------------------------- */

static u32 uart_byte(void)
{
	u32 per, f = tnext(4, now(), &per); (void)f;
	if (per >= FAR_AWAY >> 8) per = 64;
	return per * 8 * UART_BITS;
}

static void uart_sync(u32 t)
{
	if (L.tx_busy && (s32)(t - L.tx_end) >= 0) {
		L.tx_busy = 0;
		if (L.rx_ready) L.rx_over = 8;
		L.rxd = L.txd; L.rx_ready = 1;  /* the wire loops back */
		if (L.serctl & 2) { L.tx_busy = 1; L.txd = 0; L.tx_end = t + uart_byte(); }
	}
	if (((L.serctl & 0x80) && !L.tx_busy) || ((L.serctl & 0x40) && L.rx_ready)) L.irqf |= 0x10;
}

static void newframe(u32 t);

/* When each timer that matters runs out: those with interrupts, and timer 2,
 * which ends the frame. Only find_event() works all of them out; an event just
 * moves on the ones that were due. */
static u32 due[9];              /* 8: the UART */
static u8 watch[8]; static int nwatch, noframe;

static u32 due_at(int i, u32 t)
{
	u32 per, d = tnext(i, t, &per);
	if (i == 2 && (noframe = d >= FAR_AWAY)) { /* timers 0 and 2 not both running: 60 Hz */
		d = L.frame_t + TICKS_PER_SEC / 60 - t;
		if ((s32)d < 0) d = 0;
	}
	return t + d;
}

static void set_next(u32 t)
{
	s32 best = FAR_AWAY; int k;
	for (k = 0; k < nwatch; k++) { s32 d = due[watch[k]] - t; if (d < best) best = d; }
	if (L.tx_busy) { s32 d = L.tx_end - t; if (d < best) best = d; }
	L.next_ev = t + (best < 0 || framepend ? 0 : best);
}

/* Sets L.next_ev from the state at time t */
static void find_event(u32 t)
{
	int i;
	nwatch = 0;
	for (i = 0; i < 8; i++)
		if (i == 2 || (i != 4 && (L.tm[i].ctla & 0x88) == 0x88)) {
			watch[nwatch++] = i;
			timer_sync(i, t);       /* tnext() needs the counters up to date */
			due[i] = due_at(i, t);
		}
	L.cpu.irq = L.irqf != 0;
	set_next(t);
}

/* From an I/O handler: the schedule changed, the CPU slice may have to end sooner */
static void schedule(void)
{
	u32 t = now(); s32 c;
	find_event(t);
	c = L.next_ev - t; c = c <= 0 ? 0 : c > 5000 ? (s32)TICK2CYC(5000) : (s32)TICK2CYC(c);
	L.slice_c += c - L.cpu.cycles;  /* keeps now() */
	L.cpu.cycles = c;
}

static void stop_slice(void) { L.slice_c -= L.cpu.cycles; L.cpu.cycles = 0; }

/* ---- video ------------------------------------------------------------ */

static void newframe(u32 t)
{
	u32 per;
	L.frame_done = 1; L.frames++;
	L.frame_t = t;
	{ int i; for (i = 0; i < 8; i++) timer_sync(i, t); } /* no counter falls too far behind */
	tnext(0, t, &per); L.line_t = per < FAR_AWAY >> 8 ? per : TICKS_PER_SEC / 60 / 105;
}

static void pal_write(int r, u8 v)
{
	u32 line;
	if (L.pal[r] == v) return;
	L.pal[r] = v;
	line = (now() - L.frame_t) / L.line_t;
	if (line < 3 || line >= 3 + SCRH) { if (line < 3) L.pal0[r] = v; return; }
	if (L.nplog < PALLOG) { struct pallog *p = &L.plog[L.nplog++]; p->line = line - 3; p->reg = r; p->val = v; }
}

/* ---- audio ------------------------------------------------------------- */

/* Each channel is a counter that shifts a register of 12 bits every time it runs out;
 * the bit that enters says if the volume is added or taken away. The time of each
 * shift is exact. A sample is the average of the level while it lasts, so what
 * changes faster than the samples doesn't come back as a false tone.
 *
 * Each channel is brought up to date by itself: programs that play samples write to
 * one of them thousands of times per second. */
static u8 par12[4096];

#define FAST 64                 /* a shift every 64 ticks is 250 kHz */
/* Faster than that, 16 shifts at once: where they lead and how many went up less how
 * many down. A table for each feedback in use */
#define FASTS 4
static struct fast { u16 taps, used; u16 to[4096]; s8 sum[4096]; } *fasts[FASTS];
static u16 fastclock;
static struct fast *fast_table(int taps)
{
	static u16 half[4096]; static s8 hsum[4096]; struct fast *f; int i, k, old = 0;
	for (i = 0; i < FASTS && fasts[i]; i++) if (fasts[i]->taps == taps) { fasts[i]->used = ++fastclock; return fasts[i]; }
	if (i < FASTS && (fasts[i] = malloc(sizeof *f))) old = i;
	else { if (!fasts[0]) return 0; for (k = i = 0; i < FASTS && fasts[i]; i++) if ((u16)(fastclock - fasts[i]->used) >= k) { k = (u16)(fastclock - fasts[i]->used); old = i; } }
	f = fasts[old]; f->taps = taps; f->used = ++fastclock;
	for (i = 0; i < 4096; i++) { int in = par12[i & taps] ^ 1; f->to[i] = ((i << 1) & 0xffe) | in; f->sum[i] = in ? 1 : -1; }
	for (k = 0; k < 4; k++) {       /* 2, 4, 8, 16 */
		memcpy(half, f->to, sizeof half); memcpy(hsum, f->sum, sizeof hsum);
		for (i = 0; i < 4096; i++) { int m = half[i]; f->to[i] = half[m]; f->sum[i] = hsum[i] + hsum[m]; }
	}
	return f;
}

static __inline__ s32 clip8(s32 v) { return v > 127 ? 127 : v < -128 ? -128 : v; }
static __inline__ void shift(struct audch *c)
{
	u32 in = par12[c->lfsr & c->taps] ^ 1; s32 v = in ? c->vol : -c->vol;
	c->lfsr = ((c->lfsr << 1) & 0xffe) | in;
	if (c->ctl & 0x20) v += c->out;
	c->out = clip8(v);
}

/* a level that lasts until e */
static __inline__ s8 *level(struct audch *c, s8 *b, u32 e)
{
	u32 st = L.aud_step, d = e - c->t; s32 out = c->out;
	if (d < st) { c->acc += out * (s32)(e - c->now); c->now = e; return b; }
	c->acc += out * (s32)(c->t + st - c->now);
	if (b) *b++ = (s32)(c->acc * (s32)L.aud_inv + 524288) >> 20;
	c->pos++; c->t += st; d -= st;
	if (d >= 4 * st) {
		int n = d / st; c->t += n * st; d -= n * st; c->pos += n;
		if (b) { u32 w = (u8)out * 0x01010101u; while (((unsigned long)b & 3) && n) { *b++ = out; n--; } for (; n >= 4; n -= 4, b += 4) *(u32 *)b = w; while (n--) *b++ = out; }
	} else while (d >= st) { d -= st; c->t += st; c->pos++; if (b) *b++ = out; }
	c->acc = out * (s32)d; c->now = e;
	return b;
}

/* a channel up to time t */
static void aud_run(struct audch *c, u32 t)
{
	s8 *b = 0;
	if (c->pos < L.aud_max - 1 && c->pos + (int)((t - c->t) / L.aud_step) < L.aud_max) b = L.aud_buf[c - L.ch] + c->pos;
	if (c->run == 3) {              /* the average of each bunch of shifts */
		struct fast *f = 0; int n = (t - c->next) / c->per + 1;
		if ((s32)(t - c->next) < 0) { level(c, b, t); return; }
		if (n >= 32) f = fast_table(c->taps);
		if (f) for (; n >= 16; n -= 16) {
			s32 s = f->sum[c->lfsr] * c->vol, old = c->out; int last;
			c->lfsr = f->to[c->lfsr]; c->next += 16 * c->per;
			if (c->ctl & 0x20) { last = clip8(old + s); c->out = (old + last) >> 1; } else { last = c->lfsr & 1 ? c->vol : clip8(-c->vol); c->out = s >> 4; }
			b = level(c, b, c->next - c->per); c->out = last;
		}
		else if (n > 4096) { c->next += (n - 4096) * c->per; n = 4096; }
		for (; n > 0; n--) { b = level(c, b, c->next); shift(c); c->next += c->per; }
	} else if (c->run) {
		u32 per = c->per;
		while ((s32)(t - c->next) >= 0) {
			b = level(c, b, c->next); shift(c); c->misc |= 8;
			if (c->run == 2) { c->run = 0; c->cnt = 0; break; }
			c->next += per;
		}
	}
	level(c, b, t);
}

/* where the counter is at time t */
static int aud_count(struct audch *c, u32 t)
{
	u32 d;
	if (!c->run) return c->cnt;
	d = c->next - t; if ((s32)d <= 0) return 0;
	d = (d - 1) / c->unit; return d > 255 ? 255 : d;
}

/* From a write that changes the clocks, with everything up to time t. from: the first
 * channel that it changes; those linked to it follow */
static void aud_clock(int from, u32 t)
{
	int i; u32 sp, sn;
	for (i = from; i < 4; i++) {
		struct audch *c = &L.ch[i]; int s = c->ctl & 7, cnt = aud_count(c, t); u32 unit, first;
		if (i > from && s != 7) break;
		c->cnt = cnt; c->run = 0;
		if (!(c->ctl & 8) || (!(c->ctl & 0x50) && (c->misc & 8))) continue;
		if (s < 7) { unit = 16 << s; first = (t | (unit - 1)) + 1; }
		else if (!i) { timer_sync(7, t); sn = tnext(7, t, &sp); if (sp >= FAR_AWAY >> 8) continue; unit = sp; first = t + sn; }
		else { struct audch *q = c - 1; if (q->run != 1 && q->run != 3) continue; unit = q->per; first = q->next; }
		c->unit = unit; c->next = first + cnt * unit;
		if (c->ctl & 0x10) { c->per = (c->bk + 1) * unit; c->run = c->per < FAST ? 3 : 1; }
		else { c->per = unit; c->run = c->ctl & 0x40 ? unit < FAST ? 3 : 1 : 2; }
	}
}

static void aud_sync(u32 t)
{
	int i;
	for (i = 0; i < 4; i++) aud_run(&L.ch[i], t);
	L.aud_pos = L.ch[0].pos;
}
void lynx_audio_sync(void) { aud_sync(L.T); }

/* The low-pass filter that the console has between Mikey and the speaker, a resistor
 * and a capacitor, at about 4 kHz: without it everything sounds too sharp. For the
 * samples of a frame, from the front end */
void lynx_audio_filter(int from, int n)
{
	int i, k;
	for (i = 0; i < 4; i++) {
		s8 *b = L.aud_buf[i] + from; s32 y = L.ch[i].low;
		for (k = n; k > 0; k--) { y += (((*b << 8) - y) * 175) >> 8; *b++ = (y + 128) >> 8 > 127 ? 127 : (y + 128) >> 8; }
		L.ch[i].low = y;
	}
}

static void aud_write(int a, u8 v)
{
	struct audch *c; u32 t = now(); int i;
	if (a >= 0x40) {
		aud_sync(t);
		if (a == 0x50) L.mstereo = v; else if (a == 0x44) L.mpan = v; else if (a < 0x44) L.atten[a & 3] = v;
		return;
	}
	i = (a >> 3) & 3; c = &L.ch[i]; a &= 7;
	if (a >= 4) aud_sync(t); else aud_run(c, t);    /* those clock other channels too */
	switch (a) {
	case 0: c->vol = v; break;
	case 1: c->fb = v; break;
	case 2: c->out = v; return;
	case 3: c->lfsr = (c->lfsr & 0xf00) | v; return;
	case 4: c->bk = v; if (c->run) aud_clock(i, t); return;         /* the count goes on */
	case 5: c->ctl = v; if (v & 0x40) c->misc &= ~8; aud_clock(i, t); break;
	case 6: c->run = 0; c->cnt = v; aud_clock(i, t); return;
	case 7:
		if ((v & 2) && !(c->misc & 2)) { if (aud_count(c, t)) { c->cnt = aud_count(c, t) - 1; c->run = 0; } else { shift(c); c->cnt = c->ctl & 0x10 ? c->bk : 0; c->run = 0; } }
		c->misc = v & 8; c->lfsr = (c->lfsr & 0xff) | ((v & 0xf0) << 4);
		if (!c->run) aud_clock(i, t);
		return;
	}
	c->taps = (c->fb & 0x3f) | ((c->fb & 0xc0) << 4) | (c->ctl & 0x80);
}

static u8 aud_read(int a)
{
	struct audch *c; u32 t = now();
	if (a >= 0x40) return a == 0x50 ? L.mstereo : a == 0x44 ? L.mpan : a < 0x44 ? L.atten[a & 3] : 0xff;
	c = &L.ch[(a >> 3) & 3]; aud_run(c, t);
	switch (a & 7) {
	case 0: return c->vol;
	case 1: return c->fb;
	case 2: return c->out;
	case 3: return c->lfsr;
	case 4: return c->bk;
	case 5: return c->ctl;
	case 6: return aud_count(c, t);
	default: return (c->misc & 8) | ((c->lfsr >> 4) & 0xf0);
	}
}

/* ---- cartridge ---------------------------------------------------------- */

static int cart_read(int bank)
{
	u8 v = 0xff;
	if (!bank) { if (L.mask0) v = L.cart[((L.shifter << L.shift0) + (L.counter & ((1 << L.shift0) - 1))) & L.mask0]; }
	else if (L.mask1) v = L.bank1[((L.shifter << L.shift1) + (L.counter & ((1 << L.shift1) - 1))) & L.mask1];
	if (!L.strobe) L.counter = (L.counter + 1) & 0x7ff;
	L.cpu.cycles--;
	return v;
}

/* Cartridges with an EEPROM: A1 and A7 of the counter are its clock and chip
 * select. The others keep the faster way. */
static int read_ee(int a)
{
	int c = L.counter, v = L.io_next(a);
	if (c != L.counter) eeprom_counter(c, L.counter);
	return v;
}

/* The GameDrive answers in place of the cartridge while it has something to say */
#if defined(SUZY_ASM) && !defined(IO_C)
int lynx_read_gd(int a);        /* io_060.asm; the common cases of read_gd() */
#else
#define lynx_read_gd read_gd
#endif
int read_gd(int a)
{
	int c = L.counter, v = -1;
	if (a == 0xfcb2 && L.gd.out && !(L.mapctl & 1)) {
		u32 t = now();
		if (gd_ready(t)) {
			if (!L.strobe) L.counter = (c + 1) & 0x7ff;
			L.cpu.cycles--;
			v = gd_read(t);
		}
	}
	if (v < 0) v = L.io_next(a);
	if (L.ee.type && c != L.counter) eeprom_counter(c, L.counter);
	return v;
}

/* a write moves the counter too, if nothing else */
static void cart_write(void)
{
	int c = L.counter;
	if (!L.strobe) L.counter = (c + 1) & 0x7ff;
	L.cpu.cycles--;
	if (L.ee.type) eeprom_counter(c, L.counter);
}

static void cart_strobe(int s)
{
	if (s) { if (L.ee.type) eeprom_counter(L.counter, 0); L.counter = 0; }
	if (s && !L.strobe) L.shifter = (L.shifter << 1) | L.addrdata;
	L.strobe = s;
}

/* ---- memory map ---------------------------------------------------------- */

/* Many games plug the ROM in and out dozens of times per frame, just because
 * the same register hides Suzy and Mikey. So it is never copied: it is always
 * in a second image of the memory 64K above, where the 65C02 core goes for
 * code at $FE00 or above while the ROM is in; reads come from L.rom. Only the
 * vectors are really swapped. */
static void vec_put(int in)
{
	u8 *r = L.ram + 0xfffa, *u = L.under + 2;
	if (in) { *(u32 *)u = *(u32 *)r; *(u16 *)(u + 4) = *(u16 *)(r + 4); u = L.rom + 0x1fa; }
	*(u16 *)r = *(u16 *)u; *(u32 *)(r + 2) = *(u32 *)(u + 2);
}

static void mapctl(u8 v)
{
	u8 rom = !(v & 4), vec = !(v & 8);
	L.mapctl = v;
	if (rom != L.romin) { L.romin = rom; L.cpu.attr = rom ? (u8 *)0x10000 : 0; }
	if (vec != L.vecin) { L.vecin = vec; vec_put(vec); }
}

/* Suzy and the display see RAM everywhere */
static u8 viewvec;
static void ram_view_(void) { if ((viewvec = L.vecin)) vec_put(0); }
static void cpu_view_(void) { if (viewvec) vec_put(1); }
void lynx_ram_view(void) { ram_view_(); }
void lynx_cpu_view(void) { cpu_view_(); }

/* ---- Suzy registers -------------------------------------------------------- */

static void math_mul(void)
{
	u32 r = (u32)L.sw[0x14 >> 1] * L.sw[0x12 >> 1];
	L.sysflags &= ~0x20;
	if ((L.sprsys & 0x80) && (L.signA ^ L.signC)) { if (r) L.sysflags |= 0x20; r = -r; }
	L.sw[0x22 >> 1] = r >> 16; L.sw[0x20 >> 1] = r;
	if (L.sprsys & 0x40) {
		u32 a = ((u32)L.sw[0x2e >> 1] << 16) | L.sw[0x2c >> 1], s = a + r;
		if (s < a) L.sysflags |= 0x60; else L.sysflags &= ~0x60;
		L.sw[0x2e >> 1] = s >> 16; L.sw[0x2c >> 1] = s;
	}
}

static void math_div(void)
{
	u32 n = ((u32)L.sw[0x22 >> 1] << 16) | L.sw[0x20 >> 1], d = L.sw[0x16 >> 1], q, r;
	L.sysflags &= ~0x60;
	if (d) { q = n / d; r = n - q * d; if (r) L.sysflags |= 0x20; }
	else { q = 0xffffffff; r = 0; L.sysflags |= 0x60; }
	L.sw[0x14 >> 1] = q >> 16; L.sw[0x12 >> 1] = q;
	L.sw[0x2e >> 1] = 0; L.sw[0x2c >> 1] = r;
}

static int isneg(u16 v) { return ((v - 1) & 0x8000) != 0; }

static int suzy_read(int a)
{
	if (a < 0x80) {
		int r = a & 0x3f;
		return r < 0x30 ? ((u8 *)L.sw)[r ^ 1] : 0xff;
	}
	switch (a) {
	case 0x88: return 1;
	case 0x92: return (L.suzy_left > 0) | (L.sprsys & 0x1a) | L.sysflags;
	case 0xb0: {
		u8 j = L.joy;
		if (L.sprsys & 8) j = (j & 15) | ((j & 0x50) << 1) | ((j & 0xa0) >> 1);
		return j; }
	case 0xb1: return L.switches;
	case 0xb2: return cart_read(0);
	case 0xb3: return cart_read(1);
	}
	return 0xff;
}

static void suzy_write(int a, u8 v)
{
	if (a < 0x80) {
		int r = a & 0x3f;
		if (r >= 0x30) return;
		if (r & 1) ((u8 *)L.sw)[r ^ 1] = v; else L.sw[r >> 1] = v;
		switch (a) {
		case 0x53: if (L.sprsys & 0x80) { u16 w = L.sw[0x12 >> 1]; if ((L.signC = isneg(w))) L.sw[0x12 >> 1] = -w; } break;
		case 0x55: if (L.sprsys & 0x80) { u16 w = L.sw[0x14 >> 1]; if ((L.signA = isneg(w))) L.sw[0x14 >> 1] = -w; } math_mul(); break;
		case 0x63: math_div(); break;
		case 0x6c: L.sysflags &= ~0x40; break;
		}
		return;
	}
	switch (a) {
	case 0x83: L.sprinit = v; break;
	case 0x90: L.busen = v; break;
	case 0x91: L.sprgo = v; if (!(v & 1)) L.suzy_left = 0; break;
	case 0x92: L.sprsys = v; break;
	case 0xb3: if (L.gd.on) gd_write(v, now()); /* fall through */
	case 0xb2: cart_write(); break;
	}
}

/* CPUSLEEP: Suzy gets the bus. The whole list is drawn at once and the
 * CPU sleeps for the time it would have taken. */
static void cpu_sleep(void)
{
	if (!(L.busen & 1)) return;
	if (L.sprgo & 1) {
		/* swap the ROM out only if Suzy is going to touch that part */
		int v = L.vecin && (L.sw[8 >> 1] > 0xfff8 - 80 * SCRH ||
			(!(L.sprsys & 0x20) && L.sw[0xa >> 1] > 0xfff8 - 80 * SCRH) || L.sw[0x10 >> 1] >= 0xfd00);
		if (v) ram_view_();
		L.suzy_left = suzy_paint();
		if (v) cpu_view_();
		L.sprgo &= ~1;
	}
	if (L.suzy_left > 0 && !L.irqf) {
		L.wake = now() + L.suzy_left;
		L.asleep = 1;
		stop_slice();
	}
}

/* ---- Mikey registers --------------------------------------------------------- */

static int mikey_read(int a)
{
	if (a < 0x20) {
		struct timer *p = &L.tm[a >> 2];
		timer_sync(a >> 2, now());
		switch (a & 3) {
		case 0: return p->bk;
		case 1: return p->ctla & 0x9f;
		case 2: return p->cur;
		default: return p->done;
		}
	}
	if (a <= 0x50) return aud_read(a - 0x20 + (a >= 0x40 ? 0x20 : 0));
	if (a >= 0xa0 && a < 0xc0) return L.pal[a - 0xa0];
	switch (a) {
	case 0x80: case 0x81: return L.irqf; /* up to date: whatever sets it is an event */
	case 0x84: case 0x85: return 0;
	case 0x86: return 0x80;
	case 0x88: return 2;    /* Lynx II: with 1, games don't use its volume and stereo registers */
	case 0x8b: {
		u8 r = 0; u32 since = now() - L.frame_t;
		r |= (L.iodir & 1) ? L.iodat & 1 : 1;
		r |= (L.iodir & 2) ? L.iodat & 2 : 0;
		r |= (L.iodir & 4) ? L.iodat & 4 : 4;
		r |= (L.iodir & 8) ? ((L.iodat & 8) && !(since >= L.line_t && since < 4 * L.line_t) ? 8 : 0) : 0;
		r |= (L.iodir & 16) ? L.iodat & 16 : L.gd.on && gd_ready(now()) ? 16 : L.ee.type ? L.ee.out : L.gd.on ? 0 : 16;
		return r; }
	case 0x8c: uart_sync(now()); L.cpu.irq = L.irqf != 0; return (L.tx_busy ? 0 : 0xa0) | (L.rx_ready ? 0x40 : 0) | L.rx_over;
	case 0x8d: uart_sync(now()); L.rx_ready = 0; return L.rxd;
	case 0x98: return 0xfd;
	}
	return 0xff;
}

static void mikey_write(int a, u8 v)
{
	u32 t;
	if (a < 0x20) {
		struct timer *p = &L.tm[a >> 2];
		t = now(); timer_sync(a >> 2, t);
		switch (a & 3) {
		case 0: p->bk = v; break;
		case 1:
			if ((v & 0x40)) p->done = 0;
			if ((v & 0x48) && (((p->ctla ^ v) & 7) || !(p->ctla & 8))) { p->last = t; if (p->link != 255) { timer_sync(p->link, t); L.tm[p->link].carry = 0; } }
			p->ctla = v & 0xbf;
			break;
		case 2: p->cur = v; break;
		case 3: p->done = v & 8; break;
		}
		if ((a >> 2) == 7 && (a & 3) < 2) { aud_sync(t); aud_clock(0, t); }
		schedule();
		return;
	}
	if (a <= 0x50) { aud_write(a - 0x20 + (a >= 0x40 ? 0x20 : 0), v); return; }
	if (a >= 0xa0 && a < 0xc0) { pal_write(a - 0xa0, a < 0xb0 ? v & 15 : v); return; }
	switch (a) {
	case 0x80: L.irqf &= ~v; uart_sync(now()); L.cpu.irq = L.irqf != 0; break;
	case 0x81: L.irqf |= v; L.cpu.irq = L.irqf != 0; break;
	case 0x87: cart_strobe(v & 1); break;
	case 0x8a: L.iodir = v; break;
	case 0x8b: L.iodat = v; L.addrdata = (v >> 1) & 1; break;
	case 0x8c: L.serctl = v; if (v & 8) L.rx_over = 0;
		if ((v & 2) && !L.tx_busy) { L.tx_busy = 1; L.txd = 0; L.tx_end = now() + uart_byte(); }
		uart_sync(now()); L.cpu.irq = L.irqf != 0; schedule(); break;
	case 0x8d: t = now(); uart_sync(t); L.txd = v; L.tx_busy = 1; L.tx_end = t + uart_byte(); schedule(); break;
	case 0x91: if (!v) cpu_sleep(); break;
	case 0x92: L.dispctl = v; break;
	case 0x93: L.pbkup = v; break;
	case 0x94: L.dispadr = (L.dispadr & 0xff00) | v; goto disp;
	case 0x95: L.dispadr = (L.dispadr & 0xff) | (v << 8);
	disp:	if (now() - L.frame_t < 3 * L.line_t) L.dispcur = L.dispadr;
		break;
	}
}

/* ---- CPU side of the I/O pages -------------------------------------------- */

int io_read(int a)
{
	L.stat_io++;
	if (a < 0xfd00) { if (!(L.mapctl & 1)) return suzy_read(a & 0xff); }
	else if (a < 0xfe00) { if (!(L.mapctl & 2)) return mikey_read(a & 0xff); }
	else if (a == 0xfff9) return L.mapctl;
	else if (a < 0xfff8 && L.romin) return L.rom[a - 0xfe00];
	return L.ram[a];
}

void io_write(int a, int v)
{
	L.stat_io++;
	if (a < 0xfd00) { if (!(L.mapctl & 1)) { suzy_write(a & 0xff, v); return; } }
	else if (a < 0xfe00) { if (!(L.mapctl & 2)) { mikey_write(a & 0xff, v); return; } }
	else if (a == 0xfff9) { mapctl(v); return; }
	else if (a >= 0xfffa && L.vecin) { L.under[a - 0xfff8] = v; return; }
	L.ram[a] = v;
}

#define OFF(f, o) typedef char off_##f[offsetof(struct lynx, f) == o ? 1 : -1]
OFF(ram, 84); OFF(irqf, 104); OFF(joy, 108); OFF(sprsys, 110); OFF(signA, 112); OFF(strobe, 118); OFF(suzy_left, 120); OFF(sw, 124); OFF(cart, 172); OFF(mask0, 180); OFF(shift0, 188); OFF(counter, 196); OFF(iodir, 200); OFF(frame_t, 204); OFF(gd, 212);

/* ---- main loop -------------------------------------------------------------- */

static void event(void)
{
	u32 t = L.T; int k;
	L.stat_events++;
	L.cpu.idled = 0;
	for (k = 0; k < nwatch; k++) {
		int i = watch[k];
		if ((s32)(t - due[i]) < 0) continue;
		timer_sync(i, t);
		if (i == 2 && noframe) framepend = 1;
		if (framepend) { framepend = 0; newframe(t); }
		due[i] = due_at(i, t);
	}
	if (framepend) { framepend = 0; newframe(t); }
	if (L.tx_busy || (L.serctl & 0xc0)) uart_sync(t);
	L.cpu.irq = L.irqf != 0;
	set_next(t);
}

void lynx_frame(void)
{
	memcpy(L.pal0, L.pal, 32); L.nplog = 0; L.dispcur = L.dispadr;
	L.frame_done = 0;
	{ int i; for (i = 0; i < 4; i++) L.ch[i].pos = L.aud_pos; }
	while (!L.frame_done) {
		s32 d = L.next_ev - L.T;
		if (L.asleep) {
			u32 to = L.next_ev;
			if ((s32)(L.wake - to) <= 0) { to = L.wake; L.asleep = 0; L.suzy_left = 0; }
			if ((s32)(to - L.T) > 0) L.T = to;
			if (!L.asleep) continue;
			d = 0;
		}
		if (d <= 0) {
			event();
			if (L.asleep && L.irqf) {   /* interrupts wake the CPU, Suzy waits */
				L.asleep = 0; L.suzy_left = L.wake - L.T;
				if (L.suzy_left < 0) L.suzy_left = 0;
			}
			continue;
		}
		L.stat_slices++;
		L.slice_t = L.T;
		if (d > 5000) d = 5000;         /* waiting loops are looked for at the start of a slice */
		L.slice_c = L.cpu.cycles = TICK2CYC(d);
		cpu6502_run(&L.cpu);
		L.T = now();
		L.cpu.cycles = L.slice_c = 0; L.slice_t = L.T;
	}
	aud_sync(L.T);
}

void lynx_reset(void)
{
	int i;
	mapctl(0x0f);
	memset(L.ram, 0, 65536 + 512);
	memset(L.tm, 0, sizeof L.tm);
	for (i = 0; i < 8; i++) L.tm[i].link = tlink[i];
	L.T = L.frame_t = 0; L.line_t = TICKS_PER_SEC / 60 / 105;
	L.irqf = 0; L.asleep = 0; L.suzy_left = 0; L.sprgo = L.busen = L.sprsys = L.sysflags = 0;
	memset(L.sw, 0, sizeof L.sw); memset(L.pens, 0, 16); suzy_set_pens(L.pens);
	L.sw[0x28 >> 1] = 0x7f; L.sw[0x2a >> 1] = 0x7f;
	L.dispadr = L.dispcur = 0; L.dispctl = 0;
	memset(L.pal, 0, 32);
	L.serctl = L.rx_ready = L.tx_busy = L.rx_over = 0;
	L.shifter = L.strobe = L.addrdata = L.iodir = L.iodat = 0; L.counter = 0;
	memset(L.ch, 0, sizeof L.ch); L.mstereo = 0; L.mpan = 0;
	for (i = 0; i < 4; i++) L.atten[i] = 0;
	memset(&L.cpu, 0, sizeof L.cpu);
	mapctl(0);
	memcpy(L.ram + 0x1fe00, L.rom, 512);
	L.cpu.mem = L.ram; 
#if defined(SUZY_ASM) && !defined(IO_C)
	L.cpu.read = lynx_read_a; L.cpu.write = lynx_write_a;
#else
	L.cpu.read = io_read; L.cpu.write = io_write;
#endif
	L.cart = L.cartmem; L.mask0 = L.cmask0; L.shift0 = L.cshift0;
	if (L.gd.on) { gd_reset(); L.io_next = (int (*)(int))L.cpu.read; L.cpu.read = L.ee.type ? (void *)read_gd : (void *)lynx_read_gd; }
	else if (L.ee.type) { L.io_next = (int (*)(int))L.cpu.read; L.cpu.read = (void *)read_ee; }
	if (L.ee.type) eeprom_reset();
	L.cpu.s = 0x1ff; L.cpu.p = 0x34; L.cpu.pc = L.rom[0x1fc] | (L.rom[0x1fd] << 8);
	cpu6502_setp(&L.cpu);
	find_event(0);
}

int lynx_init(const u8 *rom512, const u8 *lnx, u32 size, int rate, int maxsamples)
{
	int i, sd = 0; u32 p0, p1;
	memset(&L, 0, sizeof L);
	memcpy(L.rom, rom512, 512);
	for (i = 1; i < 4096; i++) par12[i] = par12[i >> 1] ^ (i & 1);
	if (size < 64 + 256) return 0;
	if (!memcmp(lnx, "LYNX", 4)) {
		p0 = lnx[4] | (lnx[5] << 8); p1 = lnx[6] | (lnx[7] << 8); L.rotation = lnx[58]; eeprom_init(lnx[60]); sd = lnx[60] & 0x40 && lnx[61] == 0;
		lnx += 64; size -= 64;
	} else { p1 = 0; for (p0 = 0x100; p0 < 0x800 && (p0 << 8) < size; p0 <<= 1); }
	for (L.shift0 = 0; L.shift0 < 11 && (1u << L.shift0) < p0; L.shift0++);
	for (L.shift1 = 0; L.shift1 < 11 && (1u << L.shift1) < p1; L.shift1++);
	L.mask0 = p0 ? (256u << L.shift0) - 1 : 0; L.mask1 = p1 ? (256u << L.shift1) - 1 : 0;
	L.cartsize = (L.mask0 ? L.mask0 + 1 : 0) + (L.mask1 ? L.mask1 + 1 : 0);
	L.cart = L.cartmem = malloc(L.cartsize + 4); L.cmask0 = L.mask0; L.cshift0 = L.shift0;
	if (sd && !gd_init()) return 0;
	membase = malloc(2 * 65536 + 512);
	if (!L.cart || !membase) return 0;
	memset(L.cart, 0xff, L.cartsize);
	memcpy(L.cart, lnx, size < L.cartsize ? size : L.cartsize);
	L.bank1 = L.cart + (L.mask0 ? L.mask0 + 1 : 0);
	L.ram = (u8 *)(((unsigned long)membase + 255) & ~255ul);
	L.aud_step = TICKS_PER_SEC / rate; L.aud_inv = ((1 << 20) + L.aud_step / 2) / L.aud_step; L.aud_max = maxsamples;
	for (i = 0; i < 4; i++) if (!(L.aud_buf[i] = malloc(maxsamples + 4))) return 0;
	lynx_reset();
	return 1;
}

void lynx_exit(void)
{
	int i;
	free(L.cartmem); gd_exit(); free(membase); for (i = 0; i < 4; i++) free(L.aud_buf[i]);
}
