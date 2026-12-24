/* suzy.c - sprite engine.
 *
 * Every line is painted in two steps: first the source is decoded, scaled and
 * clipped into a line of bytes, one per screen pixel; then that line goes to
 * the 4 bit screen eight pixels at a time. The first step is done once for
 * lines that repeat (vertical zoom), and the second works in whole longs.
 */
#include <string.h>
#include "lynx.h"

#define GUARD 1024
/* the visible 160 pixels start at chunky[GUARD] */
#ifndef SUZY_ASM
static union { u32 l[(GUARD * 2 + 160) / 4 + 4]; u8 b[1]; } chunk;
#define LINE (chunk.b + GUARD)
#endif

/* ---- step 2, C version ------------------------------------------------- */
#ifndef SUZY_ASM
static __inline__ u32 pack8(const u32 *s)
{
	u32 a = s[0], b = s[1];
	a |= a >> 4; b |= b >> 4;
	a &= 0x00ff00ff; b &= 0x00ff00ff;
	a |= a >> 8; b |= b >> 8;
	return (a << 16) | (b & 0xffff);
}
static __inline__ u32 mask8(u32 p) { p |= p >> 1; p |= p >> 2; p &= 0x11111111; return (p << 4) - p; }

void suzy_put(const u8 *s, u8 *d, int n)
{
	const u32 *q = (const u32 *)s; u32 *o = (u32 *)d;
	for (; n > 0; n--, q += 2, o++) {
		u32 p, m;
		if (!(q[0] | q[1])) continue;
		p = pack8(q); m = mask8(p);
		*o = (*o & ~m) | p;
	}
}
void suzy_xor(const u8 *s, u8 *d, int n)
{
	const u32 *q = (const u32 *)s; u32 *o = (u32 *)d;
	for (; n > 0; n--, q += 2, o++) *o ^= pack8(q);
}
int suzy_coll(const u8 *s, u8 *d, int n, u32 id, int best)
{
	const u32 *q = (const u32 *)s; u32 *o = (u32 *)d;
	for (; n > 0; n--, q += 2, o++) {
		u32 m, old;
		if (!(q[0] | q[1])) continue;
		m = mask8(pack8(q)); old = *o & m;
		*o = (*o ^ old) | (id & m);
		for (; old; old >>= 4) if ((int)(old & 15) > best) best = old & 15;
	}
	return best;
}
void suzy_solid(const u8 *s, u8 *d, int a, int b)
{
	const u32 *q = (const u32 *)(s + (a & ~7)); u32 *o = (u32 *)(d + ((a & ~7) >> 1));
	u32 m = 0xffffffffu >> ((a & 7) * 4);
	for (a &= ~7; a < b; a += 8, q += 2, o++) {
		if (b - a < 8) m &= ~(0xffffffffu >> ((b - a) * 4));
		*o = (*o & ~m) | (pack8(q) & m); m = 0xffffffffu;
	}
}
void suzy_mark(const u8 *s, u8 *d, int n, u32 id)
{
	const u32 *q = (const u32 *)s; u32 *o = (u32 *)d;
	for (; n > 0; n--, q += 2, o++) { u32 m = mask8(pack8(q)); *o = (*o & ~m) | (id & m); }
}
#endif

/* ---- step 1, C version -------------------------------------------------- */
/* A read that would use the last bit of the data ends the line (hardware quirk) */
#ifndef SUZY_ASM
struct br { const u8 *p; s32 left; int pos; };
static __inline__ u32 getb(struct br *b, int n)
{
	u32 w = (b->p[0] << 16) | (b->p[1] << 8) | b->p[2];
	w = (w >> (24 - n - b->pos)) & ((1 << n) - 1);
	b->pos += n; b->p += b->pos >> 3; b->pos &= 7; b->left -= n;
	return w;
}
static __inline__ void run(struct sline *s, int left, int c, int n)
{
	if (n > s->room) n = s->room;
	s->room -= n;
	if (left) while (n-- > 0) *--s->dst = c; else while (n-- > 0) *s->dst++ = c;
}
static __inline__ void line(struct sline *s, int bpp, int packed, int left, int scaled)
{
	struct br b; int n;
	b.p = s->src; b.pos = 0; b.left = (s->end - s->src) * 8;
#define OUT(c, cnt) do { if (scaled) { u32 a_ = s->acc + (cnt) * s->hsiz; s->acc = a_ & 255; run(s, left, c, a_ >> 8); } else run(s, left, c, cnt); } while (0)
	if (!packed) {
		while (b.left > bpp && s->room > 0) { n = getb(&b, bpp); OUT(s->pen[n], 1); }
	} else while (b.left > 5 && s->room > 0) {
		int h = getb(&b, 5);
		if (!h) break;
		n = (h & 15) + 1;
		if (h & 16) {
			while (n-- && s->room > 0) { int c; if (b.left <= bpp) goto done; c = getb(&b, bpp); OUT(s->pen[c], 1); }
		} else { int c; if (b.left <= bpp) break; c = getb(&b, bpp); OUT(s->pen[c], n); }
	}
done:	s->stop = s->dst;
}
#define F(b, p, l, z) static void ln##b##p##l##z(struct sline *s) { line(s, b + 1, p, l, z); }
#define G(p, l, z) F(0, p, l, z) F(1, p, l, z) F(2, p, l, z) F(3, p, l, z)
G(0,0,0) G(1,0,0) G(0,1,0) G(1,1,0) G(0,0,1) G(1,0,1) G(0,1,1) G(1,1,1)
#define R(p, l, z) ln0##p##l##z, ln1##p##l##z, ln2##p##l##z, ln3##p##l##z
const linefn suzy_lines[32] = { R(0,0,0), R(1,0,0), R(0,1,0), R(1,1,0), R(0,0,1), R(1,0,1), R(0,1,1), R(1,1,1) };
#endif

