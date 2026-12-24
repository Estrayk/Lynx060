;----------------------------------------------------------------------------
; io_060.asm - the I/O accesses that games make most, without leaving the
; assembler: Suzy's registers and maths, joystick, cartridge, interrupts.
; Anything else goes on to io_read() and io_write() in core.c.
;
; Called by the 65C02 core with the C convention; a6 = struct cpu6502, which
; is also struct lynx.
;----------------------------------------------------------------------------
	xdef	_lynx_read_a
	xdef	_lynx_write_a
	xref	_io_read
	xref	_io_write

LCYC	equ	0
LCPUIRQ	equ	32
LRAM	equ	84
LIRQF	equ	104
LMAP	equ	105
LROMIN	equ	106
LVECIN	equ	107
LJOY	equ	108
LSWI	equ	109
LSPRSYS	equ	110
LSYSF	equ	111
LSIGNA	equ	112
LSIGNC	equ	113
LSTROBE	equ	118
LSUZY	equ	120
LSW	equ	124
LCART	equ	172
LMASK	equ	180
LSHIFT	equ	188
LCOUNT	equ	196
LSHIFTER equ	198
LSERCTL	equ	199
LBUSEN	equ	115

; 16 bit registers, as words
MCD	equ	LSW+$12
MAB	equ	LSW+$14
MNP	equ	LSW+$16
MGH	equ	LSW+$20
MEF	equ	LSW+$22
MLM	equ	LSW+$2c
MJK	equ	LSW+$2e

	section	lynxio,code
	mc68060

	cnop	0,16
_lynx_read_a:
	move.l	4(sp),d0
	move.l	d0,d1
	sub.l	#$fc00,d1
	cmp.l	#$100,d1
	bcc.b	rd_mikey
	btst	#0,LMAP(a6)
	bne.b	rd_ram
	tst.b	d1
	bmi.b	rd_hi
	moveq	#$3f,d0
	and.l	d1,d0
	cmp.l	#$30,d0
	bcc.b	rd_ff
	eor.l	#1,d0
	move.b	(LSW,a6,d0.l),d0
	rts
rd_ff:	move.l	#$ff,d0
	rts
rd_hi:	cmp.b	#$b2,d1
	beq.b	rd_cart0
	cmp.b	#$b0,d1
	beq.b	rd_joy
	cmp.b	#$92,d1
	beq.b	rd_sprsys
	cmp.b	#$b3,d1
	beq.b	rd_cart1
rd_c:	jmp	_io_read
rd_mikey:
	cmp.l	#$fd81,d0
	bne.b	rd_other
	btst	#1,LMAP(a6)
	bne.b	rd_ram
	move.b	LIRQF(a6),d0
	rts
rd_other:
	cmp.l	#$fe00,d0
	bcs.b	rd_c
	cmp.l	#$fff8,d0
	bcc.b	rd_c
	tst.b	LROMIN(a6)
	bne.b	rd_c
rd_ram:	move.l	LRAM(a6),a0
	move.b	(a0,d0.l),d0
	rts

rd_joy:	move.b	LJOY(a6),d0
	btst	#3,LSPRSYS(a6)
	bne.b	rd_c			; left handed
	rts

rd_sprsys:
	moveq	#$1a,d0
	and.b	LSPRSYS(a6),d0
	or.b	LSYSF(a6),d0
	tst.l	LSUZY(a6)
	ble.b	rs1
	addq.b	#1,d0
rs1:	rts

rd_cart0:
	move.l	LSHIFT(a6),d1
	move.l	LMASK(a6),a0
	move.l	LCART(a6),a1
	bra.b	rd_cart
rd_cart1:
	move.l	LSHIFT+4(a6),d1
	move.l	LMASK+4(a6),a0
	move.l	LCART+4(a6),a1
rd_cart:
	subq.l	#1,LCYC(a6)
	move.l	a0,d0
	beq.b	rc9
	move.l	d2,-(sp)
	moveq	#0,d0
	moveq	#0,d2
	move.b	LSHIFTER(a6),d0
	move.w	LCOUNT(a6),d2
	lsl.l	d1,d0			; page
	add.l	d0,a1
	moveq	#-1,d0
	lsl.l	d1,d0
	not.l	d0
	and.l	d2,d0			; offset in it
	addq.l	#1,d2
	move.b	(a1,d0.l),d0
	and.l	#$7ff,d2
	tst.b	LSTROBE(a6)
	bne.b	rc1
	move.w	d2,LCOUNT(a6)
rc1:	move.l	(sp)+,d2
	rts
