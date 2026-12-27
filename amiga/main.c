/* main.c - Lynx060, Atari Lynx emulator for AmigaOS 3 and the 68060.
 *
 * Everything goes through the system: screens by Intuition and P96,
 * sound by audio.device, joystick by lowlevel.library. No MMU, no FPU, no
 * hardware registers, no interrupts taken over.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/audio.h>
#include <devices/timer.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/displayinfo.h>
#include <graphics/videocontrol.h>
#include <hardware/custom.h>
#include <intuition/screens.h>
#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <libraries/lowlevel.h>
#include <workbench/startup.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dosextens.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <proto/lowlevel.h>
#include <proto/timer.h>
#include <proto/Picasso96.h>
#include <clib/alib_protos.h>
#include "../src/lynx.h"
#include "window.h"
#include "ahi.h"
#include "games.h"
#include "shots.h"

#define VERSION "1.4"
const char ver[] = "$VER: Lynx060 " VERSION " (27.12.2026)";
unsigned long __stack = 65536;

struct Library *P96Base, *LowLevelBase, *AslBase, *GadToolsBase;
struct Device *TimerBase;
extern struct Custom custom;

int  vid_diff(const u32 *line, u32 *copy);
int  vid_span(const u32 *line, u32 *copy, int longs);
int  vid_diffn(const u32 *line, u32 *copy, int longs);
void vid_chunky(const u8 *line, u8 *row1, u8 *row2, const u32 *tab, int longs);
void vid_chunky16(const u8 *line, u8 *row1, u8 *row2, const u32 *hilo, int longs);
void vid_chunky3(const u8 *line, u8 *row, int pitch, const u32 *pens, int longs);
void vid_planar(const u8 *line, u8 **planes, int offset, const u32 *tab);
void vid_planar3(const u8 *line, u8 **planes, int offset, const u32 *tab, const u32 *x3);
void vid_mktab(u32 *tab, const u32 *hilo);
void vid_turn(const u8 *hi, const u8 *lo, u8 *dst, int stride);
void vid_map(const u8 *src, u8 *lo, u8 *hi, const u8 *maps);

/* ---- settings ------------------------------------------------------------ */

enum { D_AUTO, D_RTG, D_AGA, D_WINDOW, D_OVERLAY, D_CONSOLE };
#define HASWINDOW(d) ((d) >= D_WINDOW)
enum { R_AUTO, R_NO, R_LEFT, R_RIGHT };
static const UBYTE sizes[] = { 1, 2, 3, 4, 6, 8 };        /* of the window */
static struct { int display, copper, ntsc, rotate, sound, size; char game[400], drawer[256]; } cfg = { D_AUTO, 1, 0, R_AUTO, 1, 1, "" };

static void set_size(int n)
{
	for (cfg.size = 0; cfg.size < 5 && sizes[cfg.size] < n; ) cfg.size++;
}

#define PREFS "PROGDIR:Lynx060.prefs"

static void load_prefs(void)
{
	BPTR f = Open((STRPTR)PREFS, MODE_OLDFILE); char l[420]; int n;
	if (!f) return;
	while (FGets(f, (STRPTR)l, sizeof l - 1)) {
		char *v = strchr(l, '='); if (!v) continue;
		*v++ = 0; v[strcspn(v, "\n")] = 0; n = atoi(v);
		if (!strcmp(l, "DISPLAY")) cfg.display = n >= 0 && n <= D_CONSOLE ? n : D_AUTO;
		else if (!strcmp(l, "NTSC")) cfg.ntsc = n & 1; else if (!strcmp(l, "ROTATE")) cfg.rotate = n & 3;
		else if (!strcmp(l, "SOUND")) cfg.sound = n % 3; else if (!strcmp(l, "SCALE")) set_size(n);
		else if (!strcmp(l, "GAME")) strncpy(cfg.game, v, sizeof cfg.game - 1);
		else if (!strcmp(l, "DRAWER")) strncpy(cfg.drawer, v, sizeof cfg.drawer - 1);
	}
	Close(f);
}

static int save_prefs(void)
{
	BPTR f = Open((STRPTR)PREFS, MODE_NEWFILE); LONG a[7];
	if (!f) return 0;
	a[0] = cfg.display; a[1] = cfg.ntsc; a[2] = cfg.rotate; a[3] = cfg.sound; a[4] = sizes[cfg.size]; a[5] = (LONG)cfg.game; a[6] = (LONG)cfg.drawer;
	VFPrintf(f, (STRPTR)"DISPLAY=%ld\nNTSC=%ld\nROTATE=%ld\nSOUND=%ld\nSCALE=%ld\nGAME=%s\nDRAWER=%s\n", a);
	Close(f); return 1;
}

enum { A_FILE, A_BOOT, A_AGA, A_RTG, A_WINDOW, A_OVERLAY, A_CONSOLE, A_SCALE, A_PAL, A_NTSC, A_NOCOPPER, A_NOSOUND, A_PAULA, A_AHI, A_ROTATE, A_FRAMES, A_FAST, A_COUNT };
#define TEMPLATE "FILE,BOOT/K,AGA/S,RTG/S,WINDOW/S,OVERLAY/S,CONSOLE/S,SCALE/K/N,PAL/S,NTSC/S,NOCOPPER/S,NOSOUND/S,PAULA/S,AHI/S,ROTATE/K,FRAMES/K/N,FAST/S"
static LONG arg[A_COUNT];

static struct timerequest treq;
static ULONG efreq;
static ULONG tick(void) { struct EClockVal e; efreq = ReadEClock(&e); return e.ev_lo; }

static void fail(const char *s)
{
	struct EasyStruct e = { sizeof e, 0, (STRPTR)"Lynx060", (STRPTR)"%s", (STRPTR)"OK" };
	APTR a = (APTR)s;
	EasyRequestArgs(NULL, &e, NULL, &a);
}

/* ---- screen ------------------------------------------------------------ */

#define TURNW 104               /* upright: 102 pixels, padded to 13 longs */
static struct Screen *scr; static struct Window *win; static int rtg, copper, windowed, upright; /* 1 left, 2 right */
static const char *playing;      /* path of the game */
static UBYTE *blank;            /* empty pointer */
static u32 shadow[SCRH][20], shadowhi[SCRH][20]; static UBYTE hiclean[SCRH]; static int repaint = 1;
static u32 turned[SCRW][13], shown[SCRW][13];
static u32 tab[256], x3[256], hilo[32], pens4[16]; static u8 lastpal[32];
static UBYTE *planes[8]; static int rowbytes;

/* 320 x 240, or 640 x 480 for upright games, if there is such a mode. Many modern
 * cards have nothing as small as 320 x 240: then a bigger one, with the picture as big
 * as it fits, in the middle. On a wide monitor, a wide mode */
/* the size of the Workbench if it is a wide one (16:9, 16:10): then so is the monitor,
 * and it would stretch a mode of 4:3 */
static int wide_monitor(int *w, int *h)
{
	struct Screen *s = LockPubScreen((STRPTR)"Workbench"); ULONG id;
	if (!s) return 0;
	*w = s->Width; *h = s->Height;          /* it can be bigger than what is seen */
	if (p96GetBitMapAttr(s->RastPort.BitMap, P96BMA_ISP96) && (id = GetVPModeID(&s->ViewPort)) != INVALID_ID) {
		int x = p96GetModeIDAttr(id, P96IDA_WIDTH), y = p96GetModeIDAttr(id, P96IDA_HEIGHT);
		if (x >= 320 && y >= 200) *w = x, *h = y;
	}
	UnlockPubScreen(NULL, s);
	return *w * 10 >= *h * 15;
}
/* the sizes to try, in order; *wides: how many of them, from `first', have to be wide.
 * Of the Workbench no more than 1200 lines: the picture has a limit */
