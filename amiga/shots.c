/* shots.c - pictures of the chosen game in the window
 *
 * They are read from the drawer Screenshots next to the program by the
 * datatypes of the system, so any format that has one will do. These belong
 * to the game "Klax":
 *
 *	Klax.png  Klax1.jpg  Klax 2.gif  Klax_03.iff  Klax/anything
 *
 * Case, spaces, punctuation and what is in brackets don't count. If there are
 * several they take turns.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <devices/timer.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <libraries/Picasso96.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/datatypes.h>
#include <proto/utility.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <proto/Picasso96.h>
#include "shots.h"

#define DRAWER "PROGDIR:Screenshots"
enum { MOST = 12, WAITLOAD = 250000, WAITNEXT = 2000000 };      /* pictures of a game; microseconds */

struct file { struct file *next; char *path; char key[60]; };
struct pic { char *path; UBYTE *rgb; int w, h, pens; };

extern struct Library *P96Base;
struct Library *DataTypesBase;
static struct Library *p96;
static struct file *files; static char path[400];
static struct pic pics[MOST]; static int npics, turn; static char game[60];
static struct Window *win; static int bx, by, bw, bh, shown;
static struct MsgPort *port; static struct timerequest *timer; static int running;

/* ---- which files belong to a game ---------------------------------------------- */

/* letters and digits only, in lower case and without what is in brackets */
static void make_key(char *d, const char *s, int n)
{
	int k = 0, in = 0;
	for (; n-- > 0 && *s; s++) {
		int c = *s & 255;
		if (c == '(' || c == '[') in++;
		else if (c == ')' || c == ']') { if (in) in--; }
		else if (in) continue;
		else if (c == '&') { if (k < 56) { d[k++] = 'a'; d[k++] = 'n'; d[k++] = 'd'; } }
		else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c >= 0xc0) { if (k < 59) d[k++] = c; }
		else if (c >= 'A' && c <= 'Z') { if (k < 59) d[k++] = c + 32; }
	}
	d[k] = 0;
}

static void scan(const char *inside)
{
	struct FileInfoBlock *f = AllocDosObject(DOS_FIB, NULL); BPTR l = Lock((STRPTR)path, ACCESS_READ); int n = strlen(path);
	if (f && l && Examine(l, f) && f->fib_DirEntryType > 0) while (ExNext(l, f)) {
		char *name = (char *)f->fib_FileName, *dot = strrchr(name, '.'), key[60]; struct file *e;
		if (dot && !stricmp(dot, ".info")) continue;
		if (!AddPart((STRPTR)path, (STRPTR)name, sizeof path)) continue;
		if (f->fib_DirEntryType > 0) { if (!inside && f->fib_DirEntryType == ST_USERDIR) { make_key(key, name, 999); if (key[0]) scan(key); } }
		else if ((e = malloc(sizeof *e + strlen(path) + 1))) {
			e->path = strcpy((char *)(e + 1), path);
			if (inside) strcpy(e->key, inside); else make_key(e->key, name, dot && dot > name ? dot - name : 999);
			e->next = files; files = e;
		}
		path[n] = 0;
	}
	if (l) UnLock(l);
	if (f) FreeDosObject(DOS_FIB, f);
}

/* the name of the game, or that and a number of one or two digits */
static int belongs(const char *key, const char *name)
{
	int n = strlen(name), k;
	if (!n || strncmp(key, name, n)) return 0;
	for (k = 0; key[n + k]; k++) if (k == 2 || key[n + k] < '0' || key[n + k] > '9') return 0;
	return 1;
}

/* "Klax 2" before "Klax 10" */
static int by_number(const void *a, const void *b)
{
	const char *x = ((struct pic *)a)->path, *y = ((struct pic *)b)->path; int m = strlen(x), n = strlen(y);
	return m != n ? m - n : stricmp(x, y);
}

static void drop_pics(void)
{
	int i;
	for (i = 0; i < npics; i++) if (pics[i].rgb) FreeVec(pics[i].rgb);
	memset(pics, 0, sizeof pics); npics = turn = 0;
}

