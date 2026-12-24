/* main.c - Lynx060, Atari Lynx emulator for AmigaOS 3 and the 68060.
 *
 * Everything goes through the system: screens by Intuition and Picasso96,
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
#include <graphics/videocontrol.h>
#include <graphics/displayinfo.h>
#include <hardware/custom.h>
#include <intuition/screens.h>
#include <libraries/asl.h>
#include <libraries/lowlevel.h>
#include <workbench/startup.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/asl.h>
#include <proto/lowlevel.h>
#include <proto/timer.h>
#include <proto/icon.h>
#include <proto/Picasso96.h>
#include <clib/alib_protos.h>
#include "../src/lynx.h"

#define VERSION "0.1"
const char ver[] = "$VER: Lynx060 " VERSION " (24.12.2026)";
unsigned long __stack = 65536;

struct Library *P96Base, *LowLevelBase, *AslBase;
struct Device *TimerBase;
extern struct Custom custom;

int  vid_diff(const u32 *line, u32 *copy);
void vid_chunky(const u8 *line, u8 *row1, u8 *row2, const u32 *tab);
void vid_chunky16(const u8 *line, u8 *row1, u8 *row2, const u32 *hilo);
void vid_planar(const u8 *line, u8 **planes, int offset, const u32 *tab);
void vid_mktab(u32 *tab, const u32 *hilo);

enum { A_FILE, A_BOOT, A_AGA, A_PAL, A_COPPER, A_NOSOUND, A_FRAMES, A_FAST, A_COUNT };
#define TEMPLATE "FILE,BOOT/K,AGA/S,PAL/S,COPPER/S,NOSOUND/S,FRAMES/K/N,FAST/S"
static LONG arg[A_COUNT];

static struct timerequest treq;
static ULONG efreq;
static ULONG tick(void) { struct EClockVal e; efreq = ReadEClock(&e); return e.ev_lo; }

static void fail(const char *s)
{
	struct EasyStruct es = { sizeof es, 0, (STRPTR)"Lynx060", (STRPTR)"%s", (STRPTR)"OK" };
	APTR a = (APTR)s;
	EasyRequestArgs(NULL, &es, NULL, &a);
}

/* ---- screen ------------------------------------------------------------ */

static struct Screen *scr; static struct Window *win; static int rtg, copper;
static UBYTE *blank; /* empty pointer */
static u32 shadow[SCRH][20]; static int repaint = 1;
static u32 tab[256], hilo[SCRH][32];
static u8 lastpal[32]; static UBYTE lineset[SCRH];
static UBYTE *planes[4]; static int rowbytes;