static int card_sizes(UWORD size[][2], int small, int *first, int *wides)
{
	static const UWORD normal[][2] = { {640,480}, {800,600}, {1024,768}, {1280,1024}, {1920,1080} }; int n = 0, i, w, h;
	if (small) size[n][0] = 320, size[n++][1] = 240;
	*first = n;
	if (wide_monitor(&w, &h)) {
		if (h <= 1200) size[n][0] = w, size[n++][1] = h;
		size[n][0] = 1280; size[n++][1] = 720; size[n][0] = 1920; size[n++][1] = 1080;
	}
	*wides = n - *first;
	for (i = 0; i < 5; i++) size[n][0] = normal[i][0], size[n++][1] = normal[i][1];
	return n;
}
static int pixel, offset_x, offset_y;   /* pixel: how big is one of the Lynx, normally 2, or 3 upright */
static int open_rtg(void)
{
	static UWORD size[10][2]; int count, first, wides, normal = upright ? 3 : 2, pw = upright ? SCRH : SCRW, ph = upright ? SCRW : SCRH;
	ULONG id, best = INVALID_ID; int from = 0, i, z, mw, mh, w = 0, h = 0;
	if (!(P96Base = OpenLibrary((STRPTR)"Picasso96API.library", 2))) return 0;
	pixel = normal; count = card_sizes(size, !upright && !(arg[A_SCALE] && *(LONG *)arg[A_SCALE] > 2), &first, &wides);
	/* upright: a card with 320 x 240 is one for a real Amiga, that would be too slow for more */
	if (upright && (id = p96BestModeIDTags(P96BIDTAG_NominalWidth, 320, P96BIDTAG_NominalHeight, 240, P96BIDTAG_Depth, 8, P96BIDTAG_FormatsAllowed, RGBFF_CLUT, TAG_DONE)) != INVALID_ID
		&& p96GetModeIDAttr(id, P96IDA_WIDTH) <= 400 && p96GetModeIDAttr(id, P96IDA_HEIGHT) <= 300) from = wides;
	for (i = from; i < count; i++) {
		id = p96BestModeIDTags(P96BIDTAG_NominalWidth, size[i][0], P96BIDTAG_NominalHeight, size[i][1], P96BIDTAG_Depth, 8,
			P96BIDTAG_FormatsAllowed, RGBFF_CLUT, TAG_DONE);
		if (id == INVALID_ID) continue;
		mw = p96GetModeIDAttr(id, P96IDA_WIDTH); mh = p96GetModeIDAttr(id, P96IDA_HEIGHT);
		if (i < first && (mw < 320 || mh < 240)) mw = 320, mh = 240;     /* it doesn't say: as asked */
		z = mw / pw < mh / ph ? mw / pw : mh / ph; if (z > 8) z = 8;
		if (z < normal) continue;
		if (i >= first && i < first + wides && mw * 10 < mh * 15) continue;
		if (i < first) { if (mw <= 400 && mh <= 300) { best = id; w = mw; h = mh; break; } continue; }
		if (best == INVALID_ID) best = id, w = mw, h = mh;      /* if there is nothing better */
		if (z > 3 || upright) { best = id; w = mw; h = mh; pixel = z; break; }
	}
	if (best == INVALID_ID) return 0;
	scr = OpenScreenTags(NULL, SA_DisplayID, best, SA_Width, w, SA_Height, h, SA_Depth, 8,
		SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"Lynx060", TAG_DONE);
	if (!scr) return 0;
	if (!p96GetBitMapAttr(scr->RastPort.BitMap, P96BMA_ISP96)) { CloseScreen(scr); scr = 0; return 0; }
	offset_x = (w - pw * pixel) / 2 & ~3; offset_y = (h - ph * pixel) / 2;
	return rtg = 1;
}

/* n longs of a line, with big pixels. pens: the 16 colours of the line. The memory of
 * the card is only written */
static const u8 same[16] = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
static void zoom_line(const u8 *src, u8 *dst, int pitch, const u8 *pens, int n)
{
	int bytes = n * 4, i, k; static u32 line[SCRW * 8 / 4]; u8 *o = (u8 *)line; u32 col[16];
	for (i = 0; i < 16; i++) col[i] = pens[i] * 0x01010101u;
	if (pixel == 4) {
		u32 *a = (u32 *)dst, *b = (u32 *)(dst + pitch), *c = (u32 *)(dst + 2 * pitch), *d = (u32 *)(dst + 3 * pitch);
		while (bytes--) {
			u32 v = *src++, l = col[v >> 4], r = col[v & 15];
			*a++ = l; *a++ = r; *b++ = l; *b++ = r; *c++ = l; *c++ = r; *d++ = l; *d++ = r;
		}
		return;
	}
	if (pixel == 8) { u32 *a = line; for (i = 0; i < bytes; i++) { u32 l = col[src[i] >> 4], r = col[src[i] & 15]; *a++ = l; *a++ = l; *a++ = r; *a++ = r; } }
	else for (i = 0; i < bytes; i++) { int l = pens[src[i] >> 4], r = pens[src[i] & 15]; for (k = 0; k < pixel; k++) *o++ = l; for (k = 0; k < pixel; k++) *o++ = r; }
	for (k = 0; k < pixel; k++) { u32 *a = (u32 *)(dst + k * pitch), *b = line; for (i = bytes * pixel / 2; i > 0; i--) *a++ = *b++; }
}

/* BPL1MOD in the display instructions made by MakeVPort() */
static int system_modulo(int *mod)
{
	struct CopList *c = scr->ViewPort.DspIns; struct CopIns *i; int n;
	if (!c || !(i = c->CopIns)) return 0;
	for (n = c->Count > 0 ? c->Count : c->MaxCount; n > 0; n--, i++)
		if ((i->OpCode & 3) == COPPER_MOVE && (i->u3.u4.u1.DestAddr & 0x1fe) == 0x108) { *mod = i->u3.u4.u2.DestData; return 1; }
	return 0;
}

/* Display lines that repeat the row before, by going back with the modulo.
 * How many bytes the display really fetches per line depends on the mode and
 * the chipset, so start from the modulo that the system worked out. */
static int repeat_rows(int height)
{
	struct UCopList *u; int y, mod, old = 0x10000;
	if (!system_modulo(&mod) || !(u = AllocMem(sizeof *u, MEMF_PUBLIC | MEMF_CLEAR))) return 0;
	CINIT(u, height * 3 + 8);
	for (y = 0; y < height; y++) {
		int again = upright ? y % 3 == 0 : !(y & 1), m = again ? mod - rowbytes : mod;
		if (m == old) continue;
		CWAIT(u, y, 0);
		CMOVE(u, custom.bpl1mod, m);
		CMOVE(u, custom.bpl2mod, m);
		old = m;
	}
	CEND(u);
	Forbid(); scr->ViewPort.UCopIns = u; Permit();
	RethinkDisplay();
	return 1;
}

static int open_aga(void)
{
	static struct TagItem border[] = { { VTAG_BORDERBLANK_SET, TRUE }, { TAG_DONE, 0 } };
	ULONG key = upright ? HIRES_KEY : LORES_KEY, id = (cfg.ntsc ? NTSC_MONITOR_ID : PAL_MONITOR_ID) | key;
	int i, k, top = 0, w = upright ? 640 : 320, h = upright ? 240 : 204;
	struct Rectangle clip; struct DisplayInfo di;
	if (ModeNotAvailable(id)) id = (cfg.ntsc ? PAL_MONITOR_ID : NTSC_MONITOR_ID) | key;
	if (ModeNotAvailable(id)) id = key;
	if (GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof di, DTAG_DISP, id) && (di.PropertyFlags & DIPF_IS_PAL)) top = (256 - h) / 2;
	clip.MinX = 0; clip.MinY = 0; clip.MaxX = w - 1; clip.MaxY = h - 1;
	/* upright: a fifth one for the black at the sides. Otherwise
	 * eight planes: the second four only get something to draw in lines with
	 * colours of their own */
	scr = OpenScreenTags(NULL, SA_DisplayID, id, SA_DClip, (ULONG)&clip, SA_Width, w, SA_Height, h, SA_Top, top, SA_Depth, upright ? 5 : 8, SA_VideoControl, (ULONG)border,
		SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"Lynx060", TAG_DONE);
	if (!scr) return 0;
	for (i = 0; i < (upright ? 4 : 8); i++) planes[i] = scr->RastPort.BitMap->Planes[i];
	rowbytes = scr->RastPort.BitMap->BytesPerRow;
	copper = cfg.copper && repeat_rows(h);
	/* the two pixels of a byte: a nibble for each plane with both doubled, or
	 * just two bits if vid_planar3() is going to make them three */
	for (i = 0; i < 256; i++) {
		u32 a = 0, t = 0;
		for (k = 3; k >= 0; k--) a = (a << 8) | (((i >> (4 + k)) & 1) * (upright ? 2 : 12)) | (((i >> k) & 1) * (upright ? 1 : 3));
		for (k = 7; k >= 0; k--) t = (t << 3) | (((i >> k) & 1) * 7);
		tab[i] = a; x3[i] = t;
	}
	return 1;
}