/* On AGA the pixels of most screens are not square: twice as high as wide on
 * a Workbench of 640 x 256. */
static int ax = 1, ay = 1;
static void pixel_shape(void)
{
	struct DisplayInfo d; struct Screen *s = win->WScreen;
	ax = ay = 1;
	if (p96 && p96GetBitMapAttr(s->RastPort.BitMap, P96BMA_ISP96)) return;
	if (GetDisplayInfoData(NULL, (UBYTE *)&d, sizeof d, DTAG_DISP, GetVPModeID(&s->ViewPort)) >= 40 && d.Resolution.x > 0 && d.Resolution.y > 0) { ax = d.Resolution.x; ay = d.Resolution.y; }
}

/* ---- loading -------------------------------------------------------------------- */

static struct { Object *o; int w, h, depth; struct BitMap *bm; ULONG *regs; } src;

/* a line of the picture as red, green, blue */
static int read_line(int y, UBYTE *d)
{
	int x, p;
	if (!src.bm) {
		/* straight to the class: DoDTMethod() is for objects in a window */
		struct pdtBlitPixelArray m;
		m.MethodID = PDTM_READPIXELARRAY; m.pbpa_PixelData = d; m.pbpa_PixelFormat = PBPAFMT_RGB; m.pbpa_PixelArrayMod = src.w * 3;
		m.pbpa_Left = 0; m.pbpa_Top = y; m.pbpa_Width = src.w; m.pbpa_Height = 1;
		return CallHookPkt(&OCLASS(src.o)->cl_Dispatcher, src.o, &m) != 0;
	}
	/* picture.datatype before V43: bitplanes */
	for (x = 0; x < src.w; x++, d += 3) {
		int c = 0, o = y * src.bm->BytesPerRow + (x >> 3), m = 0x80 >> (x & 7);
		for (p = 0; p < src.depth; p++) if (((UBYTE *)src.bm->Planes[p])[o] & m) c |= 1 << p;
		d[0] = src.regs[c * 3] >> 24; d[1] = src.regs[c * 3 + 1] >> 24; d[2] = src.regs[c * 3 + 2] >> 24;
	}
	return 1;
}

/* Every pixel of the result is the mean of the area it covers, so the pixels
 * of the Lynx stay sharp at sizes that are not a multiple. */
static int resample(struct pic *p)
{
	const int sw = src.w, sh = src.h, dw = p->w, dh = p->h; ULONG area = (ULONG)sw * sh, *row, *sum; UBYTE *line, *out = p->rgb;
	int x, y, k, sy = -1, ok = 0;
	line = AllocVec(sw * 3 + 32, MEMF_ANY); row = AllocVec(dw * 24, MEMF_ANY);
	if (!line || !row) goto end;
	sum = row + dw * 3;
	for (y = 0; y < dh; y++) {
		ULONG from = (ULONG)y * sh, to = from + sh;
		memset(sum, 0, dw * 12);
		while (from < to) {
			int j = from / dh; ULONG edge = (ULONG)(j + 1) * dh, n = (edge < to ? edge : to) - from;
			if (j != sy) {          /* another line, first made as wide as it has to be */
				ULONG *r = row, a = 0;
				if (!read_line(sy = j, line)) goto end;
				for (x = 0; x < dw; x++, r += 3) {
					ULONG b = a + sw, r0 = 0, r1 = 0, r2 = 0;
					while (a < b) {
						int i = a / dw; ULONG e = (ULONG)(i + 1) * dw, m = (e < b ? e : b) - a; const UBYTE *s = line + i * 3;
						r0 += s[0] * m; r1 += s[1] * m; r2 += s[2] * m; a += m;
					}
					r[0] = r0; r[1] = r1; r[2] = r2;
				}
			}
			for (k = 0; k < dw * 3; k++) sum[k] += row[k] * n;
			from += n;
		}
		for (k = 0; k < dw * 3; k++) *out++ = sum[k] / area;
	}
	ok = 1;
end:
	if (line) FreeVec(line);
	if (row) FreeVec(row);
	return ok;
}

