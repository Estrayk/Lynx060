/* cpu6502_060.h - C interface of cpu6502_060.asm (not used with ATARI800=1) */
#ifndef CPU6502_060_H
#define CPU6502_060_H

struct cpu6502 {
	int cycles;             /* cycles left; an I/O handler may change it */
	unsigned char *mem;     /* 64K image, 256 byte aligned, 3 spare bytes after it */
	unsigned char *attr;    /* MEM_MODE 2: 0 RAM, 1 ROM, 2 I/O, one byte per address;
	                           MEM_MODE 1: (a number) distance from mem to the
	                           image that code at $FE00-$FFFF is read from */
	int (*read)(int addr);
	void (*write)(int addr, int value);
	int defer;              /* internal, 0 at reset */
	unsigned int s;         /* 0x100 + S */
	unsigned short pc;
	unsigned char p, pad;   /* P: see cpu6502_getp() and cpu6502_setp() */
	unsigned char irq;      /* IRQ line, level */
	unsigned char nmi;      /* NMI, cleared when taken */
	unsigned char halt;     /* 1 after a JAM opcode */
	unsigned char fv;       /* internal */
	unsigned int nz;        /* internal */
	unsigned int a, x, y;   /* 0-255: the upper bits must be zero */
	unsigned int c, opt;    /* internal */
	unsigned int idle[4];   /* internal, with IDLE_SKIP */
	unsigned int idled;     /* not 0: waiting in a loop; clear it when what it waits for may have changed */
	unsigned int idleskip;  /* cycles skipped so far */
};

/* Runs until cycles <= 0. The overshoot stays in cycles: add the next slice. */
void cpu6502_run(struct cpu6502 *ctx);
void cpu6502_getp(struct cpu6502 *ctx); /* internal flags -> p */
void cpu6502_setp(struct cpu6502 *ctx); /* p -> internal flags; also after reset */

#endif
