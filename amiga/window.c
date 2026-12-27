/* window.c - the Lynx screen in a window of the Workbench
 *
 * Works on a public screen of any depth: 8, 15, 16, 24 or 32 bits on a
 * graphics card, or bitplanes. Three ways:
 *
 * - overlay: the card itself scales a picture of 160 x 102 (P96 PIP).
 * - card: each line that changed is written once, in the format of the
 *   screen, to a bitmap in the memory of the card. The card repeats it
 *   downwards and copies the result to the window. The bus is slow and the
 *   blitter of the card is fast, so nothing is sent twice.
 * - planes: WriteChunkyPixels().
 *
 * And a window without borders that is the picture of a Lynx, with the game in
 * its screen. Windows have no shape here: the corners show a copy of what was
 * behind, that is made again when the window has been moved.
 */
#include <string.h>
#include <stdio.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <libraries/Picasso96.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/Picasso96.h>
#include <proto/dos.h>
#include "window.h"
#include "console.h"

extern struct Library *P96Base;

enum { M_OVERLAY, M_CARD, M_PLANES };
static struct Window *win; static struct Screen *scr; static struct BitMap *bm;
static int mode, w, h, scale, unit;     /* unit: bytes of a Lynx pixel in a row */
static ULONG format; static UBYTE *mem; static int pitch; static LONG lock;
static UBYTE *chunky; static ULONG chunkysize;
static u32 pat[16][8];                  /* each colour, `unit' bytes of it */
static u16 now[16]; static int nowok;
static struct { UWORD x0, x1; } dirty[160];
static char info[80];
static int ox, oy;                      /* of the game in the window */

/* ---- colours --------------------------------------------------------------- */

static WORD pens[4096]; static int npens, flushpens;

static void free_pens(void)
{
	int i;
	if (npens) for (i = 0; i < 4096; i++) if (pens[i] >= 0) ReleasePen(scr->ViewPort.ColorMap, pens[i]);
	memset(pens, 0xff, sizeof pens); npens = flushpens = 0; nowok = 0;
}

/* The pens of a public screen are shared, so ask the system for the nearest
 * one. They are given back now and then: a fade goes through a lot of them. */
static int pen(int c)
{
	if (pens[c] < 0) {
		static const struct TagItem t[] = { { OBP_Precision, PRECISION_EXACT }, { OBP_FailIfBad, FALSE }, { TAG_DONE, 0 } };
		LONG p = ObtainBestPenA(scr->ViewPort.ColorMap, (c & 15) * 0x11111111u, (c >> 8) * 0x11111111u, ((c >> 4) & 15) * 0x11111111u, (struct TagItem *)t);
		if (p < 0) return 0;
		pens[c] = p;
		if (++npens > 128) flushpens = 1;
	}
	return pens[c];
}

/* one pixel in the format of the bitmap; returns how many bytes */
static int encode_rgb(int r, int g, int b, UBYTE *d)
{
	int v;
	switch (format) {
	case RGBFB_R8G8B8: d[0] = r; d[1] = g; d[2] = b; return 3;
	case RGBFB_B8G8R8: d[0] = b; d[1] = g; d[2] = r; return 3;
	case RGBFB_A8R8G8B8: d[0] = 0; d[1] = r; d[2] = g; d[3] = b; return 4;
	case RGBFB_A8B8G8R8: d[0] = 0; d[1] = b; d[2] = g; d[3] = r; return 4;
	case RGBFB_R8G8B8A8: d[0] = r; d[1] = g; d[2] = b; d[3] = 0; return 4;
	case RGBFB_B8G8R8A8: d[0] = b; d[1] = g; d[2] = r; d[3] = 0; return 4;
	case RGBFB_R5G6B5: case RGBFB_R5G6B5PC: v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; break;
	case RGBFB_R5G5B5: case RGBFB_R5G5B5PC: v = (r >> 3) << 10 | (g >> 3) << 5 | b >> 3; break;
	case RGBFB_B5G6R5PC: v = (b >> 3) << 11 | (g >> 2) << 5 | r >> 3; break;
	case RGBFB_B5G5R5PC: v = (b >> 3) << 10 | (g >> 3) << 5 | r >> 3; break;
	default: return 0;
	}
	if (format == RGBFB_R5G6B5 || format == RGBFB_R5G5B5) { d[0] = v >> 8; d[1] = v; }
	else { d[0] = v; d[1] = v >> 8; }
	return 2;
}