static int load(struct pic *p)
{
	struct Process *me = (struct Process *)FindTask(NULL); APTR old = me->pr_WindowPtr; struct BitMapHeader *h = 0; int ok = 0, v43;
	if (p->rgb) return 1;
	me->pr_WindowPtr = (APTR)-1;
	memset(&src, 0, sizeof src);
	src.o = NewDTObject((STRPTR)p->path, DTA_SourceType, DTST_FILE, DTA_GroupID, GID_PICTURE, PDTA_Remap, FALSE, PDTA_DestMode, PMODE_V43, TAG_DONE);
	me->pr_WindowPtr = old;
	if (!src.o) return 0;
	GetDTAttrs(src.o, PDTA_BitMapHeader, (ULONG)&h, TAG_DONE);
	if (h && h->bmh_Width && h->bmh_Height && h->bmh_Width <= 4096 && h->bmh_Height <= 4096) {
		struct Library *pd = OpenLibrary((STRPTR)"datatypes/picture.datatype", 0);
		v43 = pd && pd->lib_Version >= 43;
		if (pd) CloseLibrary(pd);
		src.w = h->bmh_Width; src.h = h->bmh_Height; src.depth = h->bmh_Depth;
		if (!v43) GetDTAttrs(src.o, PDTA_BitMap, (ULONG)&src.bm, PDTA_CRegs, (ULONG)&src.regs, TAG_DONE);
		p->w = bw; p->h = bw * src.h / src.w * ax / ay;
		if (bw * src.h < 0x10000) p->h = bw * src.h * ax / (src.w * ay);
		if (p->h > bh) { p->h = bh; p->w = bh * src.w * ay / (src.h * ax); if (p->w > bw) p->w = bw; }
		if (p->w < 1) p->w = 1;
		if (p->h < 1) p->h = 1;
		if ((v43 || (src.bm && src.regs && src.depth <= 8)) && (p->rgb = AllocVec(p->w * p->h * 3 + 32, MEMF_ANY))) {
			if (!(ok = resample(p))) { FreeVec(p->rgb); p->rgb = 0; }
		}
	}
	DisposeDTObject(src.o);
	return ok;
}

/* ---- drawing ---------------------------------------------------------------------- */

/* Screens with a palette, from the 4 colours of a plain Workbench to 256. The
 * colours of the player are not touched: the ones that are there are shared,
 * and new ones only go to pens that nobody uses. What is missing is made by
 * mixing dots. The pens are kept as long as the game is the same, so that
 * nothing flickers when the pictures take turns. */
enum { MOSTPENS = 160 };
static struct { UBYTE pen; int r, g, b; } pens[MOSTPENS]; static int npens;
static UBYTE nearest[4096];             /* 4 bits each -> which of pens[], 255: not known */

static void free_pens(void)
{
	while (npens) ReleasePen(win->WScreen->ViewPort.ColorMap, pens[--npens].pen);
	memset(nearest, 0xff, sizeof nearest);
}

static void add_pen(int c)
{
	static const struct TagItem t[] = { { OBP_Precision, PRECISION_IMAGE }, { OBP_FailIfBad, FALSE }, { TAG_DONE, 0 } };
	struct ColorMap *cm = win->WScreen->ViewPort.ColorMap; ULONG v[3]; LONG p; int i;
	if (npens >= MOSTPENS) return;
	p = ObtainBestPenA(cm, (c >> 8) * 0x11111111u, ((c >> 4) & 15) * 0x11111111u, (c & 15) * 0x11111111u, (struct TagItem *)t);
	if (p < 0) return;
	for (i = 0; i < npens; i++) if (pens[i].pen == p) { ReleasePen(cm, p); return; }
	GetRGB32(cm, p, 1, v);
	pens[npens].pen = p; pens[npens].r = v[0] >> 24; pens[npens].g = v[1] >> 24; pens[npens].b = v[2] >> 24; npens++;
}

