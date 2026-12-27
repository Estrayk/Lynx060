/* lynx.h - Atari Lynx emulator for the 68060 */
#ifndef LYNX_H
#define LYNX_H
#include <stddef.h>
typedef unsigned char u8; typedef signed char s8;
typedef unsigned short u16; typedef short s16;
typedef unsigned int u32; typedef int s32;
#include "cpu6502_060.h"

#define SCRW 160
#define SCRH 102
#define TICKS_PER_SEC 16000000

/* joystick register bits */
#define JOY_A 0x01
#define JOY_B 0x02
#define JOY_OPT2 0x04
#define JOY_OPT1 0x08
#define JOY_RIGHT 0x10
#define JOY_LEFT 0x20
#define JOY_DOWN 0x40
#define JOY_UP 0x80

struct timer {
	s32 cur;                /* counter */
	u32 last;               /* time of the last clock counted */
	u8 bk, ctla, done, link; /* link: timer whose borrow clocks this one, 255 none */
	u32 carry;              /* borrows that the timer linked to this one has not seen */
};

struct audch {
	u32 t;                  /* the sample being made starts here */
	u32 now;                /* and it is done up to here */
	u32 next, per, unit;    /* the next shift, ticks from one to another, ticks of each count */
	s32 acc;                /* level * ticks, of the sample being made */
	int pos;                /* where the next sample goes */
	u16 lfsr, taps;
	s8 vol, out;
	u8 run;                 /* 0 stopped, 1 running, 2 once, 3 too fast to follow */
	u8 fb, ctl, bk, cnt, misc;
	s16 low;                /* the output filter: level * 256 */
};

struct pallog { u8 line, reg, val, pad; };
#define PALLOG 768

/* The first part has fixed offsets: io_060.asm knows them (cpu comes first,
 * so the pointer the 65C02 core works with is &L). */
struct lynx {
	struct cpu6502 cpu;     /*   0 */
	u8 *ram;                /*  84 64K, what the 65C02 executes */
	u32 T;                  /*  88 time in 16 MHz ticks */
	u32 slice_t; s32 slice_c; /* 92 start of the CPU slice */
	u32 next_ev;            /* 100 */
	u8 irqf;                /* 104 pending interrupts */
	u8 mapctl, romin, vecin; /* 105 */
	u8 joy, switches;       /* 108 */
	u8 sprsys, sysflags;    /* 110 SPRSYS as written; its read bits 5-6 */
	u8 signA, signC, sprinit, busen, sprgo, asleep; /* 112 */
	u8 strobe, addrdata;    /* 118 cartridge */
	s32 suzy_left;          /* 120 ticks Suzy still needs */
	u16 sw[24];             /* 124 FC00-FC2F as words */
	u8 *cart, *bank1;       /* 172 */
	u32 mask0, mask1;       /* 180 */
	s32 shift0, shift1;     /* 188 */
	u16 counter; u8 shifter, serctl; /* 196 */
	u8 iodir, iodat, rotation, pad; /* 200 */
	u32 frame_t, line_t;    /* 204 start of the frame, ticks per line */
	struct gamedrive {      /* 212 cartridge with an SD card */
		u8 on, out, state, cmd; /* out: there is an answer to read */
		u32 ready;      /* since when its next byte is there */
		const u8 *file; u32 size, pos; /* the open file */
		u32 left;       /* bytes of it still to read, then the tail */
		u8 tail[4]; int ntail, tailp;
		int n, need; u32 skip; u8 arg[128];
	} gd;
	/* the rest is only for C */
	u32 wake;
	struct timer tm[8];
	u8 under[8];            /* RAM below the ROM's vectors */
	u8 rom[512];
	u8 pens[16];
	/* video */
	u16 dispadr, dispcur; u8 dispctl, pbkup;
	u8 pal[32], pal0[32];   /* GREEN0-F, BLUERED0-F; now, and at the top of the frame */
	struct pallog plog[PALLOG]; int nplog;
	int frame_done; u32 frames;
	/* UART */
	u8 rxd, rx_ready, tx_busy, txd, rx_over; u32 tx_end;
	u32 cartsize;
	/* audio */
	struct audch ch[4]; u8 atten[4], mpan, mstereo;
	u32 aud_step, aud_inv;  /* ticks per sample, 2^20 / that */
	s8 *aud_buf[4]; int aud_pos, aud_max;
	struct eeprom {         /* of the cartridge, 93C46 to 93C86 */
		u8 type;        /* bits 0-2: 1-5, 0 none; bit 7: bytes instead of words */
		u8 wen, out, changed, state;
		s32 bits; u32 in, addr, size; /* size in bytes */
		u8 data[2048];  /* words with the low byte first */
	} ee; int (*io_next)(int);
	u8 *cartmem; u32 cmask0; s32 cshift0; /* the cartridge as it was loaded */
	u32 stat_events, stat_slices, stat_io, stat_sprites;
};
extern struct lynx L;

int  lynx_init(const u8 *rom512, const u8 *lnx, u32 size, int rate, int maxsamples);
void lynx_exit(void);
void lynx_reset(void);
void eeprom_init(int type);     /* the byte of the .lnx header */
void eeprom_reset(void);
void eeprom_counter(int old, int now); /* the address counter of the cartridge */
int  gd_init(void);
void gd_reset(void);
void gd_exit(void);
void gd_write(int v, u32 t);
int  gd_read(u32 t);
#define gd_ready(t) (L.gd.out && (s32)((t) - L.gd.ready) > 0)
/* set by the program: a file next to the game, for the GameDrive. The memory
 * must stay until lynx_exit() */
extern const u8 *(*lynx_file)(const char *name, u32 *size);
void lynx_frame(void);          /* runs until the end of a Lynx frame */
void lynx_audio_sync(void);     /* samples up to now */
void lynx_audio_filter(int from, int n);        /* the filter of the console */



void lynx_ram_view(void);       /* around reading the screen: hides ROM */
void lynx_cpu_view(void);
void suzy_set_pens(const u8 *p); /* 16 pens, one per byte */
int  suzy_paint(void);          /* draws the SCB list, returns ticks */

/* One sprite line on its way to the screen. The assembler knows the offsets. */
struct sline {
	const u8 *src;          /*  0 packed or literal data */
	const u8 *end;          /*  4 its end */
	u8 *dst;                /*  8 first output pixel, in the chunky line */
	s32 room;               /* 12 output pixels until the far screen edge */
	u32 hsiz;               /* 16 8.8 */
	u32 acc;                /* 20 */
	const u32 *pen;         /* 24 16 pens, each four times in its long */
	u8 *stop;               /* 28 result: past the last pixel written */
};
/* [bpp-1 | packed*4 | left*8 | scaled*16] */
typedef void (*linefn)(struct sline *);
extern const linefn suzy_lines[32];

/* chunky line -> 4 bit screen. n = groups of 8 pixels. s must be long aligned */
void suzy_put(const u8 *s, u8 *d, int n);                       /* pen 0 transparent */
void suzy_xor(const u8 *s, u8 *d, int n);
int  suzy_coll(const u8 *s, u8 *d, int n, u32 id, int best);    /* returns highest number met */
void suzy_solid(const u8 *line, u8 *d, int a, int b);           /* pixels a to b-1, all opaque */
void suzy_mark(const u8 *s, u8 *d, int n, u32 id);              /* the same without looking */
#endif