static int encode(int c, UBYTE *d)
{
	if (format == RGBFB_CLUT) { d[0] = pen(c); return 1; }
	return encode_rgb((c & 15) * 17, (c >> 8) * 17, ((c >> 4) & 15) * 17, d);
}

/* and back, near enough */
static void decode_rgb(const UBYTE *s, int *o)
{
	int v, r = 0, g = 1, b = 2;
	switch (format) {
	case RGBFB_B8G8R8: case RGBFB_B8G8R8A8: r = 2; b = 0; break;
	case RGBFB_A8R8G8B8: r = 1; g = 2; b = 3; break;
	case RGBFB_A8B8G8R8: r = 3; g = 2; b = 1; break;
	case RGBFB_R5G6B5: case RGBFB_R5G5B5: case RGBFB_R5G6B5PC: case RGBFB_R5G5B5PC: case RGBFB_B5G6R5PC: case RGBFB_B5G5R5PC:
		v = format == RGBFB_R5G6B5 || format == RGBFB_R5G5B5 ? s[0] << 8 | s[1] : s[1] << 8 | s[0];
		if (format == RGBFB_R5G6B5 || format == RGBFB_R5G6B5PC || format == RGBFB_B5G6R5PC) { r = v >> 11; g = v >> 6 & 31; }
		else { r = v >> 10 & 31; g = v >> 5 & 31; }
		b = v & 31;
		if (format == RGBFB_B5G6R5PC || format == RGBFB_B5G5R5PC) { v = r; r = b; b = v; }
		o[0] = r << 3 | r >> 2; o[1] = g << 3 | g >> 2; o[2] = b << 3 | b >> 2; return;
	}
	o[0] = s[r]; o[1] = s[g]; o[2] = s[b];
}

void ww_colours(const u16 *c)
{
	int i, k, n;
	if (nowok && !memcmp(c, now, sizeof now)) return;
	for (i = 0; i < 16; i++) {
		UBYTE *d = (UBYTE *)pat[i];
		if (nowok && c[i] == now[i]) continue;
		n = encode(c[i], d);
		for (k = n; k < unit; k++) d[k] = d[k - n];
	}
	memcpy(now, c, sizeof now); nowok = 1;
}

/* ---- window ------------------------------------------------------------------ */

static int lastw, lasth;                /* inside of the overlay window */
static int open_overlay(ULONG idcmp, const char *title)
{
	static const UBYTE fmt[] = { RGBFB_R5G6B5PC, RGBFB_R5G5B5PC, RGBFB_R5G6B5, RGBFB_R5G5B5, RGBFB_B5G6R5PC, RGBFB_B5G5R5PC };
	unsigned i; LONG err;
	for (i = 0; i < sizeof fmt; i++) {
		win = p96PIP_OpenTags(P96PIP_SourceFormat, fmt[i], P96PIP_SourceWidth, w, P96PIP_SourceHeight, h, P96PIP_ErrorCode, (ULONG)&err,
			P96PIP_AllowCropping, TRUE, WA_PubScreen, (ULONG)scr, WA_Title, (ULONG)title, WA_InnerWidth, w * scale, WA_InnerHeight, h * scale,
			WA_Left, (scr->Width - w * scale) / 2, WA_Top, (scr->Height - h * scale) / 2, WA_MinWidth, w, WA_MinHeight, h, WA_MaxWidth, ~0, WA_MaxHeight, ~0,
			WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_SizeBBottom, TRUE, WA_Activate, TRUE,
			WA_SimpleRefresh, TRUE, WA_IDCMP, idcmp, TAG_DONE);
		if (!win) continue;
		lastw = w * scale; lasth = h * scale;
		bm = 0;
		p96PIP_GetTags(win, P96PIP_SourceBitMap, (ULONG)&bm, TAG_DONE);
		if (bm) {
			/* it may open as big as the picture, whatever we ask for */
			int ww = w * scale + win->BorderLeft + win->BorderRight, wh = h * scale + win->BorderTop + win->BorderBottom;
			if (ww > scr->Width || wh > scr->Height) { scale--; ww -= w; wh -= h; lastw -= w; lasth -= h; }
			if (win->Width != ww || win->Height != wh) ChangeWindowBox(win, (scr->Width - ww) / 2, (scr->Height - wh) / 2, ww, wh);
			format = fmt[i]; mode = M_OVERLAY; return 1;
		}
		p96PIP_Close(win); win = 0;
	}
	return 0;
}