static void close_display(void)
{
	if (windowed) { ww_close(); win = 0; windowed = 0; }
	if (win) { ClearPointer(win); CloseWindow(win); win = 0; }
	if (scr) { CloseScreen(scr); scr = 0; }
	if (blank) { FreeVec(blank); blank = 0; }
	if (P96Base) { CloseLibrary(P96Base); P96Base = 0; }
}

#define WINDOWIDCMP (IDCMP_RAWKEY | IDCMP_INACTIVEWINDOW | IDCMP_ACTIVEWINDOW)

static int open_window(void)
{
	static char title[80];
	P96Base = OpenLibrary((STRPTR)"Picasso96API.library", 2);
	sprintf(title, "Lynx060 - %.60s", (char *)FilePart((STRPTR)playing));
	win = ww_open(upright ? SCRH : SCRW, upright ? SCRW : SCRH, sizes[cfg.size], cfg.display == D_OVERLAY ? WW_OVERLAY : cfg.display == D_CONSOLE ? WW_CONSOLE : WW_PLAIN, upright, WINDOWIDCMP | IDCMP_CLOSEWINDOW, title);
	return windowed = win != 0;
}

/* what is left at the sides of an upright screen, black whatever the game
 * has as colour 0 */
static void black_bars(void)
{
	struct RastPort *r = win->RPort; int pen = rtg ? 255 : 16;
	if (!rtg && !upright) return;
	SetRGB32(&scr->ViewPort, pen, 0, 0, 0);
	SetAPen(r, pen); RectFill(r, 0, 0, scr->Width - 1, scr->Height - 1);
	if (!rtg) { SetAPen(r, 0); RectFill(r, 160, 0, 160 + 3 * SCRH - 1, scr->Height - 1); }
}

static UBYTE penof[4096]; static int npens;

static int open_display(void)
{
	int i;
	rtg = copper = 0; repaint = 1; npens = 16; memset(penof, 0, sizeof penof); memset(hiclean, 1, sizeof hiclean); memset(turned, 0, sizeof turned);
	if (HASWINDOW(cfg.display)) return open_window();
	if (cfg.display == D_AGA || !open_rtg()) {
		if (P96Base) { CloseLibrary(P96Base); P96Base = 0; }
		if (cfg.display == D_RTG || !open_aga()) return 0;
	}
	if (rtg) for (i = 0; i < 16; i++) { hilo[i] = i * 0x01010000u; hilo[16 + i] = i * 0x0101u; pens4[i] = i * 0x01010101u; }
	if (rtg) vid_mktab(tab, hilo);
	win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 0, WA_Width, scr->Width, WA_Height, scr->Height,
		WA_Backdrop, TRUE, WA_Borderless, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE,
		WA_ReportMouse, FALSE, WA_IDCMP, WINDOWIDCMP, TAG_DONE);
	if (!win) return 0;
	black_bars();
	if ((blank = AllocVec(16, MEMF_CHIP | MEMF_CLEAR))) SetPointer(win, (UWORD *)blank, 1, 16, 0, 0);
	return 1;
}

static u32 rgb32(int v) { return v * 0x11111111u; }

/* The first 16 pens are the 16 entries of the palette at the top of the
 * frame. Colours that show up further down get a pen each, from 16 up. */
static int pen_for(int c)       /* c = green << 8 | blue << 4 | red */
{
	if (!penof[c]) {
		if (npens > 254) { npens = 16; memset(penof, 0, sizeof penof); repaint = 1; }
		penof[c] = npens;
		SetRGB32(&scr->ViewPort, npens++, rgb32(c & 15), rgb32(c >> 8), rgb32((c >> 4) & 15));
	}
	return penof[c];
}

static void load_palette(const u8 *p)
{
	ULONG t[16 * 3 + 2]; int i;
	if (!repaint && !memcmp(p, lastpal, 32)) return;
	memcpy(lastpal, p, 32);
	t[0] = 16 << 16;
	for (i = 0; i < 16; i++) { t[1 + i * 3] = rgb32(p[16 + i] & 15); t[2 + i * 3] = rgb32(p[i] & 15); t[3 + i * 3] = rgb32(p[16 + i] >> 4); }
	t[49] = 0;
	LoadRGB32(&scr->ViewPort, t);
}

/* pens of each line: a set of 16 for every group of lines */
static union { u8 b[16]; u32 l[4]; } sets[SCRH]; static u8 plain[SCRH], setof[SCRH]; static int split;

static void line_pens(void)
{
	int k = 0, y, i, n = -1; u8 pal[32];
	split = 0;
	while (k < L.nplog && !L.plog[k].line) { L.pal0[L.plog[k].reg] = L.plog[k].val; k++; } /* before the first line */
	if (k == L.nplog) return;
	memcpy(pal, L.pal0, 32);
	for (y = 0; y < SCRH; y++) {
		int ch = !y;
		while (k < L.nplog && L.plog[k].line <= y) { pal[L.plog[k].reg] = L.plog[k].val; k++; ch = 1; }
		if (ch) {
			n++; plain[n] = 1;
			for (i = 0; i < 16; i++) {
				if (pal[i] == L.pal0[i] && pal[16 + i] == L.pal0[16 + i]) sets[n].b[i] = i;
				else { sets[n].b[i] = pen_for(((pal[i] & 15) << 8) | pal[16 + i]); plain[n] = 0; split = 1; }
			}
		}
		setof[y] = n;
	}
}

static ULONG drawn, lines;

static const u8 *line_at(int y)
{
	static u8 rev[80] __attribute__((aligned(4)));
	const u8 *s; int i;
	if (!(L.dispctl & 2)) return L.ram + (u16)((L.dispcur & 0xfffc) + y * 80);
	/* upside down: the last pixel first */
	s = L.ram + (u16)((L.dispcur & 0xfffc) + 3 - y * 80);
	for (i = 0; i < 80; i++) { u8 v = *s--; rev[i] = (v << 4) | (v >> 4); }
	return rev;
}

/* The console held upright: 102 x 160, three for two in height on the AGA
 * screen and three times as big on the graphics card. */
static int turn_lines(void)
{
	int y, any = repaint;
	for (y = 0; y < SCRH; y += 2) {
		int a = vid_diff((const u32 *)line_at(y), shadow[y]), b = vid_diff((const u32 *)line_at(y + 1), shadow[y + 1]);
		if (!(a | b | repaint)) continue;
		any = 1;
		if (upright == 1) vid_turn((u8 *)shadow[y + 1], (u8 *)shadow[y], (u8 *)turned[0] + (100 - y) / 2, 52);
		else vid_turn((u8 *)shadow[y], (u8 *)shadow[y + 1], (u8 *)turned[SCRW - 1] + y / 2, -52);
	}
	return any;
}

static void show_upright(u8 *mem, int pitch)
{
	int r;
	if (!turn_lines()) return;
	for (r = 0; r < SCRW; r++) {
		int sp = vid_span(turned[r], shown[r], 13), f, n;
		if (repaint) sp = 13;
		if (!sp) continue;
		f = sp >> 16; n = sp & 0xffff;
		lines++;
		if (rtg) {
			u8 *d = mem + pixel * r * pitch; int i, k;
			if (pixel != 3) {
				zoom_line((u8 *)(turned[r] + f), d + 8 * pixel * f, pitch, same, n);
				if (f + n == 13) for (d += pixel * SCRH, i = 0; i < pixel; i++, d += pitch) memset(d, 255, 2 * pixel);
				continue;
			}
			vid_chunky3((u8 *)(turned[r] + f), d + 24 * f, pitch, pens4, n);
			if (f + n == 13) for (d += 3 * SCRH, i = 0; i < 3; i++, d += pitch) for (k = 0; k < 6; k += 2) *(u16 *)(d + k) = 0xffff;   /* the padding */
		}
		else if (copper) vid_planar3((u8 *)turned[r], planes, r * rowbytes + 20, tab, x3);
		else {
			int d = r / 2 * 3 + (r & 1) * 2;
			vid_planar3((u8 *)turned[r], planes, d * rowbytes + 20, tab, x3);
			if (!(r & 1)) vid_planar3((u8 *)turned[r], planes, (d + 1) * rowbytes + 20, tab, x3);
		}
	}
}

static void put_planar(const u8 *s, u8 **p, int y)
{
	lines++;
	if (copper) vid_planar(s, p, y * rowbytes, tab);
	else { vid_planar(s, p, 2 * y * rowbytes, tab); vid_planar(s, p, (2 * y + 1) * rowbytes, tab); }
}