/* ---- sprites -------------------------------------------------------------- */

#define RB(a) (ram[(u16)(a)])
static __inline__ u16 rw(const u8 *ram, u32 a) { return RB(a) | (RB(a + 1) << 8); }

/* quadrant order: down right, up right, up left, down left; bit 0 left, bit 1 up */
__attribute__((unused)) static const u8 qseq[4][4] = { { 0, 2, 3, 1 }, { 1, 0, 2, 3 }, { 2, 3, 1, 0 }, { 3, 1, 0, 2 } };

/* Any start position: a line that begins more than GUARD pixels outside the
 * screen (sprites much larger than it) goes pixel by pixel. */
static void far_line(struct sline *s, int bpp, int packed, int left, int skip, u8 *line)
{
	u32 pos = 0, bits = (s->end - s->src) * 8, acc = s->acc; u8 *d = line + (left ? SCRW : 0);
	s32 room = s->room - skip;
#define GB(n) ({ u32 q_ = pos >> 3, v_ = (s->src[q_] << 16) | (s->src[q_ + 1] << 8) | s->src[q_ + 2]; pos += (n); (v_ >> (24 - (pos - (q_ << 3)))) & ((1 << (n)) - 1); })
	int lit = !packed, cnt = packed ? 0 : 0x7fffffff, c = 0;
	while (room > 0) {
		u32 w;
		if (!cnt) {
			int h;
			if (bits - pos <= 5) break;
			if (!(h = GB(5))) break;
			cnt = (h & 15) + 1; lit = h & 16;
			if (!lit) { if (bits - pos <= (u32)bpp) break; c = GB(bpp); }
		}
		if (lit) { if (bits - pos <= (u32)bpp) break; c = GB(bpp); }
		cnt--;
		acc += s->hsiz; w = acc >> 8; acc &= 0xff;
		while (w--) {
			if (skip > 0) { skip--; continue; }
			if (room <= 0) break;
			room--;
			if (left) *--d = s->pen[c]; else *d++ = s->pen[c];
		}
	}
	s->stop = d;
}

#ifdef SUZY_ASM
/* The engine proper is in suzy_060.asm; this is only called for lines that
 * start more than GUARD pixels outside the screen. */
void suzy_far(struct sline *s, int fn, int left, int x, u8 *line, s32 *ab)
{
	int i;
	for (i = 0; i < (SCRW + 8) / 4; i++) ((u32 *)line)[i] = 0;
	s->room = left ? x + 1 : SCRW - x;
	far_line(s, (fn & 3) + 1, fn & 4, left, left ? x - (SCRW - 1) : -x, line);
	if (left) { ab[0] = s->stop - line; ab[1] = SCRW; } else { ab[0] = 0; ab[1] = s->stop - line; }
}
int suzy_run(u8 *ram, u16 *regs, int flags, int unused);
void suzy_key(u32 k0, u32 k1);
int suzy_paint(void) { return suzy_run(L.ram, L.sw, L.sprsys | (L.sprgo << 8), 0); }
void suzy_set_pens(const u8 *p)
{
	u32 a = 0, b = 0; int i;
	for (i = 0; i < 8; i++) { a = (a << 4) | p[i]; b = (b << 4) | p[i + 8]; }
	suzy_key(a, b);
}
#else
void suzy_set_pens(const u8 *p) { memcpy(L.pens, p, 16); }

/* Clears the 8 pixel groups that [a,b) touches but does not fill */
__attribute__((unused)) static __inline__ void edges(int a, int b)
{
	u8 *p = LINE; int e;
	for (e = a & ~7; e < a; e++) p[e] = 0;
	for (e = (b + 7) & ~7; b < e; b++) p[b] = 0;
}