/* ---- the picture of the console ------------------------------------------------- */

static struct console con; static struct BitMap *conbm;
static UBYTE *confile, enc[256][4]; static WORD conpens[256];
static int dragging, dragx, dragy, overoff;
static void paint(void);

static UBYTE *load_console(ULONG *size)
{
	BPTR f = Open((STRPTR)"PROGDIR:Lynx060.console", MODE_OLDFILE); UBYTE *m = 0; LONG n;
	if (!f) return 0;
	Seek(f, 0, OFFSET_END); n = Seek(f, 0, OFFSET_BEGINNING);
	if (n > 0 && (m = AllocVec(n, MEMF_ANY)) && Read(f, m, n) != n) { FreeVec(m); m = 0; }
	Close(f); *size = n;
	return m;
}

/* What is on the screen at x, y, with the console over it */
static int compose(int x, int y)
{
	struct RenderInfo ri; LONG l; ULONG f = p96GetBitMapAttr(conbm, P96BMA_RGBFORMAT);
	if (f != format) return 0;
	BltBitMap(scr->RastPort.BitMap, x, y, conbm, 0, 0, con.w, con.h, 0xc0, 0xff, NULL);
	WaitBlit();
	if (!(l = p96LockBitMap(conbm, (UBYTE *)&ri, sizeof ri))) return 0;
	con_draw(&con, ri.Memory, ri.BytesPerRow, unit / scale, (const u8 (*)[4])enc, encode_rgb, format == RGBFB_CLUT ? 0 : decode_rgb);
	p96UnlockBitMap(conbm, l);
	return 1;
}

static int open_console(int turn, ULONG idcmp, const char *title)
{
	ULONG size; int i, x, y;
	if (!(confile = load_console(&size)) || !con_open(&con, confile, size, turn)) return 0;
	if (con.w > scr->Width || con.h > scr->Height) return 0;
	if (!(conbm = p96AllocBitMap(con.w, con.h, 8 * unit / scale, BMF_USERPRIVATE, scr->RastPort.BitMap, format))) return 0;
	for (i = 0; i < 256; i++) {
		const u8 *c = con.pal + 4 * i;
		if (format != RGBFB_CLUT) encode_rgb(c[0], c[1], c[2], enc[i]);
		else if (c[3] > 127) {
			static const struct TagItem t[] = { { OBP_Precision, PRECISION_IMAGE }, { OBP_FailIfBad, FALSE }, { TAG_DONE, 0 } };
			conpens[i] = ObtainBestPenA(scr->ViewPort.ColorMap, c[0] * 0x01010101u, c[1] * 0x01010101u, c[2] * 0x01010101u, (struct TagItem *)t);
			enc[i][0] = conpens[i] < 0 ? 1 : conpens[i];
		}
	}
	x = (scr->Width - con.w) / 2; y = (scr->Height - con.h) / 2;
	Delay(10);                              /* a window that has just closed: let them draw what was behind */
	if (!compose(x, y)) return 0;
	win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)scr, WA_Left, x, WA_Top, y, WA_Width, con.w, WA_Height, con.h, WA_Borderless, TRUE,
		WA_MinWidth, 1, WA_MinHeight, 1, WA_MaxWidth, ~0, WA_MaxHeight, ~0, WA_ScreenTitle, (ULONG)title,
		WA_Activate, TRUE, WA_SimpleRefresh, TRUE, WA_IDCMP, idcmp | IDCMP_REFRESHWINDOW | IDCMP_MOUSEBUTTONS, TAG_DONE);
	if (!win) return 0;
	ox = con.x; oy = con.y; dragging = overoff = 0;
	paint();
	return 1;
}