/* pens for the colours that the picture uses most */
static void pens_for(const struct pic *p)
{
	static const UWORD always[] = { 0x000, 0xfff, 0x888, 0x444, 0xbbb, 0xf00, 0x0f0, 0x00f, 0xff0, 0x0ff, 0xf0f, 0x840 };
	static UWORD count[4096]; const UBYTE *s = p->rgb; int n = p->w * p->h, i, k, wanted = win->WScreen->RastPort.BitMap->Depth > 6 ? 64 : 24;
	memset(count, 0, sizeof count);
	for (i = 0; i < n; i++, s += 3) { UWORD *c = &count[(s[0] >> 4) << 8 | (s[1] & 0xf0) | s[2] >> 4]; if (*c < 65535) ++*c; }
	for (k = 0; k < wanted; k++) {
		int best = 0;
		for (i = 1; i < 4096; i++) if (count[i] > count[best]) best = i;
		if (!count[best]) break;
		count[best] = 0; add_pen(best);
	}
	for (i = 0; i < (int)(sizeof always / 2); i++) add_pen(always[i]);
	memset(nearest, 0xff, sizeof nearest);
}

static int near(int r, int g, int b)
{
	int c = (r >> 4) << 8 | (g & 0xf0) | b >> 4, i, best = 0, d = 0x7fffffff;
	if (nearest[c] != 255) return nearest[c];
	r = (r & 0xf0) | r >> 4; g = (g & 0xf0) | g >> 4; b = (b & 0xf0) | b >> 4;
	for (i = 0; i < npens; i++) {
		int x = r - pens[i].r, y = g - pens[i].g, z = b - pens[i].b, e = 3 * x * x + 6 * y * y + 2 * z * z;
		if (e < d) { d = e; best = i; }
	}
	return nearest[c] = best;
}

static UBYTE *to_pens(const struct pic *p, int row)
{
	UBYTE *out = AllocVec(row * p->h, MEMF_ANY); const UBYTE *s = p->rgb; int *err = AllocVec((p->w + 2) * 3 * sizeof(int), MEMF_ANY | MEMF_CLEAR), x, y, k;
	if (!out || !err) { if (out) FreeVec(out); if (err) FreeVec(err); return 0; }
	for (y = 0; y < p->h; y++) {
		int right[3] = { 0, 0, 0 }, corner[3] = { 0, 0, 0 }, *e = err + 3;      /* e: what comes from the line above */
		for (x = 0; x < p->w; x++, e += 3) {
			int v[3], q;
			for (k = 0; k < 3; k++) { v[k] = *s++ + ((right[k] + e[k]) >> 4); v[k] = v[k] < 0 ? 0 : v[k] > 255 ? 255 : v[k]; }
			q = near(v[0], v[1], v[2]);
			out[y * row + x] = pens[q].pen;
			v[0] -= pens[q].r; v[1] -= pens[q].g; v[2] -= pens[q].b;
			for (k = 0; k < 3; k++) {
				right[k] = v[k] * 7; e[k - 3] += v[k] * 3;
				e[k] = corner[k] + v[k] * 5; corner[k] = v[k];
			}
		}
	}
	FreeVec(err);
	return out;
}

static void clear(void)
{
	if (shown) EraseRect(win->RPort, bx, by, bx + bw - 1, by + bh - 1);
	shown = 0;
}

static void draw(struct pic *p)
{
	static int w, h; int x = bx + (bw - p->w) / 2, y = by + (bh - p->h) / 2; struct RastPort *r = win->RPort; struct BitMap *b = win->WScreen->RastPort.BitMap;
	if (!shown || w != p->w || h != p->h) clear();
	w = p->w; h = p->h; shown = 1;
	if (p96 && p96GetBitMapAttr(b, P96BMA_ISP96) && p96GetBitMapAttr(b, P96BMA_RGBFORMAT) != RGBFB_CLUT) {
		struct RenderInfo i;
		i.Memory = p->rgb; i.BytesPerRow = p->w * 3; i.pad = 0; i.RGBFormat = RGBFB_R8G8B8;
		p96WritePixelArray(&i, 0, 0, r, x, y, p->w, p->h);
	} else if (GfxBase->LibNode.lib_Version >= 40) {
		int row = (p->w + 31) & ~31; UBYTE *c;
		if (!p->pens) { pens_for(p); p->pens = 1; }
		if (!npens || !(c = to_pens(p, row))) return;
		WriteChunkyPixels(r, x, y, x + p->w - 1, y + p->h - 1, c, row);
		FreeVec(c);
	}
}

