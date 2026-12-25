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
	xdef	_lynx_read_gd
	xref	_io_read
	xref	_io_write
	xref	_read_gd

LCYC	equ	0
LIDLESK	equ	80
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
LSLICET	equ	92
LSLICEC	equ	96
LIODIR	equ	200
LIODAT	equ	201
LFRAMET	equ	204
LLINET	equ	208
GDOUT	equ	212+1
GDREADY	equ	212+4
GDFILE	equ	212+8
GDSIZE	equ	212+12
GDPOS	equ	212+16
GDLEFT	equ	212+20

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

;----------------------------------------------------------------------------
; The same for a cartridge with an SD card (gamedrive.c). Programs read a file
; with  BIT $FD8B / BEQ *-3 / LDA $FCB2,  thousands of times per second.
;----------------------------------------------------------------------------
	cnop	0,16
_lynx_read_gd:
	move.l	4(sp),d0
	cmp.l	#$fd8b,d0
	beq.w	gd_iodat
	cmp.l	#$fcb2,d0
	bne.w	_lynx_read_a
	tst.b	GDOUT(a6)
	beq.w	_lynx_read_a
	btst	#0,LMAP(a6)
	bne.w	_lynx_read_a
	tst.l	GDLEFT(a6)
	beq.w	gd_c
	bsr.w	gd_time			; d1 = time, d0 = time - GDREADY
	ble.w	gd_plain
	move.l	GDPOS(a6),d0
	cmp.l	GDSIZE(a6),d0
	bcc.w	gd_c			; past the end
	move.l	GDFILE(a6),a0
	add.l	d0,a0
	addq.l	#1,GDPOS(a6)
	subq.l	#1,LCYC(a6)
	subq.l	#1,GDLEFT(a6)
	beq.b	gr1
	add.l	#120,d1			; BYTE_TICKS
gr1:	move.l	d1,GDREADY(a6)
	tst.b	LSTROBE(a6)
	bne.b	gr2
	move.w	LCOUNT(a6),d1
	addq.l	#1,d1
	and.l	#$7ff,d1
	move.w	d1,LCOUNT(a6)
gr2:	moveq	#0,d0
	move.b	(a0),d0
	rts
gd_c:	jmp	_read_gd
gd_plain:
	move.l	4(sp),d0
	bra.w	_lynx_read_a

gd_time:
	move.l	LSLICEC(a6),d1
	sub.l	LCYC(a6),d1
	move.l	d1,d0
	lsl.l	#2,d1
	add.l	d0,d1
	lsl.l	#2,d1
	sub.l	d0,d1
	asr.l	#2,d1			; * 19 / 4
	add.l	LSLICET(a6),d1
	move.l	d1,d0
	sub.l	GDREADY(a6),d0
	rts

gd_iodat:
	btst	#1,LMAP(a6)
	bne.w	gd_c
	btst	#4,LIODIR(a6)
	bne.w	gd_c
	bsr.w	gd_time
	bgt.b	gi1
	tst.b	GDOUT(a6)
	beq.b	gi2			; no answer: nothing to wait for
	; Not ready. In  BIT $FD8B / BEQ *-3  with A = $10 the next rounds, of 7
	; cycles, are the same as this one until the byte is there or the slice
	; ends: take them off, short of the end.
	cmp.w	#$f0fb,(a2)
	bne.b	gi2
	cmp.b	#$2c,-3(a2)
	bne.b	gi2
	cmp.b	#$10,d2			; A of the 65C02
	bne.b	gi2
	move.l	a2,a0
	move.l	d1,-(sp)
	move.l	a0,d1
	addq.b	#2,d1
	cmp.b	#5,d1			; the branch must stay in its page
	bcs.b	gi3
	neg.l	d0			; ticks to go
	cmp.l	#5000,d0
	bcs.b	gi4
	move.l	#5000,d0
gi4:	mulu.w	#13797,d0
	clr.w	d0
	swap	d0			; in cycles, rounded down
	move.l	LCYC(a6),d1
	sub.l	#14,d1
	ble.b	gi3
	cmp.l	d1,d0
	bls.b	gi5
	move.l	d1,d0
gi5:	mulu.w	#9362,d0
	clr.w	d0
	swap	d0			; rounds of 7
	move.l	d0,d1
	lsl.l	#3,d0
	sub.l	d1,d0
	sub.l	d0,LCYC(a6)
	add.l	d0,LIDLESK(a6)
gi3:	move.l	(sp)+,d1
gi2:	moveq	#0,d0
	bra.b	gi6
gi1:	moveq	#$10,d0
	tst.b	GDOUT(a6)
	bne.b	gi6
	moveq	#0,d0
	; the other bits; d1 = time
gi6:	move.l	d2,-(sp)
	move.b	LIODIR(a6),d2
	and.b	LIODAT(a6),d2		; outputs read back
	and.b	#$0f,d2
	or.b	d2,d0
	move.b	LIODIR(a6),d2
	not.b	d2
	and.b	#5,d2			; inputs that are high
	or.b	d2,d0
	btst	#3,d0
	beq.b	gi7
	sub.l	LFRAMET(a6),d1		; REST is low in lines 1 to 3
	move.l	LLINET(a6),d2
	cmp.l	d2,d1
	bcs.b	gi7
	lsl.l	#2,d2
	cmp.l	d2,d1
	bcc.b	gi7
	bclr	#3,d0
gi7:	move.l	(sp)+,d2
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