static void show_window(void)
{
	static u16 linecol[SCRH][16] __attribute__((aligned(4))); u16 c[16] __attribute__((aligned(4))); int y, i, k = 0, all, new;
	if (!(all = ww_begin())) return;
	if (all == 2) repaint = 1;
	for (i = 0; i < 16; i++) c[i] = (L.pal0[i] & 15) << 8 | L.pal0[16 + i];
	if (upright) {
		if (memcmp(c, linecol[0], sizeof c)) { memcpy(linecol[0], c, sizeof c); repaint = 1; }
		if (turn_lines()) for (ww_colours(c), y = 0; y < SCRW; y++) {
			int sp = vid_span(turned[y], shown[y], 13), f;
			if (repaint) sp = 13;
			if (!sp) continue;
			f = sp >> 16; lines++;
			ww_line(y, (u8 *)(turned[y] + f), f, sp & 0xffff);
		}
	} else for (new = 1, y = 0; y < SCRH; y++) {
		const u8 *src = line_at(y); int sp = vid_span((const u32 *)src, shadow[y], 20), f;
		while (k < L.nplog && L.plog[k].line <= y) {
			int g = L.plog[k].reg, v = L.plog[k].val; k++; new = 1;
			if (g < 16) c[g] = (c[g] & 0xff) | (v & 15) << 8; else c[g - 16] = (c[g - 16] & 0xf00) | v;
		}
		if (vid_diffn((u32 *)c, (u32 *)linecol[y], 8) || repaint) sp = 20;
		if (!sp) continue;
		if (new) { ww_colours(c); new = 0; }
		f = sp >> 16; lines++;
		ww_line(y, src + 4 * f, f, sp & 0xffff);
	}
	ww_end();
	repaint = 0;
}

static void show(void)
{
	static u32 lo[20], hi[20]; static u8 maps[64], linepens[SCRH][16];
	u8 *mem = 0; int pitch = 0, y, i, last = -1; LONG lock = 0; struct RenderInfo ri;
	if (!(L.dispctl & 1)) return;
	drawn++;
	lynx_ram_view();
	if (windowed) { show_window(); lynx_cpu_view(); return; }
	split = 0;
	if (L.nplog && !upright) line_pens();
	load_palette(L.pal0);
	if (rtg) {
		lock = p96LockBitMap(scr->RastPort.BitMap, (UBYTE *)&ri, sizeof ri);
		if (!lock) { lynx_cpu_view(); return; }
		pitch = ri.BytesPerRow; mem = (u8 *)ri.Memory + offset_y * pitch + offset_x;
	}
	if (upright) show_upright(mem, pitch);
	else for (y = 0; y < SCRH; y++) {
		const u8 *src = line_at(y); int n = split ? setof[y] : 0, own = split && !plain[n];
		if (rtg) {
			u8 *r = mem + pixel * y * pitch; int sp = vid_span((const u32 *)src, shadow[y], 20), f;
			if (repaint) sp = 20;
			if (own) { if (vid_diffn(sets[n].l, (u32 *)linepens[y], 4)) sp = 20; }
			else if (!hiclean[y]) { sp = 20; memset(linepens[y], 0, 16); }
			hiclean[y] = !own;
			if (!sp) continue;
			f = sp >> 16; sp &= 0xffff;     /* only the part that changed */
			src += 4 * f; r += 8 * pixel * f;
			lines++;
			if (pixel != 2) { zoom_line(src, r, pitch, own ? sets[n].b : same, sp); continue; }
			if (!own) { vid_chunky(src, r, r + pitch, tab, sp); continue; }
			if (n != last) { last = n; for (i = 0; i < 16; i++) { hilo[i] = sets[n].b[i] * 0x01010000u; hilo[16 + i] = sets[n].b[i] * 0x0101u; } }
			vid_chunky16(src, r, r + pitch, hilo, sp);
			continue;
		}
		if (own) {
			if (n != last) {
				last = n;
				for (i = 0; i < 16; i++) { int p = sets[n].b[i]; maps[i] = p << 4; maps[16 + i] = p & 15; maps[32 + i] = p & 0xf0; maps[48 + i] = p >> 4; }
			}
			vid_map(src, (u8 *)lo, (u8 *)hi, maps);
			src = (const u8 *)lo;
			if (vid_diff(hi, shadowhi[y]) || repaint) put_planar((u8 *)hi, planes + 4, y);
			hiclean[y] = 0;
		} else if (!hiclean[y] || repaint) {
			memset(shadowhi[y], 0, 80); put_planar((u8 *)shadowhi[y], planes + 4, y); hiclean[y] = 1;
		}
		if (vid_diff((const u32 *)src, shadow[y]) || repaint) put_planar(src, planes, y);
	}
	if (lock) p96UnlockBitMap(scr->RastPort.BitMap, lock);
	repaint = 0;
	lynx_cpu_view();
}

/* ---- sound --------------------------------------------------------------------
 *
 * Paula: one voice for each Lynx channel, through audio.device.
 * AHI: the four mixed here, see ahi.c.
 * Both with a queue of blocks as long as a frame. Waiting for the oldest
 * one is what keeps the emulation at the right speed. */

#define PERIOD 161              /* Paula: 22 kHz */
#define BLOCK 368               /* samples per request, one 60th of a second */
#define NBLOCK 4
enum { S_OFF, S_PAULA, S_AHI };
static const UBYTE voice[4] = { 0, 1, 2, 3 };
static struct MsgPort *aport; static struct IORequest *aio[NBLOCK][4]; static BYTE *abuf[NBLOCK][4];
static int audio, ablock, afill; static UBYTE busy[NBLOCK]; static ULONG clockrate, underruns;

static int block_left(int b)
{
	int i, n = 0;
	if (busy[b]) for (i = 0; i < 4; i++) if (!CheckIO(aio[b][i])) n++;
	return n;
}

static void close_audio(void)
{
	int b, i, k, n = 0;
	if (audio == S_AHI) ahi_close();
	if (audio == S_PAULA) {
		/* Let them play out, a few hundredths of a second. Aborting a
		 * request starts the next one, and audio.device can lose one
		 * that is aborted right then; so only as a last resort, and
		 * from the end of the queue. */
		for (k = 0; k < 15; k++) {
			for (n = b = 0; b < NBLOCK; b++) n += block_left(b);
			if (!n) break;
			Delay(1);
		}
		for (k = 1; k <= NBLOCK; k++) {
			b = (ablock + NBLOCK - k) % NBLOCK;
			if (busy[b]) for (i = 0; i < 4; i++) {
				if (n && !CheckIO(aio[b][i])) AbortIO(aio[b][i]);
				WaitIO(aio[b][i]);
			}
		}
		CloseDevice(aio[0][0]);
	}
	for (b = 0; b < NBLOCK; b++) for (i = 0; i < 4; i++) {
		if (aio[b][i]) DeleteIORequest(aio[b][i]);
		if (abuf[b][i]) FreeVec(abuf[b][i]);
	}
	if (aport) DeleteMsgPort(aport);
	audio = 0; aport = 0; ablock = afill = 0; memset(busy, 0, sizeof busy); memset(aio, 0, sizeof aio); memset(abuf, 0, sizeof abuf);
}

static int open_audio(void)
{
	static UBYTE all[1] = { 15 }; struct IOAudio *a; int b, i;
	if (cfg.sound == S_AHI) return ahi_open() ? audio = S_AHI : 0;
	if (!(aport = CreateMsgPort())) return 0;
	for (b = 0; b < NBLOCK; b++) for (i = 0; i < 4; i++) {
		if (!(aio[b][i] = CreateIORequest(aport, sizeof(struct IOAudio)))) return 0;
		if (!(abuf[b][i] = AllocVec(BLOCK, MEMF_CHIP | MEMF_CLEAR))) return 0;
	}
	a = (struct IOAudio *)aio[0][0];
	a->ioa_Request.io_Message.mn_Node.ln_Pri = 100;
	a->ioa_Data = all; a->ioa_Length = 1;
	if (OpenDevice((STRPTR)"audio.device", 0, aio[0][0], 0)) return 0;
	audio = S_PAULA;
	for (b = NBLOCK - 1; b >= 0; b--) for (i = 3; i >= 0; i--) {
		*(struct IOAudio *)aio[b][i] = *a;
		aio[b][i]->io_Unit = (struct Unit *)(1 << voice[i]);
	}
	return 1;
}