__attribute__((unused)) static void fillnib(u8 *fb, int a, int b, u32 id)
{
	u8 *d = fb + (a >> 1); int n;
	if (a >= b) return;
	if (a & 1) { *d = (*d & 0xf0) | (id & 15); d++; a++; }
	n = (b - a) >> 1;
	while (n-- > 0) *d++ = id;
	if ((b - a) & 1) *d = (*d & 0x0f) | (id & 0xf0);
}

static __inline__ void decode(struct sline *s, int fn, int left, int x)
{
	int skip = left ? x - (SCRW - 1) : -x;
	if (skip > GUARD) far_line(s, (fn & 3) + 1, fn & 4, left, skip, LINE);
	else suzy_lines[fn | (left ? 8 : 0) | (s->hsiz != 0x100 || s->acc > 255 ? 16 : 0)](s);
}

/* returns ticks used by this sprite */
static u32 sprite(u8 *ram)
{
	u32 scb = L.sw[0x10 >> 1], a = scb, cost, id; u8 c0, c1, col;
	int bpp, type, q0, flip, quad, fq, sq, left, up, sleft, sup, collide, fred = 0, ever = 0;
	int depth, i, x, y, fn; s32 bx, by; u32 dline, tacc = 0, vacc;
	u16 hsiz, vsiz, stretch = 0, tilt = 0;
	static u32 pv[16], pc[16]; int samec, opaque;
	struct sline s;

	L.sw[0x2c >> 1] = scb;
	c0 = RB(a); c1 = RB(a + 1); col = RB(a + 2);
	L.sw[0x10 >> 1] = rw(ram, a + 3); a += 5; cost = 45;
	if (c1 & 4) return cost;
	bpp = (c0 >> 6) + 1; type = c0 & 7; depth = (c1 >> 4) & 3;
	dline = rw(ram, a);
	bx = (s16)(rw(ram, a + 2)) - (s16)L.sw[4 >> 1]; by = (s16)(rw(ram, a + 4)) - (s16)L.sw[6 >> 1];
	L.sw[0x14 >> 1] = rw(ram, a + 2); L.sw[0x16 >> 1] = rw(ram, a + 4); a += 6;
	if (depth) { L.sw[0x18 >> 1] = rw(ram, a); L.sw[0x1a >> 1] = rw(ram, a + 2); a += 4; cost += 8; }
	if (depth > 1) { stretch = rw(ram, a); a += 2; }
	if (depth > 2) { tilt = rw(ram, a); a += 2; }
	L.sw[0x1c >> 1] = stretch; L.sw[0x1e >> 1] = tilt;
	hsiz = L.sw[0x18 >> 1]; vsiz = L.sw[0x1a >> 1];
	if (!(c1 & 8)) {
		int n = (a & 0xff) == 0xfa ? 6 : 8;     /* hardware bug */
		u8 *p = L.pens;
		for (i = 0; i < n; i++) { u8 v = RB(a + i); *p++ = v >> 4; *p++ = v & 15; }
		cost += 16;
	}

	collide = !(L.sprsys & 0x20) && !(col & 0x20) && type != 1 && type != 5;
	id = (col & 15) * 0x11111111u;
	opaque = type < 2;
	/* pens as the two steps want them: 0 = leave the screen alone */
	samec = 1;
	{
		const u8 *p = L.pens; int hasE = 0, hasF = 0, m = (1 << bpp) - 1;
		for (i = 0; i <= m; i++) { u8 v = p[i]; pv[i] = v * 0x01010101u; if (v == 14) hasE = 1; else if (v == 15) hasF = 1; }
		if ((type == 2 || type == 3) && hasF) for (i = 0; i <= m; i++) if (p[i] == 15) { pv[i] = 0; samec = 0; }
		if (collide) {
			if (hasE && type != 3 && type != 4) samec = 0;
			if (!samec) for (i = 0; i <= m; i++) {
				u8 v = p[i];
				pc[i] = (opaque ? v != 14 : v && !(v == 14 && type != 3 && type != 4)) ? 0x01010101u : 0;
			}
		}
	}

	q0 = (c1 & 1) | (c1 & 2); flip = ((c0 >> 5) & 1) | ((c0 >> 3) & 2);
	quad = 0; sq = qseq[q0][0]; fq = sq ^ flip; sleft = fq & 1; sup = fq & 2;
	left = sleft; up = sup; y = by;
	vacc = (sq & 2) ? 0 : L.sw[0x2a >> 1];
	fn = (bpp - 1) | ((c1 & 0x80) ? 0 : 4);

	for (;;) {
		u32 off = RB(dline), h, n; const u8 *src; int cached = 0, xa = 0, xb = 0;
		if (off < 2) {
			cost += 56;
			dline = (u16)(dline + off);
			if (!off) break;
			quad = (quad + 1) & 3; sq = qseq[q0][quad]; fq = sq ^ flip;
			left = fq & 1; up = fq & 2; y = by; if (up != sup) y += up ? -1 : 1;
			vacc = (sq & 2) ? 0 : L.sw[0x2a >> 1];
			continue;
		}
		src = ram + dline + 1;
		if (dline + off > 0x10000) memcpy(ram + 0x10000, ram, 256);
		dline = (u16)(dline + off);
		vacc = (u16)(vacc + vsiz); h = vacc >> 8; vacc &= 0xff;
		if (!h) { cost += 20; continue; }
		if (!(stretch | tilt)) {
			/* whole block above or below the screen */
			if (up ? y < 0 : y >= SCRH) { y += up ? -(int)h : (int)h; continue; }
		}
		for (n = 0; n < h; n++) {
			if ((unsigned)y < SCRH) {
				x = bx; if (left != sleft) x += left ? -1 : 1;
				if (left ? x >= 0 : x < SCRW) {
					u16 fa; u8 *fb;
					if (!cached) {
						s.src = src; s.end = src + off - 1; s.hsiz = hsiz;
						s.acc = (sq & 1) ? 0 : L.sw[0x28 >> 1];
						s.room = left ? x + 1 : SCRW - x;
						s.pen = pv;
						s.dst = LINE + x + (left != 0); /* going left it is pre-decremented */
						if (s.room > 0) {
							u8 *beg = s.dst;
							if (left ? beg > LINE + SCRW : beg < LINE) beg = LINE + (left ? SCRW : 0);
							decode(&s, fn, left, x);
							if (left ? s.stop > beg : s.stop < beg) s.stop = beg;
							if (left) { xa = s.stop - LINE; xb = beg - LINE; } else { xa = beg - LINE; xb = s.stop - LINE; }
							if (xa < 0) xa = 0;
							if (xb > SCRW) xb = SCRW;
						} else xa = xb = 0;
						cost += 70 + (off << 1) + ((xb - xa) * 5 >> 1);
						if (xb > xa) edges(xa, xb);
						cached = !(stretch | tilt) && (samec || !collide);
					} else cost += 70 + (off << 1) + ((xb - xa) * 5 >> 1);
					if (xb > xa) {
						int g = xa & ~7, ng = ((xb + 7) >> 3) - (xa >> 3);
						const u8 *lp = LINE + g;
						ever = 1;
						fa = L.sw[8 >> 1] + y * 80; fb = ram + fa;
						if (opaque) suzy_solid(LINE, fb, xa, xb);
						else if (type == 6) suzy_xor(lp, fb + (g >> 1), ng);
						else suzy_put(lp, fb + (g >> 1), ng);
						if (collide) {
							u8 *cb = ram + (u16)(L.sw[0xa >> 1] + y * 80);
							cost += (xb - xa) * 2;
							if (!samec) {   /* pens that count differ from pens that show */
								struct sline c = s;
								c.src = src; c.end = src + off - 1; c.hsiz = hsiz; c.pen = pc;
								c.acc = (sq & 1) ? 0 : L.sw[0x28 >> 1];
								c.room = left ? x + 1 : SCRW - x;
								c.dst = LINE + x + (left != 0);
								decode(&c, fn, left, x);
								edges(xa, xb);
							}
							if (!opaque) fred = suzy_coll(lp, cb + (g >> 1), ng, id, fred);
							else if (samec) fillnib(cb, xa, xb, id);
							else suzy_mark(lp, cb + (g >> 1), ng, id);
						}
					}
				} else cost += 46;
			}
			y += up ? -1 : 1;
			if (tilt) { tacc += tilt; bx += (s16)tacc >> 8; tacc &= 0xff; cost += 18; }
			hsiz += stretch;
		}
		if ((L.sprsys & 0x10) && stretch) vsiz += stretch * h;
	}
	L.sw[0x12 >> 1] = dline; L.sw[0x18 >> 1] = hsiz; L.sw[0x1a >> 1] = vsiz;
	a = scb + L.sw[0x24 >> 1];
	if (collide && type >= 2) RB(a) = fred;
	if (L.sprgo & 4) { if (ever) RB(a) &= 0x7f; else RB(a) |= 0x80; }
	return cost;
}

int suzy_paint(void)
{
	u8 *ram = L.ram; u32 cost = 0; int n = 0;
	while (L.sw[0x10 >> 1] & 0xff00) {
		cost += sprite(ram);
		if (++n > 4096) break;
	}
	L.stat_sprites += n;
	return cost;
}
#endif