/* ---- taking turns -------------------------------------------------------------------- */

static void stop(void)
{
	if (!running) return;
	if (!CheckIO((struct IORequest *)timer)) AbortIO((struct IORequest *)timer);
	WaitIO((struct IORequest *)timer); running = 0;
}

static void start(ULONG micros)
{
	stop();
	timer->tr_node.io_Command = TR_ADDREQUEST; timer->tr_time.tv_secs = micros / 1000000; timer->tr_time.tv_micro = micros % 1000000;
	SendIO((struct IORequest *)timer); running = 1;
}

void shots_game(const char *name)
{
	char key[60] = ""; struct file *f;
	if (!win) return;
	if (name) make_key(key, name, 999);
	if (!strcmp(key, game)) return;
	strcpy(game, key);
	stop(); drop_pics();
	if (npens) { clear(); free_pens(); }
	for (f = files; f && npics < MOST; f = f->next) if (belongs(f->key, key)) pics[npics++].path = f->path;
	if (!npics) { clear(); return; }
	qsort(pics, npics, sizeof *pics, by_number);
	start(WAITLOAD);        /* nothing is loaded while the player runs through the list */
}

ULONG shots_signals(void) { return win && running ? 1UL << port->mp_SigBit : 0; }

void shots_tick(void)
{
	if (!win || !running || !CheckIO((struct IORequest *)timer)) return;
	WaitIO((struct IORequest *)timer); running = 0;
	while (npics) {
		if (turn >= npics) turn = 0;
		if (load(&pics[turn])) { draw(&pics[turn]); break; }
		npics--;                /* not a picture: forget it */
		memmove(&pics[turn], &pics[turn + 1], (npics - turn) * sizeof *pics); memset(&pics[npics], 0, sizeof *pics);
	}
	if (!npics) { clear(); return; }
	turn++;
	if (npics > 1) start(WAITNEXT);
}

/* ---- start and end ---------------------------------------------------------------------- */

int shots_open(struct Window *w, int x, int y, int width, int height)
{
	struct Process *me = (struct Process *)FindTask(NULL); APTR old;
	if (width < 80 || height < 51) return 0;
	win = w; bx = x; by = y; bw = width; bh = height; shown = 0; game[0] = 0; npens = 0;
	p96 = P96Base = OpenLibrary((STRPTR)"Picasso96API.library", 2);
	pixel_shape();
	old = me->pr_WindowPtr; me->pr_WindowPtr = (APTR)-1;
	strcpy(path, DRAWER); scan(0);
	me->pr_WindowPtr = old;
	if (!files) { shots_close(); return 0; }
	if ((DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39)) && (port = CreateMsgPort()) &&
	    (timer = (struct timerequest *)CreateIORequest(port, sizeof *timer)) && !OpenDevice((STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)timer, 0)) return 1;
	if (timer) { DeleteIORequest((struct IORequest *)timer); timer = 0; }
	shots_close();
	return 0;
}

void shots_close(void)
{
	struct file *f;
	if (win) {
		stop(); drop_pics(); free_pens();
		if (timer) { CloseDevice((struct IORequest *)timer); DeleteIORequest((struct IORequest *)timer); timer = 0; }
		if (port) { DeleteMsgPort(port); port = 0; }
		if (DataTypesBase) { CloseLibrary(DataTypesBase); DataTypesBase = 0; }
		if (p96) { CloseLibrary(p96); p96 = P96Base = 0; }
		win = 0;
	}
	while ((f = files)) { files = f->next; free(f); }
}