static void close_console(void)
{
	int i;
	if (conbm) { WaitBlit(); p96FreeBitMap(conbm); conbm = 0; }
	for (i = 0; i < 256; i++) if (conpens[i] >= 0) { ReleasePen(scr->ViewPort.ColorMap, conpens[i]); conpens[i] = -1; }
	if (confile) { FreeVec(confile); confile = 0; }
}

/* Changes the window and waits until it is done, but not for ever */
static void box(int x, int y, int cw, int ch)
{
	int i;
	ChangeWindowBox(win, x, y, cw, ch);
	for (i = 0; i < 50 && (win->Width != cw || win->Height != ch); i++) Delay(1);
}

/* The window is somewhere else: make it tiny for a moment to see what is behind */
static void moved(void)
{
	int x = win->LeftEdge, y = win->TopEdge;
	box(x, y, 1, 1);
	Delay(12);                              /* the others draw their windows again */
	compose(x, y);
	box(x, y, con.w, con.h);
	paint();
}

static int on_off(int x, int y) { return x >= con.ox0 && x < con.ox1 && y >= con.oy0 && y < con.oy1; }

/* The left button. Returns 1 when the console was switched off */
int ww_button(int code, int x, int y, ULONG secs, ULONG mics)
{
	static ULONG s0, m0; static int startx, starty;
	if (!conbm) return 0;
	if (code == SELECTUP) {
		int was = overoff;
		if (dragging) Delay(2);         /* the last move may not be done yet */
		if (dragging && (win->LeftEdge != startx || win->TopEdge != starty)) moved();
		dragging = overoff = 0;
		return was && on_off(x, y);
	}
	if (code != SELECTDOWN || !con_solid(&con, x, y)) return 0;
	if (on_off(x, y)) { overoff = 1; return 0; }
	if (DoubleClick(s0, m0, secs, mics)) { s0 = m0 = 0; WindowToBack(win); return 0; }
	s0 = secs; m0 = mics;
	WindowToFront(win);
	dragging = 1; dragx = scr->MouseX - (startx = win->LeftEdge); dragy = scr->MouseY - (starty = win->TopEdge);
	return 0;
}

/* once per frame: follow the mouse */
static void drag(void)
{
	int x = scr->MouseX - dragx, y = scr->MouseY - dragy;
	if (!(win->Flags & WFLG_WINDOWACTIVE)) { dragging = 0; moved(); return; }        /* nobody tells us about the button */
	if (x > scr->Width - con.w) x = scr->Width - con.w;
	if (y > scr->Height - con.h) y = scr->Height - con.h;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x != win->LeftEdge || y != win->TopEdge) ChangeWindowBox(win, x, y, con.w, con.h);
}

struct Window *ww_open(int width, int height, int size, int how, int turn, ULONG idcmp, const char *title)
{
	int bx, by, console = how == WW_CONSOLE; UBYTE d[4];
	conbm = 0; confile = 0; memset(conpens, 0xff, sizeof conpens); ox = oy = 0;
	if (console) size = 2;
	win = 0; bm = 0; chunky = 0; lock = 0; nowok = 0; npens = 0; memset(pens, 0xff, sizeof pens); memset(dirty, 0, sizeof dirty);
	w = width; h = height; scale = size;
	if (!(scr = LockPubScreen(NULL))) return 0;
	bx = scr->WBorLeft + scr->WBorRight; by = scr->WBorTop + scr->Font->ta_YSize + 1 + scr->WBorBottom;
	while (scale > 1 && (w * scale + bx > scr->Width || h * scale + by > scr->Height)) scale--;
	mode = M_PLANES; format = RGBFB_CLUT;
	if (P96Base && p96GetBitMapAttr(scr->RastPort.BitMap, P96BMA_ISP96)) {
		if (how == WW_OVERLAY && open_overlay(idcmp, title)) { unit = 2; goto ok; }
		format = p96GetBitMapAttr(scr->RastPort.BitMap, P96BMA_RGBFORMAT);
		unit = encode(0, d) * scale;
		if (unit && (bm = p96AllocBitMap(w * scale, h * scale, 8 * unit / scale, BMF_USERPRIVATE | BMF_CLEAR, scr->RastPort.BitMap, format))) mode = M_CARD;
		else format = RGBFB_CLUT;
		if (console && mode == M_CARD && scale == 2) { if (open_console(turn, idcmp, title)) goto ok; close_console(); }
	}
	if (mode == M_PLANES) {
		if (GfxBase->LibNode.lib_Version < 40) goto bad;
		unit = scale; pitch = (w * scale + 31) & ~31;
		if (!(chunky = AllocVec(chunkysize = pitch * h * scale, MEMF_ANY | MEMF_CLEAR))) goto bad;
	}
	win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)scr, WA_Title, (ULONG)title, WA_InnerWidth, w * scale, WA_InnerHeight, h * scale,
		WA_Left, (scr->Width - w * scale - bx) / 2, WA_Top, (scr->Height - h * scale - by) / 2,
		WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Activate, TRUE, WA_SimpleRefresh, TRUE, WA_IDCMP, idcmp | IDCMP_REFRESHWINDOW, TAG_DONE);
	if (!win) goto bad;
	ox = win->BorderLeft; oy = win->BorderTop;