/* Volume of Lynx channel i. Paula voices have a fixed side, so a channel that
 * the game moves to the other one is still heard. */
static int volume(int i)
{
	int l = 15, r = 15;
	if (L.mpan & (0x10 << i)) l = L.atten[i] >> 4;
	if (L.mpan & (1 << i)) r = L.atten[i] & 15;
	if (L.mstereo & (0x10 << i)) l = 0;
	if (L.mstereo & (1 << i)) r = 0;
	if (r > l) l = r;
	return (l * 64 + 7) / 15;
}

static void wait_block(int b)
{
	int i;
	if (!busy[b]) return;
	for (i = 0; i < 4; i++) WaitIO(aio[b][i]);
	busy[b] = 0;
}

static int queued(void)
{
	int b, n = 0;
	if (audio == S_AHI) return ahi_waiting();
	for (b = 0; b < NBLOCK; b++) if (busy[b]) { if (CheckIO(aio[b][4 - 1])) wait_block(b); else n++; }
	return n;
}

/* The volume of each side for the four channels, both in one long: a single
 * multiplication gives left << 16 + right. */
static void mix(int from, LONG *d, int n)
{
	const signed char *s0 = (signed char *)L.aud_buf[0] + from, *s1 = (signed char *)L.aud_buf[1] + from,
		*s2 = (signed char *)L.aud_buf[2] + from, *s3 = (signed char *)L.aud_buf[3] + from;
	LONG m[4], m0, m1, m2, m3; int i;
	for (i = 0; i < 4; i++) {
		int l = 15, r = 15;
		if (L.mpan & (0x10 << i)) l = L.atten[i] >> 4;
		if (L.mpan & (1 << i)) r = L.atten[i] & 15;
		if (L.mstereo & (0x10 << i)) l = 0;
		if (L.mstereo & (1 << i)) r = 0;
		m[i] = (l << 18) + (r << 2);
	}
	m0 = m[0]; m1 = m[1]; m2 = m[2]; m3 = m[3];
	while (n--) *d++ = *s0++ * m0 + *s1++ * m1 + *s2++ * m2 + *s3++ * m3;
}

static void play_ahi(void)
{
	static LONG *to; int done = 0;
	while (done < L.aud_pos) {
		int n = AHIBLOCK - afill;
		if (n > L.aud_pos - done) n = L.aud_pos - done;
		if (!afill) to = ahi_block();           /* this is what keeps the pace */
		mix(done, to + afill, n);
		afill += n; done += n;
		if (afill == AHIBLOCK) { ahi_send(); afill = 0; }
	}
	underruns = ahi_silent;
}

static void play(void)
{
	int done = 0, i;
	while (done < L.aud_pos) {
		int n = BLOCK - afill;
		if (n > L.aud_pos - done) n = L.aud_pos - done;
		if (!afill) wait_block(ablock);         /* this is what keeps the pace */
		for (i = 0; i < 4; i++) CopyMem(L.aud_buf[i] + done, abuf[ablock][i] + afill, n);
		afill += n; done += n;
		if (afill < BLOCK) continue;
		if (!queued()) underruns++;
		for (i = 0; i < 4; i++) {
			struct IOAudio *a = (struct IOAudio *)aio[ablock][i];
			a->ioa_Request.io_Command = CMD_WRITE; a->ioa_Request.io_Flags = ADIOF_PERVOL;
			a->ioa_Data = (UBYTE *)abuf[ablock][i]; a->ioa_Length = BLOCK;
			a->ioa_Period = PERIOD; a->ioa_Volume = volume(i); a->ioa_Cycles = 1;
			BeginIO((struct IORequest *)a);
		}
		busy[ablock] = 1; ablock = (ablock + 1) % NBLOCK; afill = 0;
	}
}

/* ---- controls ---------------------------------------------------------------- */

static u8 keys, held[8]; static int quit, paused, speed;

static void key(int c, int down)
{
	static const u8 map[][2] = { { 0x4c, JOY_UP }, { 0x4d, JOY_DOWN }, { 0x4e, JOY_RIGHT }, { 0x4f, JOY_LEFT },
		{ 0x31, JOY_A }, { 0x32, JOY_B }, { 0x40, JOY_A }, { 0x63, JOY_A }, { 0x64, JOY_B }, { 0x50, JOY_OPT1 }, { 0x51, JOY_OPT2 } };
	unsigned i, k;
	/* Some keyboard adapters send press and release at once: a key counts
	 * for some frames at least, or the game would not see it. */
	for (i = 0; i < sizeof map / 2; i++) if (map[i][0] == c) {
		if (!down) { keys &= ~map[i][1]; continue; }
		keys |= map[i][1];
		for (k = 0; k < 8; k++) if (map[i][1] >> k & 1) held[k] = 3;
	}
	if (c == 0x19) { if (down) L.switches |= 1; else L.switches &= ~1; }   /* P: the Lynx' own pause */
	if (!down) return;
	if (c == 0x45) quit = 1;
	if (c == 0x54) lynx_reset();                                            /* F5 */
	if (c == 0x58) speed = !speed;                                          /* F9 */
}

/* what the player sees as up is another direction for an upright Lynx */
static u8 turn_joy(u8 j)
{
	u8 r = j & 15;
	if (upright == 1) {
		if (j & JOY_DOWN) r |= JOY_RIGHT;
		if (j & JOY_UP) r |= JOY_LEFT;
		if (j & JOY_RIGHT) r |= JOY_UP;
		if (j & JOY_LEFT) r |= JOY_DOWN;
	} else {
		if (j & JOY_DOWN) r |= JOY_LEFT;
		if (j & JOY_UP) r |= JOY_RIGHT;
		if (j & JOY_RIGHT) r |= JOY_DOWN;
		if (j & JOY_LEFT) r |= JOY_UP;
	}
	return r;
}

static void input(void)
{
	struct IntuiMessage *m; u8 j; int k;
	while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
		ULONG cl = m->Class, secs = m->Seconds, mics = m->Micros; int c = m->Code, x = m->MouseX, y = m->MouseY;
		ReplyMsg((struct Message *)m);
		if (cl == IDCMP_RAWKEY) key(c & 0x7f, !(c & 0x80));
		else if (cl == IDCMP_CLOSEWINDOW) quit = 1;
		else if (cl == IDCMP_REFRESHWINDOW) ww_refresh();
		else if (cl == IDCMP_MOUSEBUTTONS) { if (ww_button(c, x, y, secs, mics)) quit = 1; }
		else if (cl == IDCMP_INACTIVEWINDOW) { paused = !windowed; keys = 0; memset(held, 0, sizeof held); }
		else if (cl == IDCMP_ACTIVEWINDOW) { paused = 0; if (!windowed) repaint = 1; }
	}
	j = keys;
	for (k = 0; k < 8; k++) if (held[k]) { held[k]--; j |= 1 << k; }
	if (LowLevelBase) {
		ULONG p = ReadJoyPort(1);
		if ((p & JP_TYPE_MASK) == JP_TYPE_JOYSTK || (p & JP_TYPE_MASK) == JP_TYPE_GAMECTLR) {
			if (p & JPF_JOY_UP) j |= JOY_UP;
			if (p & JPF_JOY_DOWN) j |= JOY_DOWN;
			if (p & JPF_JOY_LEFT) j |= JOY_LEFT;
			if (p & JPF_JOY_RIGHT) j |= JOY_RIGHT;
			if (p & JPF_BUTTON_RED) j |= JOY_A;
			if (p & JPF_BUTTON_BLUE) j |= JOY_B;
			if (p & JPF_BUTTON_GREEN) j |= JOY_OPT1;
			if (p & JPF_BUTTON_YELLOW) j |= JOY_OPT2;
		}
	}
	L.joy = upright ? turn_joy(j) : j;
}

/* ---- a game ------------------------------------------------------------------------ */

static UBYTE *load(const char *n, ULONG *z)
{
	BPTR f = Open((STRPTR)n, MODE_OLDFILE); UBYTE *p = 0; LONG s;
	if (!f) return 0;
	Seek(f, 0, OFFSET_END); s = Seek(f, 0, OFFSET_BEGINNING);
	if (s > 0 && s <= 1024 * 1024 && (p = malloc(s)) && Read(f, p, s) != s) { free(p); p = 0; }
	Close(f); *z = s; return p;
}

/* Files that a program for the GameDrive reads. They stay in memory until the
 * end of the game, so nothing waits for the disk; the one with the name of the
 * game is read before it starts. */
