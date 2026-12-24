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
#include "window.h"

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
static int encode(int c, UBYTE *d)
{
	int r = (c & 15) * 17, g = (c >> 8) * 17, b = ((c >> 4) & 15) * 17, v;
	switch (format) {
	case RGBFB_CLUT: d[0] = pen(c); return 1;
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

struct Window *ww_open(int width, int height, int size, int overlay, ULONG idcmp, const char *title)
{
	int bx, by; UBYTE d[4];
	win = 0; bm = 0; chunky = 0; lock = 0; nowok = 0; npens = 0; memset(pens, 0xff, sizeof pens); memset(dirty, 0, sizeof dirty);
	w = width; h = height; scale = size;
	if (!(scr = LockPubScreen(NULL))) return 0;
	bx = scr->WBorLeft + scr->WBorRight; by = scr->WBorTop + scr->Font->ta_YSize + 1 + scr->WBorBottom;
	while (scale > 1 && (w * scale + bx > scr->Width || h * scale + by > scr->Height)) scale--;
	mode = M_PLANES; format = RGBFB_CLUT;
	if (P96Base && p96GetBitMapAttr(scr->RastPort.BitMap, P96BMA_ISP96)) {
		if (overlay && open_overlay(idcmp, title)) { unit = 2; goto ok; }
		format = p96GetBitMapAttr(scr->RastPort.BitMap, P96BMA_RGBFORMAT);
		unit = encode(0, d) * scale;
		if (unit && (bm = p96AllocBitMap(w * scale, h * scale, 8 * unit / scale, BMF_USERPRIVATE | BMF_CLEAR, scr->RastPort.BitMap, format))) mode = M_CARD;
		else format = RGBFB_CLUT;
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
ok:
	sprintf(info, "window %dx, %s, format %lu", scale, mode == M_OVERLAY ? "overlay" : mode == M_CARD ? p96GetBitMapAttr(bm, P96BMA_ISONBOARD) ? "card" : "card (bitmap in RAM)" : "planes", format);
	return win;
bad:
	ww_close();
	return 0;
}

void ww_close(void)
{
	if (win) { if (mode == M_OVERLAY) { p96PIP_Close(win); bm = 0; } else CloseWindow(win); win = 0; }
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
	if (mode == M_CARD) BltBitMapRastPort(bm, x0, y0, win->RPort, win->BorderLeft + x0, win->BorderTop + y0, x1 - x0, y1 - y0, 0xc0);
	else WriteChunkyPixels(win->RPort, win->BorderLeft, win->BorderTop + y0, win->BorderLeft + w * scale - 1, win->BorderTop + y1 - 1, chunky + y0 * pitch, pitch);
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

void ww_refresh(void)
{
	BeginRefresh(win);
	if (mode != M_OVERLAY) put(0, h, 0, w);
	EndRefresh(win, TRUE);
}