ok:
	sprintf(info, "%s %dx, %s, format %lu", conbm ? "console" : "window", scale, mode == M_OVERLAY ? "overlay" : mode == M_CARD ? p96GetBitMapAttr(bm, P96BMA_ISONBOARD) ? "card" : "card (bitmap in RAM)" : "planes", format);
	return win;
bad:
	ww_close();
	return 0;
}

void ww_close(void)
{
	if (win) { if (mode == M_OVERLAY) { p96PIP_Close(win); bm = 0; } else CloseWindow(win); win = 0; }
	if (scr) close_console();
	if (bm) { WaitBlit(); p96FreeBitMap(bm); bm = 0; }
	if (chunky) { FreeVec(chunky); chunky = 0; }
	if (scr) { free_pens(); UnlockPubScreen(NULL, scr); scr = 0; }
}

const char *ww_info(void) { return info; }

/* ---- a frame ------------------------------------------------------------------- */

int ww_begin(void)
{
	int all = 0;
	if (flushpens) { free_pens(); all = 1; }
	if (mode == M_PLANES) mem = chunky;
	else {
		struct RenderInfo ri;
		WaitBlit();
		if (!(lock = p96LockBitMap(bm, (UBYTE *)&ri, sizeof ri))) return 0;
		mem = ri.Memory; pitch = ri.BytesPerRow;
	}
	return 1 + all;
}

void ww_line(int y, const u8 *src, int first, int longs)
{
	UBYTE *row = mem + y * (mode == M_OVERLAY ? 1 : scale) * pitch + first * 8 * unit; ULONG *d = (ULONG *)row; int n = longs * 8, k, v;
	if (first * 8 + n > w) n = w - first * 8;
	n >>= 1;                                /* pairs of pixels */
	dirty[y].x0 = first * 8; dirty[y].x1 = first * 8 + 2 * n;
	switch (unit) {
	case 2: do { v = *src++; *d++ = (pat[v >> 4][0] & 0xffff0000) | (pat[v & 15][0] >> 16); } while (--n); return;
	case 4: do { v = *src++; *d++ = pat[v >> 4][0]; *d++ = pat[v & 15][0]; } while (--n); return;
	case 8: do { u32 a, b; v = *src++; a = pat[v >> 4][0]; b = pat[v & 15][0]; d[0] = a; d[1] = a; d[2] = b; d[3] = b; d += 4; } while (--n); return;
	}
	if (!(unit & 3)) {
		const int m = unit >> 2; const u32 *p;
		do {
			v = *src++;
			p = pat[v >> 4]; k = m; do *d++ = *p++; while (--k);
			p = pat[v & 15]; k = m; do *d++ = *p++; while (--k);
		} while (--n);
		return;
	}
	{       /* odd sizes: made in memory first */
		static ULONG line[160 * 8]; ULONG *s = line; int bytes = 2 * n * unit;
		if (unit & 1) {
			UBYTE *b = (UBYTE *)line; const UBYTE *p;
			do { v = *src++; p = (UBYTE *)pat[v >> 4]; k = unit; do *b++ = *p++; while (--k); p = (UBYTE *)pat[v & 15]; k = unit; do *b++ = *p++; while (--k); } while (--n);
		} else {
			UWORD *b = (UWORD *)line; const UWORD *p;
			do { v = *src++; p = (UWORD *)pat[v >> 4]; k = unit >> 1; do *b++ = *p++; while (--k); p = (UWORD *)pat[v & 15]; k = unit >> 1; do *b++ = *p++; while (--k); } while (--n);
		}
		for (k = bytes >> 2; k > 0; k--) *d++ = *s++;
		for (row = (UBYTE *)d, k = 0; k < (bytes & 3); k++) row[k] = ((UBYTE *)s)[k];
	}
}