static struct { char name[108]; UBYTE *data; ULONG size; } sd[4]; static int nsd; static char sdmissing[160];

static const u8 *sd_file(const char *name, u32 *size)
{
	struct Process *me = (struct Process *)FindTask(NULL); APTR w = me->pr_WindowPtr;
	static char full[420]; int i, n; BPTR f; LONG s;
	for (i = 0; i < 4; i++) if (sd[i].data && !stricmp(sd[i].name, name)) { *size = sd[i].size; return sd[i].data; }
	if (strlen(name) >= sizeof sd[0].name) return 0;
	n = (char *)PathPart((STRPTR)playing) - playing;
	if (n >= (int)sizeof full) return 0;
	memcpy(full, playing, n); full[n] = 0;
	if (!AddPart((STRPTR)full, (STRPTR)name, sizeof full)) return 0;
	me->pr_WindowPtr = (APTR)-1; f = Open((STRPTR)full, MODE_OLDFILE); me->pr_WindowPtr = w;
	if (!f) { sprintf(sdmissing, "The program wanted a file that is not next to it:\n%s", name); return 0; }
	i = nsd; nsd = (nsd + 1) & 3;           /* the oldest one makes room */
	if (sd[i].data) { FreeVec(sd[i].data); sd[i].data = 0; }
	Seek(f, 0, OFFSET_END); s = Seek(f, 0, OFFSET_BEGINNING);
	if (s > 0 && (sd[i].data = AllocVec(s, MEMF_ANY))) {
		if (Read(f, sd[i].data, s) != s) { FreeVec(sd[i].data); sd[i].data = 0; }
	} else if (s > 0) sprintf(sdmissing, "Not enough memory for %s:\nit needs %ld KB in one piece.", name, (LONG)(s + 1023) / 1024);
	Close(f);
	if (!sd[i].data) return 0;
	strcpy(sd[i].name, name); sd[i].size = s;
	*size = s; return sd[i].data;
}

static void sd_start(void)
{
	char n[108]; int k; u32 size;
	sdmissing[0] = 0; lynx_file = sd_file;
	if (!L.gd.on) return;
	strncpy(n, (char *)FilePart((STRPTR)playing), sizeof n - 1); n[sizeof n - 1] = 0; k = strlen(n);
	if (k > 4 && n[k - 4] == '.') { strcpy(n + k - 4, ".dat"); sd_file(n, &size); sdmissing[0] = 0; }
}

static void sd_end(void)
{
	int i;
	for (i = 0; i < 4; i++) if (sd[i].data) { FreeVec(sd[i].data); sd[i].data = 0; }
}

/* Upright games. Many dumps do not say so in their header, so they are known
 * by the CRC32 of the cartridge. */
static int rotation(const UBYTE *g, ULONG n)
{
	static const struct { ULONG crc; UBYTE rot; } list[] = {
		{ 0x97501709, 2 },                                      /* Centipede */
		{ 0xdcd723e3, 1 }, { 0x7f0ec7ad, 1 },                   /* Gauntlet */
		{ 0x4d5d94f4, 1 }, { 0xa53649f1, 1 },                   /* Klax */
		{ 0x0271b6e9, 2 },                                      /* Lexis */
		{ 0x006fd398, 2 },                                      /* NFL Football */
		{ 0xbcd10c3a, 2 }, { 0x689f31a4, 2 } };                 /* Raiden */
	ULONG t[256], c, i; int k;
	if (cfg.rotate != R_AUTO) return cfg.rotate - 1;
	if (L.rotation == 1 || L.rotation == 2) return L.rotation;
	if (!memcmp(g, "LYNX", 4)) { g += 64; n -= 64; }
	for (i = 0; i < 256; i++) { c = i; for (k = 0; k < 8; k++) c = (c >> 1) ^ ((c & 1) ? 0xedb88320 : 0); t[i] = c; }
	c = 0xffffffff;
	while (n--) c = (c >> 8) ^ t[(c ^ *g++) & 255];
	c = ~c;
	for (i = 0; i < sizeof list / sizeof list[0]; i++) if (list[i].crc == c) return list[i].rot;
	return 0;
}

/* The EEPROM of the cartridge, in a file with the name of the game and .sav;
 * next to the game, or to the program if that disk can't be written to. */
static char savename[2][420]; static int savefailed;

static void load_eeprom(const char *path)
{
	static char base[400]; int i, n; BPTR f;
	savefailed = 0;
	if (!L.ee.type) return;
	strncpy(base, path, sizeof base - 1); n = strlen(base);
	if (n > 4 && base[n - 4] == '.') base[n - 4] = 0;
	sprintf(savename[0], "%s.sav", base);
	sprintf(savename[1], "PROGDIR:%s.sav", (char *)FilePart((STRPTR)base));
	for (i = 0; i < 2; i++) if ((f = Open((STRPTR)savename[i], MODE_OLDFILE))) { Read(f, L.ee.data, L.ee.size); Close(f); break; }
	L.ee.changed = 0;
}

static int save_eeprom(void)
{
	struct Process *me = (struct Process *)FindTask(NULL); APTR w = me->pr_WindowPtr; int i, ok = 0; BPTR f;
	L.ee.changed = 0;
	me->pr_WindowPtr = (APTR)-1;            /* no requesters over the game */
	for (i = 0; i < 2 && !ok; i++) if ((f = Open((STRPTR)savename[i], MODE_NEWFILE))) {
		ok = Write(f, L.ee.data, L.ee.size) == (LONG)L.ee.size;
		Close(f);
	}
	me->pr_WindowPtr = w;
	if (!ok) savefailed = 1;
	return ok;
}

static int run_game(const char *path, ULONG limit)
{
	UBYTE *rom, *game = 0; ULONG a = 0, b = 0, n = 0, t0, t, busyt = 0; int rc = 20, skip = 0, tosave = 0;
	quit = paused = speed = 0; keys = 0; memset(held, 0, sizeof held); drawn = lines = underruns = 0;
	rom = load(arg[A_BOOT] ? (char *)arg[A_BOOT] : "PROGDIR:lynxboot.img", &a);
	if (!rom || a != 512) { fail("I need the Lynx boot ROM: lynxboot.img, 512 bytes,\nnext to the program."); goto out; }
	if (!(game = load(path, &b))) { fail("Can't read the game."); goto out; }
	clockrate = (GfxBase->DisplayFlags & PAL) ? 3546895 : 3579545;
	if (!lynx_init(rom, game, b, cfg.sound == S_AHI ? AHIRATE : clockrate / PERIOD, 4096)) { fail("Not a Lynx game, or no memory."); goto out; }
	L.aud_step = cfg.sound == S_AHI ? TICKS_PER_SEC / AHIRATE : (u32)((TICKS_PER_SEC / 100) * PERIOD / (clockrate / 100));
	L.aud_inv = ((1 << 20) + L.aud_step / 2) / L.aud_step;
	upright = rotation(game, b); playing = path; load_eeprom(path); sd_start();
	free(game); game = 0;
	if (cfg.sound && !open_audio()) {       /* the show goes on */
		close_audio();
		fail(cfg.sound == S_AHI ? "No sound: can't open ahi.device." : "No sound: another program is using Paula.");
	}
	if (!open_display()) { fail("Can't open the screen."); goto out; }
	rc = 0; t0 = tick();
	while (!quit) {
		ULONG x;
		input();
		if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) break;
		if (paused && !limit) { WaitPort(win->UserPort); continue; }
		x = tick();
		L.aud_pos = 0;
		lynx_frame();
		/* late: leave out the drawing of some frames */
		if (audio && !arg[A_FAST] && queued() < (audio == S_AHI ? 4 : 2) && skip < 4 && n > 60) skip++;
		else { skip = 0; show(); }
		busyt += tick() - x;
		if (L.ee.changed) { L.ee.changed = 0; tosave = 60; }            /* a second after the last change */
		else if (tosave && !--tosave) save_eeprom();
		if (audio && !speed && !arg[A_FAST]) { lynx_audio_filter(0, L.aud_pos); if (audio == S_AHI) play_ahi(); else play(); }
		else if (!audio && !speed && !arg[A_FAST]) {
			static ULONG due, last; ULONG now_ = tick(), step = ((ULONG)L.T - last) / 16 * (efreq / 100) / (TICKS_PER_SEC / 1600);  /* time of the Lynx */
			last = L.T; if (step > efreq / 10) step = efreq / 60;
			if ((LONG)(now_ - due) > (LONG)efreq / 4 || !due) due = now_;
			while ((LONG)(tick() - due) < 0) WaitTOF();
			due += step;
		}
		n++;
		if (limit && n >= limit) break;
	}
	t = tick() - t0;
	if (limit) printf("%lu frames, %lu ms (Lynx %lu ms), busy %lu%%, %lu drawn, %lu lines, %lu late, %s%s%s\n", n, t / (efreq / 1000), (ULONG)(L.T / 16000), busyt / (t / 100), drawn, lines, underruns, windowed ? ww_info() : !rtg ? "AGA" : "RTG", copper ? " copper" : "", upright ? " upright" : "");