static int open_rtg(void)
{
	ULONG id;
	if (!(P96Base = OpenLibrary((STRPTR)"Picasso96API.library", 2))) return 0;
	id = p96BestModeIDTags(P96BIDTAG_NominalWidth, 320, P96BIDTAG_NominalHeight, 240, P96BIDTAG_Depth, 8,
		P96BIDTAG_FormatsAllowed, RGBFF_CLUT, TAG_DONE);
	if (id == INVALID_ID) return 0;
	scr = OpenScreenTags(NULL, SA_DisplayID, id, SA_Width, 320, SA_Height, 240, SA_Depth, 8,
		SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"Lynx060", TAG_DONE);
	if (!scr) return 0;
	if (!p96GetBitMapAttr(scr->RastPort.BitMap, P96BMA_ISP96)) { CloseScreen(scr); scr = 0; return 0; }
	return rtg = 1;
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

static int open_aga(void)
{
	ULONG id = (arg[A_PAL] ? PAL_MONITOR_ID : NTSC_MONITOR_ID) | LORES_KEY; int i, top;
	struct Rectangle clip;
	if (ModeNotAvailable(id)) id = LORES_KEY;
	top = 0;
	{ struct DisplayInfo di; if (GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof di, DTAG_DISP, id) && (di.PropertyFlags & DIPF_IS_PAL)) top = 26; }
	clip.MinX = 0; clip.MinY = 0; clip.MaxX = 319; clip.MaxY = 203;
	scr = OpenScreenTags(NULL, SA_DisplayID, id, SA_DClip, (ULONG)&clip, SA_Width, 320, SA_Height, 204, SA_Top, top, SA_Depth, 4,
		SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"Lynx060", TAG_DONE);
	if (!scr) return 0;
	for (i = 0; i < 4; i++) planes[i] = scr->RastPort.BitMap->Planes[i];
	rowbytes = scr->RastPort.BitMap->BytesPerRow;
	copper = 0;
	if (arg[A_COPPER]) {
		/* Each line is shown twice by going back with the modulo. How many
		 * bytes the display really fetches per line depends on the mode and
		 * the chipset, so start from the modulo that the system worked out. */
		struct UCopList *u; int y, mod;
		if (system_modulo(&mod) && (u = AllocMem(sizeof *u, MEMF_PUBLIC | MEMF_CLEAR))) {
			CINIT(u, 204 * 3 + 8);
			for (y = 0; y < 204; y++) {
				int m = (y & 1) ? mod : mod - rowbytes;
				CWAIT(u, y, 0);
				CMOVE(u, custom.bpl1mod, m);
				CMOVE(u, custom.bpl2mod, m);
			}
			CEND(u);
			Forbid(); scr->ViewPort.UCopIns = u; Permit();
			RethinkDisplay();
			copper = 1;
			if (arg[A_FRAMES]) printf("modulo %d, row %d, copper list %p\n", mod, rowbytes, (void *)GfxBase->ActiView->LOFCprList->start);
		}
	}
	/* two doubled pixels per byte of source: a nibble for each plane */
	for (i = 0; i < 256; i++) {
		u32 w = 0; int k;
		for (k = 3; k >= 0; k--) w = (w << 8) | (((i >> (4 + k)) & 1) * 12) | (((i >> k) & 1) * 3);
		tab[i] = w;
	}
	return 1;
}

static void close_display(void)
{
	if (win) { ClearPointer(win); CloseWindow(win); win = 0; }
	if (scr) { CloseScreen(scr); scr = 0; }
	if (blank) { FreeVec(blank); blank = 0; }
	if (P96Base) { CloseLibrary(P96Base); P96Base = 0; }
}

static int open_display(void)
{
	if (arg[A_AGA] || !open_rtg()) if (!open_aga()) return 0;
	win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 0, WA_Width, scr->Width, WA_Height, scr->Height,
		WA_Backdrop, TRUE, WA_Borderless, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE,
		WA_ReportMouse, FALSE, WA_IDCMP, IDCMP_RAWKEY | IDCMP_INACTIVEWINDOW | IDCMP_ACTIVEWINDOW, TAG_DONE);
	if (!win) return 0;
	if ((blank = AllocVec(16, MEMF_CHIP | MEMF_CLEAR))) SetPointer(win, (UWORD *)blank, 1, 16, 0, 0);
	return 1;
}

static u32 rgb32(int v) { return v * 0x11111111u; }

/* colours that appear in lines with a palette of their own get a pen each,
 * from 16 up; the first 16 pens are the 16 entries of the usual palette */
static UBYTE penof[4096]; static int npens = 16;