static void put(int y0, int y1, int x0, int x1)
{
	x0 *= scale; x1 *= scale; y0 *= scale; y1 *= scale;
	if (mode == M_CARD) BltBitMapRastPort(bm, x0, y0, win->RPort, ox + x0, oy + y0, x1 - x0, y1 - y0, 0xc0);
	else WriteChunkyPixels(win->RPort, ox, oy + y0, ox + w * scale - 1, oy + y1 - 1, chunky + y0 * pitch, pitch);
}

/* The player changed the size of the overlay window: keep the shape of the
 * picture. The side that moved more decides. Intuition takes its time to do
 * these things, so wait until the window has been still for some frames. */
static void keep_shape(void)
{
	static int seenw, seenh, still; int bx, by, iw, ih, dw, dh, mw, mh, x, y;
	if (win->Width != seenw || win->Height != seenh) { seenw = win->Width; seenh = win->Height; still = 0; return; }
	if (still > 8 || ++still != 8) return;
	bx = win->BorderLeft + win->BorderRight; by = win->BorderTop + win->BorderBottom;
	iw = win->Width - bx; ih = win->Height - by;
	dw = iw - lastw; dh = ih - lasth;
	if (dw < 0) dw = -dw;
	if (dh < 0) dh = -dh;
	if (!dw && !dh) return;
	if (dw * h >= dh * w) ih = (iw * h + w / 2) / w; else iw = (ih * w + h / 2) / h;
	mw = scr->Width - bx; mh = scr->Height - by;
	if (iw > mw) { iw = mw; ih = iw * h / w; }
	if (ih > mh) { ih = mh; iw = ih * w / h; }
	if (iw < w || ih < h) { iw = w; ih = h; }
	lastw = iw; lasth = ih;
	iw += bx; ih += by;
	if (iw == win->Width && ih == win->Height) return;
	x = win->LeftEdge; y = win->TopEdge;
	if (x + iw > scr->Width) x = scr->Width - iw;
	if (y + ih > scr->Height) y = scr->Height - ih;
	ChangeWindowBox(win, x, y, iw, ih);
}

void ww_end(void)
{
	int y, k, top = -1, x0 = 999, x1 = 0, last = 0;
	if (lock) { p96UnlockBitMap(bm, lock); lock = 0; }
	if (mode == M_OVERLAY) { keep_shape(); return; }
	if (dragging) drag();
	for (y = 0; y < h; y++) {
		int a = dirty[y].x0, b = dirty[y].x1, r = y * scale;
		if (!b) continue;
		if (mode == M_PLANES) for (k = 1; k < scale; k++) CopyMem(chunky + r * pitch + a * scale, chunky + (r + k) * pitch + a * scale, (b - a) * scale);
		else for (k = 1; k < scale; k *= 2) BltBitMap(bm, a * scale, r, bm, a * scale, r + k, (b - a) * scale, k * 2 > scale ? scale - k : k, 0xc0, 0xff, NULL);
		dirty[y].x1 = 0;
		if (top >= 0 && y - last > 8) { put(top, last + 1, x0, x1); top = -1; x0 = 999; x1 = 0; }
		if (top < 0) top = y;
		if (a < x0) x0 = a;
		if (b > x1) x1 = b;
		last = y;
	}
	if (top >= 0) put(top, last + 1, x0, x1);
}

static void paint(void)
{
	if (conbm) BltBitMapRastPort(conbm, 0, 0, win->RPort, 0, 0, con.w, con.h, 0xc0);
	if (mode != M_OVERLAY) put(0, h, 0, w);
}

void ww_refresh(void)
{
	BeginRefresh(win); paint(); EndRefresh(win, TRUE);
}