out:
	if (tosave) save_eeprom();
	close_audio();
	close_display();
	if (savefailed) fail("I couldn't save the EEPROM of the cartridge.");
	if (L.ram) { lynx_exit(); memset(&L, 0, sizeof L); }
	sd_end();
	if (sdmissing[0]) { fail(sdmissing); sdmissing[0] = 0; }
	if (rom) free(rom);
	if (game) free(game);
	return rc;
}

/* ---- window ------------------------------------------------------------------------- */

static int ask_drawer(struct Window *w)
{
	struct FileRequester *r; int ok = 0;
	if (!AslBase && !(AslBase = OpenLibrary((STRPTR)"asl.library", 37))) return 0;
	if ((r = AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)"Where are your Lynx games?", ASLFR_InitialDrawer, (ULONG)cfg.drawer,
			ASLFR_DrawersOnly, TRUE, ASLFR_Window, (ULONG)w, ASLFR_SleepWindow, TRUE, TAG_DONE))) {
		if (AslRequest(r, NULL) && r->fr_Drawer[0]) { strncpy(cfg.drawer, (char *)r->fr_Drawer, sizeof cfg.drawer - 1); ok = 1; }
		FreeAslRequest(r);
	}
	return ok;
}

/* the first time: Games, next to the program */
static void default_drawer(void)
{
	BPTR l;
	if (cfg.drawer[0] || !(l = Lock((STRPTR)"PROGDIR:Games", ACCESS_READ))) return;
	if (!NameFromLock(l, (STRPTR)cfg.drawer, sizeof cfg.drawer)) cfg.drawer[0] = 0;
	UnLock(l);
}

enum { G_DRAWER = 1, G_ASK, G_LIST, G_COUNT, G_DISPLAY, G_SIZE, G_MODE, G_ROTATE, G_SOUND, G_PLAY, G_SAVE, G_QUIT };

#define NOSIZE(d) (!HASWINDOW(d) || (d) == D_CONSOLE)
#define NOAGA(d) ((d) != D_AUTO && (d) != D_AGA)

/* The window: the games of a drawer on the left, how to play them on the
 * right. Returns 1 to play cfg.game, 0 to leave. */
static int options(void)
{
	static const char *mode[] = { "PAL", "NTSC", 0 };
	static const char *disp[] = { "Automatic", "RTG (P96)", "AGA", "Window", "Window (card scaled)", "Console", 0 };
	static const char *snd[] = { "Off", "Paula", "AHI", 0 };
	static const char *size[] = { "1x", "2x", "3x", "4x", "6x", "8x", 0 };
	static const char *rot[] = { "Automatic", "Never", "Left", "Right", 0 };
	static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
	static char scanned[256]; static char count[40];
	struct Screen *s = LockPubScreen(NULL); struct Window *w = 0; struct Gadget *list = 0, *g, *str, *glist, *gcount, *gmode, *gsize; APTR vi = 0;
	struct NewGadget ng = { 0 }; int small = s && s->Height < 400, gap = small ? 1 : 4, fw, fh, th, lw, bw, rh, x, y, top, bottom, left, res = -1, i, ww, lines, page, sel, sx, sy, sh; ULONG secs = 0, mics = 0;
	if (!s) return 0;
	if (!GadToolsBase && !(GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39))) goto out;
	if (!(vi = GetVisualInfo(s, TAG_DONE)) || !(g = CreateContext(&list))) goto out;
	default_drawer();
	if (strcmp(scanned, cfg.drawer)) { games_scan(cfg.drawer); strcpy(scanned, cfg.drawer); }
	if ((sel = games_find(cfg.game)) < 0 && ngames) sel = 0;
#define COUNT() sprintf(count, ngames == 1 ? "%d game" : "%d games", ngames)
	COUNT();
	fw = s->RastPort.Font->tf_XSize; th = fh = s->RastPort.Font->tf_YSize;
	/* a low screen with a big font: the one of the ROM leaves more room */
	if (small && fh > 9) { fw = fh = 8; ng.ng_TextAttr = &topaz; } else ng.ng_TextAttr = s->Font;
	rh = fh + 6;
	lw = 12 * fw; bw = 25 * fw; left = 34 * fw; ww = 8 + left + 8 + lw + bw + 8;
	if (ww + s->WBorLeft + s->WBorRight > s->Width) { left -= ww + s->WBorLeft + s->WBorRight - s->Width; ww = 8 + left + 8 + lw + bw + 8; }
	ng.ng_VisualInfo = vi; ng.ng_Height = rh; ng.ng_Flags = PLACETEXT_LEFT;
