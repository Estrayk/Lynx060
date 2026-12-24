/* ahi.c - 16 bit stereo sound through AHI
 *
 * The function interface of ahi.device ("AHI Direct"), with the mode and the
 * mixing rate that the user chose for unit 0. It calls sound_end() whenever a
 * block starts to play, so that the next one can be put behind it.
 */
#include <string.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <devices/ahi.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/ahi.h>
#include "ahi.h"

enum { BANKS = 6 };             /* a tenth of a second: drivers take several at once. Number BANKS is silence */
struct Library *AHIBase;
static struct MsgPort *port; static struct AHIRequest *req; static struct AHIAudioCtrl *ctrl; static struct Hook hook;
static LONG *pcm; static struct Task *me; static BYTE sig = -1; static int playing_now;
static volatile UBYTE occupied[BANKS], ready[BANKS]; static volatile int current, queued; static int producer, consumer;
volatile ULONG ahi_silent;

extern ULONG ahi_hook(void);
__asm__(".text\n.even\n.globl _ahi_hook\n_ahi_hook:\n\tmove.l a2,-(sp)\n\tjsr _ahi_sound_end\n\taddq.l #4,sp\n\trts\n");

/* The block that was queued plays now. Called from an interrupt. */
ULONG ahi_sound_end(struct AHIAudioCtrl *c)
{
	if (current < BANKS) occupied[current] = 0;
	current = queued; queued = BANKS;
	if (ready[consumer]) {
		queued = consumer; ready[consumer] = 0;
		consumer = (consumer + 1) % BANKS;
	} else ahi_silent++;
	AHI_SetSound(0, queued, 0, 0, c, 0);
	Signal(me, 1L << sig);
	return 0;
}

/* mode and mixing rate of unit 0, from the preferences */
static void unit_zero(ULONG *mode, ULONG *rate)
{
	BPTR f = Open((STRPTR)"ENV:Sys/ahi.prefs", MODE_OLDFILE); ULONG h[3], c[2], u[3];
	if (!f) f = Open((STRPTR)"ENVARC:Sys/ahi.prefs", MODE_OLDFILE);
	if (!f) return;
	if (Read(f, h, 12) == 12 && h[0] == 0x464f524d && h[2] == 0x50524546) while (Read(f, c, 8) == 8) {     /* FORM PREF */
		LONG n = c[1], done = 0;
		if (n < 0) break;
		if (c[0] == 0x41484955 && n >= 12) {    /* AHIU */
			if (Read(f, u, 12) != 12) break;
			if (!(u[0] >> 24)) { *mode = u[1]; *rate = u[2]; break; }
			done = 12;
		}
		if (Seek(f, n + (n & 1) - done, OFFSET_CURRENT) < 0) break;
	}
	Close(f);
}

int ahi_open(void)
{
	ULONG mode = AHI_DEFAULT_ID, rate = AHI_DEFAULT_FREQ; int i;
	me = FindTask(NULL); ahi_silent = 0; producer = consumer = 0; current = queued = BANKS;
	memset((void *)occupied, 0, sizeof occupied); memset((void *)ready, 0, sizeof ready);
	if ((sig = AllocSignal(-1)) < 0) return 0;
	if (!(pcm = AllocVec((BANKS + 1) * AHIBLOCK * 4, MEMF_PUBLIC | MEMF_CLEAR))) goto bad;
	if (!(port = CreateMsgPort()) || !(req = (struct AHIRequest *)CreateIORequest(port, sizeof *req))) goto bad;
	req->ahir_Version = 4;
	if (OpenDevice((STRPTR)AHINAME, AHI_NO_UNIT, (struct IORequest *)req, 0)) goto bad;
	AHIBase = (struct Library *)req->ahir_Std.io_Device;
	unit_zero(&mode, &rate);
	hook.h_Entry = (HOOKFUNC)ahi_hook;
	ctrl = AHI_AllocAudio(AHIA_AudioID, mode, AHIA_MixFreq, rate, AHIA_Channels, 1, AHIA_Sounds, BANKS + 1, AHIA_SoundFunc, (ULONG)&hook, TAG_DONE);
	if (!ctrl) goto bad;
	for (i = 0; i <= BANKS; i++) {
		struct AHISampleInfo s;
		s.ahisi_Type = AHIST_S16S; s.ahisi_Address = pcm + i * AHIBLOCK; s.ahisi_Length = AHIBLOCK;
		if (AHI_LoadSound(i, AHIST_DYNAMICSAMPLE, &s, ctrl)) goto bad;
	}
	CacheClearE(pcm, (BANKS + 1) * AHIBLOCK * 4, CACRF_ClearD);
	if (AHI_ControlAudio(ctrl, AHIC_Play, TRUE, TAG_DONE)) goto bad;
	playing_now = 1;
	AHI_SetFreq(0, AHIRATE, ctrl, AHISF_IMM);
	AHI_SetVol(0, 0x10000, 0x8000, ctrl, AHISF_IMM);
	AHI_SetSound(0, BANKS, 0, 0, ctrl, AHISF_IMM);
	return 1;
bad:
	ahi_close();
	return 0;
}

void ahi_close(void)
{
	if (playing_now) { AHI_ControlAudio(ctrl, AHIC_Play, FALSE, TAG_DONE); playing_now = 0; }
	if (ctrl) { AHI_FreeAudio(ctrl); ctrl = 0; }
	if (AHIBase) { CloseDevice((struct IORequest *)req); AHIBase = 0; }
	if (req) { DeleteIORequest((struct IORequest *)req); req = 0; }
	if (port) { DeleteMsgPort(port); port = 0; }
	if (pcm) { FreeVec(pcm); pcm = 0; }
	if (sig >= 0) { FreeSignal(sig); sig = -1; }
}

LONG *ahi_block(void)
{
	while (occupied[producer])
		if (Wait(1L << sig | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) { Signal(me, SIGBREAKF_CTRL_C); break; }
	return pcm + producer * AHIBLOCK;
}

void ahi_send(void)
{
	CacheClearE(pcm + producer * AHIBLOCK, AHIBLOCK * 4, CACRF_ClearD);
	occupied[producer] = 1;
	ready[producer] = 1;            /* last: from here on the hook can take it */
	producer = (producer + 1) % BANKS;
}

int ahi_waiting(void)
{
	int i, n = 0;
	for (i = 0; i < BANKS; i++) n += occupied[i];
	return n;
}