static int pen_for(int c)       /* c = green << 8 | blue << 4 | red */
{
	if (!penof[c]) {
		if (npens > 255) { npens = 16; memset(penof, 0, sizeof penof); repaint = 1; }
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

static ULONG drawn, lines;

static void show(void)
{
	static u8 rev[SCRH][80]; static int wassplit;
	const u8 *src; int y, i, split = 0; u8 pal[32]; int flip = L.dispctl & 2;
	u8 *mem = 0; int pitch = 0; LONG lock = 0; struct RenderInfo ri;
	if (!(L.dispctl & 1)) return;
	drawn++;
	lynx_ram_view();
	/* palettes: usually one, otherwise a set for each group of lines */
	memcpy(pal, L.pal0, 32);
	if (L.nplog) {
		int k = 0, set = -1;
		for (y = 0; y < SCRH; y++) {
			int ch = !y;
			while (k < L.nplog && L.plog[k].line <= y) { pal[L.plog[k].reg] = L.plog[k].val; k++; if (y) split = 1; ch = 1; }
			if (ch && rtg) {
				set++;
				for (i = 0; i < 16; i++) {
					u32 p = pen_for(((pal[i] & 15) << 8) | pal[16 + i]);
					hilo[set][i] = p * 0x01010000u; hilo[set][16 + i] = p * 0x0101u;
				}
			}
			lineset[y] = set;
			if (y == SCRH / 2) memcpy(L.pal0, pal, 32); /* the one to use if only one fits */
		}
		if (!split) memcpy(L.pal0, pal, 32);
	}
	if (!rtg) split = 0;
	if (split || wassplit) repaint = 1;
	wassplit = split;
	if (!split) load_palette(L.pal0);
	if (rtg) {
		if (repaint && !split) {
			u32 h[32];
			for (i = 0; i < 16; i++) { h[i] = i * 0x01010000u; h[16 + i] = i * 0x0101u; }
			vid_mktab(tab, h);
		}
		lock = p96LockBitMap(scr->RastPort.BitMap, (UBYTE *)&ri, sizeof ri);
		if (!lock) { lynx_cpu_view(); return; }
		mem = (u8 *)ri.Memory + 18 * ri.BytesPerRow; pitch = ri.BytesPerRow;
	}
	for (y = 0; y < SCRH; y++) {
		src = L.ram + (u16)((L.dispcur & 0xfffc) + y * 80);
		if (flip) {     /* upside down: the last pixel first */
			const u8 *e = L.ram + (u16)((L.dispcur & 0xfffc) + 3 - y * 80); u8 *d = rev[y];
			for (i = 0; i < 80; i++) { u8 v = *e--; *d++ = (v << 4) | (v >> 4); }
			src = rev[y];
		}
		if (!vid_diff((const u32 *)src, shadow[y]) && !repaint) continue;
		lines++;
		if (rtg) {
			u8 *r = mem + 2 * y * pitch;
			if (split) vid_chunky16(src, r, r + pitch, hilo[lineset[y]]);
			else vid_chunky(src, r, r + pitch, tab);
		} else if (copper) vid_planar(src, planes, y * rowbytes, tab);
		else { vid_planar(src, planes, 2 * y * rowbytes, tab); vid_planar(src, planes, (2 * y + 1) * rowbytes, tab); }
	}
	if (lock) p96UnlockBitMap(scr->RastPort.BitMap, lock);
	repaint = 0;
	lynx_cpu_view();
}

/* ---- sound: one Paula voice for each Lynx channel ------------------------- */

#define PERIOD 161              /* 22 kHz */
#define BLOCK 368               /* samples per request, one 60th of a second */
#define NBLOCK 4
static struct MsgPort *aport; static struct IOAudio *aio[NBLOCK][4]; static BYTE *abuf[NBLOCK][4];
static int audio, ablock, afill; static UBYTE busy[NBLOCK]; static ULONG clockrate, underruns;
static const u8 voice[4] = { 0, 1, 2, 3 };

static void close_audio(void)
{
	int b, i;
	if (audio) {
		for (b = 0; b < NBLOCK; b++) if (busy[b]) for (i = 0; i < 4; i++) AbortIO((struct IORequest *)aio[b][i]);
		for (b = 0; b < NBLOCK; b++) if (busy[b]) for (i = 0; i < 4; i++) WaitIO((struct IORequest *)aio[b][i]);
		CloseDevice((struct IORequest *)aio[0][0]);
	}
	for (b = 0; b < NBLOCK; b++) for (i = 0; i < 4; i++) {
		if (aio[b][i]) DeleteIORequest((struct IORequest *)aio[b][i]);
		if (abuf[b][i]) FreeMem(abuf[b][i], BLOCK);
	}
	if (aport) DeleteMsgPort(aport);
	audio = 0; aport = 0; memset(aio, 0, sizeof aio); memset(abuf, 0, sizeof abuf);
}

static int open_audio(void)
{
	static UBYTE all[1] = { 15 }; int b, i;
	if (!(aport = CreateMsgPort())) return 0;
	for (b = 0; b < NBLOCK; b++) for (i = 0; i < 4; i++) {
		if (!(aio[b][i] = (struct IOAudio *)CreateIORequest(aport, sizeof(struct IOAudio)))) return 0;
		if (!(abuf[b][i] = AllocMem(BLOCK, MEMF_CHIP | MEMF_CLEAR))) return 0;
	}
	aio[0][0]->ioa_Request.io_Message.mn_Node.ln_Pri = 100;
	aio[0][0]->ioa_Data = all; aio[0][0]->ioa_Length = 1;
	if (OpenDevice((STRPTR)"audio.device", 0, (struct IORequest *)aio[0][0], 0)) return 0;
	audio = 1;
	for (b = NBLOCK - 1; b >= 0; b--) for (i = 3; i >= 0; i--) {
		*aio[b][i] = *aio[0][0];
		aio[b][i]->ioa_Request.io_Unit = (struct Unit *)(1 << voice[i]);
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
	for (i = 0; i < 4; i++) WaitIO((struct IORequest *)aio[b][i]);
	busy[b] = 0;
}

static int queued(void)
{
	int b, n = 0;
	for (b = 0; b < NBLOCK; b++) if (busy[b]) { if (CheckIO((struct IORequest *)aio[b][3])) wait_block(b); else n++; }
	return n;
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
		if (afill == BLOCK) {
			if (!queued()) underruns++;
			for (i = 0; i < 4; i++) {
				struct IOAudio *a = aio[ablock][i];
				a->ioa_Request.io_Command = CMD_WRITE; a->ioa_Request.io_Flags = ADIOF_PERVOL;
				a->ioa_Data = (UBYTE *)abuf[ablock][i]; a->ioa_Length = BLOCK;
				a->ioa_Period = PERIOD; a->ioa_Volume = volume(i); a->ioa_Cycles = 1;
				BeginIO((struct IORequest *)a);
			}
			busy[ablock] = 1; ablock = (ablock + 1) % NBLOCK; afill = 0;
		}
	}
}

/* ---- controls ---------------------------------------------------------------- */

static u8 keys; static int quit, paused, speed;

static void key(int c, int down)
{
	static const u8 map[][2] = { { 0x4c, JOY_UP }, { 0x4d, JOY_DOWN }, { 0x4e, JOY_RIGHT }, { 0x4f, JOY_LEFT },
		{ 0x31, JOY_A }, { 0x32, JOY_B }, { 0x63, JOY_A }, { 0x64, JOY_B }, { 0x50, JOY_OPT1 }, { 0x51, JOY_OPT2 } };
	unsigned i;
	for (i = 0; i < sizeof map / 2; i++) if (map[i][0] == c) { if (down) keys |= map[i][1]; else keys &= ~map[i][1]; }
	if (c == 0x19) { if (down) L.switches |= 1; else L.switches &= ~1; }   /* P: the Lynx' own pause */
	if (!down) return;
	if (c == 0x45) quit = 1;
	if (c == 0x54) lynx_reset();                                            /* F5 */
	if (c == 0x58) speed = !speed;                                          /* F9 */
}

static void input(void)
{
	struct IntuiMessage *m; u8 j = keys;
	while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
		ULONG cl = m->Class; int c = m->Code;
		ReplyMsg((struct Message *)m);
		if (cl == IDCMP_RAWKEY) key(c & 0x7f, !(c & 0x80));
		else if (cl == IDCMP_INACTIVEWINDOW) { paused = 1; keys = 0; }
		else if (cl == IDCMP_ACTIVEWINDOW) { paused = 0; repaint = 1; }
	}
	j = keys;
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
	L.joy = j;
}

/* ---- start ------------------------------------------------------------------------ */

static UBYTE *load(const char *n, ULONG *z)
{
	BPTR f = Open((STRPTR)n, MODE_OLDFILE); UBYTE *p = 0; LONG s;
	if (!f) return 0;
	Seek(f, 0, OFFSET_END); s = Seek(f, 0, OFFSET_BEGINNING);
	if (s > 0 && s <= 1024 * 1024 && (p = malloc(s)) && Read(f, p, s) != s) { free(p); p = 0; }
	Close(f); *z = s; return p;
}

static int ask_file(char *path, int max)
{
	struct FileRequester *r; int ok = 0;
	if (!(AslBase = OpenLibrary((STRPTR)"asl.library", 37))) return 0;
	if ((r = AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)"Lynx060", ASLFR_InitialDrawer, (ULONG)"PROGDIR:Games",
			ASLFR_DoPatterns, TRUE, ASLFR_InitialPattern, (ULONG)"#?.(lnx|lyx|o)", TAG_DONE))) {
		if (AslRequest(r, NULL) && r->fr_File[0]) { strncpy(path, (char *)r->fr_Drawer, max); ok = AddPart((STRPTR)path, r->fr_File, max); }
		FreeAslRequest(r);
	}
	CloseLibrary(AslBase); return ok;
}