#define ADD(kind, id, label, xx, wd, ...) (ng.ng_GadgetID = id, ng.ng_GadgetText = (STRPTR)(label), ng.ng_LeftEdge = (xx), ng.ng_TopEdge = y, ng.ng_Width = (wd), g = CreateGadget(kind, g, &ng, __VA_ARGS__, TAG_DONE))
	y = s->WBorTop + th + 1 + (small ? 4 : 6); x = s->WBorLeft + 8;
	str = ADD(STRING_KIND, G_DRAWER, "Drawer", x + 7 * fw + 4, ww - 16 - 7 * fw - 4 - 5 * fw, GTST_String, (ULONG)cfg.drawer, GTST_MaxChars, 250);
	ng.ng_Flags = PLACETEXT_IN; ADD(BUTTON_KIND, G_ASK, "...", x + ww - 16 - 4 * fw, 4 * fw, GT_Underscore, '_'); ng.ng_Flags = PLACETEXT_LEFT;
	y += rh + 3 + gap; top = y;
	x += left + 8 + lw;
	ADD(CYCLE_KIND, G_DISPLAY, "Screen", x, bw, GTCY_Labels, (ULONG)disp, GTCY_Active, cfg.display); y += rh + gap;
	gsize = ADD(CYCLE_KIND, G_SIZE, "Window size", x, bw, GTCY_Labels, (ULONG)size, GTCY_Active, cfg.size, GA_Disabled, NOSIZE(cfg.display)); y += rh + gap;
	gmode = ADD(CYCLE_KIND, G_MODE, "AGA mode", x, bw, GTCY_Labels, (ULONG)mode, GTCY_Active, cfg.ntsc, GA_Disabled, NOAGA(cfg.display)); y += rh + gap;
	ADD(CYCLE_KIND, G_ROTATE, "Turn screen", x, bw, GTCY_Labels, (ULONG)rot, GTCY_Active, cfg.rotate); y += rh + gap;
	ADD(CYCLE_KIND, G_SOUND, "Sound", x, bw, GTCY_Labels, (ULONG)snd, GTCY_Active, cfg.sound); y += rh + 2 * gap;
	/* the list goes down to the buttons; longer if the screen is high */
	bottom = y + rh; sy = y;
	/* a low screen: as high as it can be, for the pictures */
	if (small) { i = s->Height - s->BarHeight - 1 - s->WBorBottom - 5; if (i > bottom) bottom = i; }
	if (!small && bottom < top + 22 * (fh + 1) + 4) bottom = top + 22 * (fh + 1) + 4;
	y = bottom - 2 * rh - (small ? 2 : 8);
	gcount = 0;
	if (y > ng.ng_TopEdge + rh) gcount = ADD(TEXT_KIND, G_COUNT, "Found", x, bw, GTTX_Text, (ULONG)count);
	sh = y - (small ? 2 : 6) - sy;
	y = bottom - rh; ng.ng_Flags = PLACETEXT_IN; i = (lw + bw - 16) / 3; x -= lw; sx = x;
	ADD(BUTTON_KIND, G_PLAY, "_Play", x, i, GT_Underscore, '_');
	ADD(BUTTON_KIND, G_SAVE, "_Save", x + i + 8, i, GT_Underscore, '_');
	ADD(BUTTON_KIND, G_QUIT, "_Quit", x + 2 * i + 16, i, GT_Underscore, '_');
	y = top; ng.ng_Height = bottom - top; lines = (bottom - top - 4) / (fh + 1); page = lines > 2 ? lines - 1 : 1;
	glist = ADD(LISTVIEW_KIND, G_LIST, NULL, s->WBorLeft + 8, left, GTLV_Labels, (ULONG)&games, GTLV_ShowSelected, NULL,
		GTLV_Selected, sel < 0 ? ~0 : sel, GTLV_MakeVisible, sel < 0 ? 0 : sel, GTLV_ScrollWidth, 18);
	if (!g) goto out;
	bottom += (small ? 4 : 8) - (s->WBorTop + th + 1);
	w = OpenWindowTags(NULL, WA_PubScreen, (ULONG)s, WA_Title, (ULONG)"Lynx060 " VERSION " by Estrayk", WA_InnerWidth, ww, WA_InnerHeight, bottom,
		WA_Left, (s->Width - ww) / 2, WA_Top, small ? s->BarHeight + 1 : (s->Height - bottom) / 3, WA_Gadgets, (ULONG)list, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
		WA_Activate, TRUE, WA_SmartRefresh, TRUE, WA_AutoAdjust, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | IDCMP_RAWKEY | IDCMP_REFRESHWINDOW | STRINGIDCMP | BUTTONIDCMP | CYCLEIDCMP | LISTVIEWIDCMP, TAG_DONE);
	if (!w) goto out;
	GT_RefreshWindow(w, NULL);
	shots_open(w, sx, sy, lw + bw, sh);     /* between the options and the number of games */
	while (res < 0) {
		struct IntuiMessage *m;
		shots_game(games_at(sel) ? games_at(sel)->node.ln_Name : 0);
		if (Wait((1L << w->UserPort->mp_SigBit) | shots_signals() | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) res = 0;
		shots_tick();
		while (res < 0 && (m = GT_GetIMsg(w->UserPort))) {
			ULONG cl = m->Class, ms = m->Seconds, mm = m->Micros; int c = m->Code, q = m->Qualifier, id = 0, scan = 0, to = -1;
			if (cl == IDCMP_GADGETUP) id = ((struct Gadget *)m->IAddress)->GadgetID;
			GT_ReplyIMsg(m);
			if (cl == IDCMP_CLOSEWINDOW) id = G_QUIT;
			if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(w); GT_EndRefresh(w, TRUE); }
			if (cl == IDCMP_VANILLAKEY) {
				c |= 32;
				if (c == 'p' || c == 13 + 32) id = G_PLAY; else if (c == 's') id = G_SAVE; else if (c == 'q' || c == 27 + 32) id = G_QUIT;
			}
			if (cl == IDCMP_RAWKEY && (c == 0x4c || c == 0x4d) && ngames) {         /* up, down; with shift a page, with ctrl to the end */
				int d = q & IEQUALIFIER_CONTROL ? ngames : q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT) ? page : 1;
				to = sel + (c == 0x4c ? -d : d);
				if (to < 0) to = 0;
				if (to >= ngames) to = ngames - 1;
				if (to != sel) GT_SetGadgetAttrs(glist, w, NULL, GTLV_Selected, sel = to, GTLV_MakeVisible, to, TAG_DONE);
			}
			switch (id) {
			case G_LIST:
				if (c == sel && DoubleClick(secs, mics, ms, mm)) id = G_PLAY;
				sel = c; secs = ms; mics = mm; break;
			case G_DRAWER: strncpy(cfg.drawer, (char *)((struct StringInfo *)str->SpecialInfo)->Buffer, sizeof cfg.drawer - 1); scan = 1; break;
			case G_ASK: scan = ask_drawer(w); break;
			case G_DISPLAY: cfg.display = c;
				GT_SetGadgetAttrs(gsize, w, NULL, GA_Disabled, NOSIZE(c), TAG_DONE);
				GT_SetGadgetAttrs(gmode, w, NULL, GA_Disabled, NOAGA(c), TAG_DONE); break;
			case G_SIZE: cfg.size = c; break;
			case G_MODE: cfg.ntsc = c; break;
			case G_ROTATE: cfg.rotate = c; break;
			case G_SOUND: cfg.sound = c; break;
			case G_QUIT: res = 0; break;
			}
			if (scan) {
				SetWindowPointer(w, WA_BusyPointer, TRUE, TAG_DONE);
				GT_SetGadgetAttrs(str, w, NULL, GTST_String, (ULONG)cfg.drawer, TAG_DONE);
				GT_SetGadgetAttrs(glist, w, NULL, GTLV_Labels, ~0, TAG_DONE);
				games_scan(cfg.drawer); strcpy(scanned, cfg.drawer); COUNT();
				sel = ngames ? 0 : -1;
				GT_SetGadgetAttrs(glist, w, NULL, GTLV_Labels, (ULONG)&games, GTLV_Selected, sel < 0 ? ~0 : 0, GTLV_Top, 0, TAG_DONE);
				if (gcount) GT_SetGadgetAttrs(gcount, w, NULL, GTTX_Text, (ULONG)count, TAG_DONE);
				SetWindowPointer(w, TAG_DONE);
			}
			if (games_at(sel)) strncpy(cfg.game, games_at(sel)->path, sizeof cfg.game - 1);
			if (id == G_SAVE && !save_prefs()) DisplayBeep(NULL);
			if (id == G_PLAY) { if (games_at(sel)) res = 1; else DisplayBeep(NULL); }
		}
	}
out:
	shots_close();
	if (w) CloseWindow(w);
	if (list) FreeGadgets(list);
	if (vi) FreeVisualInfo(vi);
	UnlockPubScreen(NULL, s);
	return res > 0;
}

/* ---- start ------------------------------------------------------------------------ */

int main(int argc, char **argv)
{
	static char path[512]; struct RDArgs *rd = 0; int rc = 0, direct = 0;
	if (argc && !(rd = ReadArgs((STRPTR)TEMPLATE, arg, NULL))) { PrintFault(IoErr(), (STRPTR)"Lynx060"); return 20; }
	if (OpenDevice((STRPTR)"timer.device", UNIT_ECLOCK, (struct IORequest *)&treq, 0)) return 20;
	TimerBase = treq.tr_node.io_Device;
	LowLevelBase = OpenLibrary((STRPTR)"lowlevel.library", 40);
	load_prefs();
	if (arg[A_AGA]) cfg.display = D_AGA;
	if (arg[A_RTG]) cfg.display = D_RTG;
	if (arg[A_WINDOW]) cfg.display = D_WINDOW;
	if (arg[A_OVERLAY]) cfg.display = D_OVERLAY;
	if (arg[A_CONSOLE]) cfg.display = D_CONSOLE;
	if (arg[A_SCALE]) set_size(*(LONG *)arg[A_SCALE]);
	if (arg[A_PAL]) cfg.ntsc = 0;
	if (arg[A_NTSC]) cfg.ntsc = 1;
	if (arg[A_NOCOPPER]) cfg.copper = 0;
	if (arg[A_NOSOUND]) cfg.sound = S_OFF;
	if (arg[A_PAULA]) cfg.sound = S_PAULA;
	if (arg[A_AHI]) cfg.sound = S_AHI;
	if (arg[A_ROTATE]) switch (((char *)arg[A_ROTATE])[0] | 32) { case 'n': cfg.rotate = R_NO; break; case 'l': cfg.rotate = R_LEFT; break; case 'r': cfg.rotate = R_RIGHT; break; default: cfg.rotate = R_AUTO; }
	if (arg[A_FILE]) { strncpy(path, (char *)arg[A_FILE], sizeof path - 1); direct = 1; }
	else if (!argc) {
		struct WBStartup *w = (struct WBStartup *)argv;
		if (w->sm_NumArgs > 1) { NameFromLock(w->sm_ArgList[1].wa_Lock, (STRPTR)path, sizeof path); AddPart((STRPTR)path, (STRPTR)w->sm_ArgList[1].wa_Name, sizeof path); direct = 1; }
	}
	if (direct) rc = run_game(path, arg[A_FRAMES] ? *(LONG *)arg[A_FRAMES] : 0);
	else { games_free(); while (options()) run_game(cfg.game, 0); games_free(); }
	if (GadToolsBase) CloseLibrary(GadToolsBase);
	if (AslBase) CloseLibrary(AslBase);
	if (LowLevelBase) CloseLibrary(LowLevelBase);
	if (rd) FreeArgs(rd);
	CloseDevice((struct IORequest *)&treq);
	return rc;
}