rc9:	tst.b	LSTROBE(a6)
	bne.b	rc8
	addq.w	#1,LCOUNT(a6)
	and.w	#$7ff,LCOUNT(a6)
rc8:	move.l	#$ff,d0
	rts

	cnop	0,16
_lynx_write_a:
	movem.l	4(sp),d0/a0		; address, value
	move.l	d0,d1
	sub.l	#$fc00,d1
	cmp.l	#$80,d1
	bcc.b	wr_hi
	btst	#0,LMAP(a6)
	bne.b	wr_c
	moveq	#$3f,d0
	and.l	d1,d0
	cmp.l	#$30,d0
	bcc.b	wr_no
	btst	#0,d0
	bne.b	wr1
	move.w	a0,(LSW,a6,d0.l)	; low byte: the high one goes to 0
	cmp.b	#$6c,d1
	bne.b	wr_no
	and.b	#$bf,LSYSF(a6)
wr_no:	rts
wr1:	subq.l	#1,d0
	add.l	a6,d0
	exg	d0,a0
	move.b	d0,LSW(a0)
	sub.b	#$53,d1
	beq.b	wr_c53
	subq.b	#2,d1
	beq.w	wr_c55
	sub.b	#$0e,d1
	beq.w	wr_c63
	rts

wr_hi:	cmp.l	#$190,d1		; SDONEACK: nothing
	beq.b	wr_mk
	cmp.l	#$180,d1		; INTRST
	beq.b	wr_intrst
wr_c:	jmp	_io_write
wr_mk:	btst	#1,LMAP(a6)
	bne.b	wr_c
	rts
wr_intrst:
	btst	#1,LMAP(a6)
	bne.b	wr_c
	move.b	LSERCTL(a6),d1
	and.b	#$c0,d1			; the UART's request comes back by itself
	bne.b	wr_c
	move.l	a0,d0
	not.b	d0
	and.b	d0,LIRQF(a6)
	sne	d0
	neg.b	d0
	move.b	d0,LCPUIRQ(a6)
	rts

; C written: sign of CD
wr_c53:	tst.b	LSPRSYS(a6)
	bpl.b	wm9
	move.w	MCD(a6),d0
	move.w	d0,d1
	subq.w	#1,d1			; $8000 is positive and 0 is negative
	smi	LSIGNC(a6)
	bpl.b	wm9
	neg.w	d0
	move.w	d0,MCD(a6)
wm9:	rts

; A written: multiply
wr_c55:	and.b	#$df,LSYSF(a6)
	move.w	MAB(a6),d0
	tst.b	LSPRSYS(a6)
	bpl.b	mu2
	move.w	d0,d1
	subq.w	#1,d1
	smi	LSIGNA(a6)
	bpl.b	mu1
	neg.w	d0
	move.w	d0,MAB(a6)
mu1:	move.b	LSIGNA(a6),d1
	mulu.w	MCD(a6),d0
	cmp.b	LSIGNC(a6),d1
	beq.b	mu3
	neg.l	d0
	beq.b	mu3
	or.b	#$20,LSYSF(a6)
	bra.b	mu3
mu2:	mulu.w	MCD(a6),d0
mu3:	move.w	d0,MGH(a6)
	btst	#6,LSPRSYS(a6)
	bne.b	mu4
	swap	d0
	move.w	d0,MEF(a6)
	rts
mu4:	move.l	d0,a0
	swap	d0
	move.w	d0,MEF(a6)
	move.l	a0,d0
	move.w	MJK(a6),d1
	swap	d1
	move.w	MLM(a6),d1
	add.l	d0,d1
	scs	d0
	and.b	#$60,d0
	and.b	#$9f,LSYSF(a6)
	or.b	d0,LSYSF(a6)
	move.w	d1,MLM(a6)
	swap	d1
	move.w	d1,MJK(a6)
	rts

; E written: divide
wr_c63:	move.l	d2,-(sp)
	and.b	#$9f,LSYSF(a6)
	moveq	#0,d1
	move.w	MEF(a6),d0
	move.w	MNP(a6),d1
	swap	d0
	move.w	MGH(a6),d0
	tst.l	d1
	beq.b	dv9
	divul.l	d1,d2:d0		; 32 bit quotient and remainder
	tst.l	d2
	beq.b	dv1
	or.b	#$20,LSYSF(a6)
dv1:	clr.w	MJK(a6)
	move.w	d0,MCD(a6)
	swap	d0
	move.w	d2,MLM(a6)
	move.w	d0,MAB(a6)
	move.l	(sp)+,d2
	rts
dv9:	moveq	#-1,d0
	moveq	#0,d2
	or.b	#$60,LSYSF(a6)
	bra.b	dv1