int main(int argc, char **argv)
{
	static char path[512]; UBYTE *rom = 0, *game = 0; ULONG a = 0, b = 0, t0, t, n = 0, limit = 0, busyt = 0; struct RDArgs *rd = 0; int rc = 20, skip = 0;
	if (argc) {
		if (!(rd = ReadArgs((STRPTR)TEMPLATE, arg, NULL))) { PrintFault(IoErr(), (STRPTR)"Lynx060"); return 20; }
	} else {
		struct WBStartup *w = (struct WBStartup *)argv;
		if (w->sm_NumArgs > 1) { NameFromLock(w->sm_ArgList[1].wa_Lock, (STRPTR)path, sizeof path); AddPart((STRPTR)path, (STRPTR)w->sm_ArgList[1].wa_Name, sizeof path); }
	}
	if (OpenDevice((STRPTR)"timer.device", UNIT_ECLOCK, (struct IORequest *)&treq, 0)) return 20;
	TimerBase = treq.tr_node.io_Device;
	if (arg[A_FILE]) strncpy(path, (char *)arg[A_FILE], sizeof path - 1);
	if (arg[A_FRAMES]) limit = *(LONG *)arg[A_FRAMES];
	rom = load(arg[A_BOOT] ? (char *)arg[A_BOOT] : "PROGDIR:lynxboot.img", &a);
	if (!rom || a != 512) { fail("I need the Lynx boot ROM: lynxboot.img, 512 bytes,\nnext to the program."); goto out; }
	if (!path[0] && !ask_file(path, sizeof path)) { rc = 0; goto out; }
	if (!(game = load(path, &b))) { fail("Can't read the game."); goto out; }
	LowLevelBase = OpenLibrary((STRPTR)"lowlevel.library", 40);
	clockrate = (GfxBase->DisplayFlags & PAL) ? 3546895 : 3579545;
	if (!lynx_init(rom, game, b, clockrate / PERIOD, 4096)) { fail("Not a Lynx game, or no memory."); goto out; }
	L.aud_step = (u32)((TICKS_PER_SEC / 100) * PERIOD / (clockrate / 100));
	if (!open_display()) { fail("Can't open the screen."); goto out; }
	if (!arg[A_NOSOUND] && !open_audio()) { close_audio(); }
	rc = 0; t0 = tick();
	while (!quit) {
		ULONG x;
		input();
		if (SetSignal(0, 0) & SIGBREAKF_CTRL_C) break;
		if (paused && !limit) { WaitPort(win->UserPort); continue; }
		x = tick();
		L.aud_pos = 0;
		lynx_frame();
		/* late: leave out the drawing of some frames */
		if (audio && !arg[A_FAST] && queued() < 1 && skip < 4 && n > 60) skip++;
		else { skip = 0; show(); }
		busyt += tick() - x;
		if (audio && !speed && !arg[A_FAST]) play();
		else if (!audio && !speed && !arg[A_FAST]) {
			static ULONG due; ULONG now_ = tick(), step = efreq / 60;
			if ((LONG)(now_ - due) > (LONG)efreq / 4 || !due) due = now_;
			while ((LONG)(tick() - due) < 0) WaitTOF();
			due += step;
		}
		n++;
		if (limit && n >= limit) break;
	}
	t = tick() - t0;
	if (argc && limit) printf("%lu frames, %lu ms (Lynx %lu ms), busy %lu%%, %lu drawn, %lu lines, %lu late, %s%s\n", n, t / (efreq / 1000), (ULONG)(L.T / 16000), busyt / (t / 100), drawn, lines, underruns, rtg ? "RTG" : "AGA", copper ? " copper" : "");
out:
	close_audio();
	close_display();
	if (L.ram) lynx_exit();
	if (LowLevelBase) CloseLibrary(LowLevelBase);
	if (rd) FreeArgs(rd);
	CloseDevice((struct IORequest *)&treq);
	return rc;
}
