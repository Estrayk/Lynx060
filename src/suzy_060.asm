;----------------------------------------------------------------------------
; suzy_060.asm - inner loops of the sprite engine, written for the 68060
;
; Step 1, lnXXXX: decodes one source line (literal or packed, 1-4 bits per
; pixel), scales it and writes one byte per screen pixel, rightwards or
; leftwards. It may write up to 24 bytes past the end; the caller clears what
; matters.
; Step 2, suzy_put and others: eight of those bytes at a time to the 4 bit
; screen. Long accesses only, no bit field or multiply-heavy code; pairs are
; laid out so that both pipes work.
;----------------------------------------------------------------------------

	xdef	_suzy_put
	xdef	_suzy_xor
	xdef	_suzy_coll
	xdef	_suzy_mark
	xdef	_suzy_solid
	xdef	_suzy_lines

; struct sline
S_SRC	equ	0
S_END	equ	4
S_DST	equ	8
S_ROOM	equ	12
S_HSIZ	equ	16
S_ACC	equ	20
S_PEN	equ	24		; 16 longs, the pen in all four bytes
S_STOP	equ	28

	section	suzy,code
	mc68060

;----------------------------------------------------------------------------
; 8 bytes at a0 -> d1 = 8 nibbles. Uses d2-d4, d6 = $00ff00ff. a0 advances.
NIBS8	macro				; label for an all zero group, or nothing
	move.l	(a0)+,d1
	move.l	(a0)+,d2
	ifnb	\1
	move.l	d1,d3
	or.l	d2,d3
	beq.b	\1
	endif
	move.l	d1,d3
	move.l	d2,d4
	lsr.l	#4,d3
	lsr.l	#4,d4
	or.l	d3,d1
	or.l	d4,d2
	and.l	d6,d1
	and.l	d6,d2
	move.l	d1,d3
	move.l	d2,d4
	lsr.l	#8,d3
	lsr.l	#8,d4
	or.l	d3,d1
	or.l	d4,d2
	swap	d1
	move.w	d2,d1
	endm

; d1 = nibbles -> d3 = $f where not zero. Uses d4, d7 = $11111111
MASK	macro
	move.l	d1,d3
	lsr.l	#1,d3
	or.l	d1,d3
	move.l	d3,d4
	lsr.l	#2,d4
	or.l	d4,d3
	and.l	d7,d3
	move.l	d3,d4
	lsl.l	#4,d3
	sub.l	d4,d3
	endm

; void suzy_put(const u8 *s, u8 *d, int n): nibble 0 is transparent
	cnop	0,16
_suzy_put:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d4/d6/d7,-(sp)
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
	bmi.b	pu9
	cnop	0,16
pu1:	NIBS8	pu2
	MASK
	not.l	d3
	and.l	(a1),d3
	or.l	d1,d3
	move.l	d3,(a1)+
	subq.l	#1,d0
	bpl.b	pu1
pu9:	movem.l	(sp)+,d2-d4/d6/d7
	rts
pu2:	addq.l	#4,a1
	subq.l	#1,d0
	bpl.b	pu1
	bra.b	pu9

	cnop	0,16
_suzy_xor:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d4/d6,-(sp)
	move.l	#$00ff00ff,d6
	subq.l	#1,d0
	bmi.b	xo9
xo1:	NIBS8
	eor.l	d1,(a1)+
	subq.l	#1,d0
	bpl.b	xo1
xo9:	movem.l	(sp)+,d2-d4/d6
	rts

; int suzy_coll(s, d, n, id, best): writes id where the pen is not 0 and
; returns the highest number that was there
	cnop	0,16
_suzy_coll:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d7/a2/a3,-(sp)
	move.l	16+32(sp),a2		; id
	move.l	20+32(sp),d5		; best
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
	bmi.b	co9
	cnop	0,16
co1:	NIBS8	co2
	MASK
	move.l	(a1),d2
	move.l	a2,d1
	and.l	d3,d1			; id under the mask
	and.l	d2,d3			; what was there
	eor.l	d3,d2
	or.l	d1,d2
	move.l	d2,(a1)+
	tst.l	d3
	bne.b	co3
co4:	subq.l	#1,d0
	bpl.b	co1
co9:	move.l	d5,d0
	movem.l	(sp)+,d2-d7/a2/a3
	rts
co2:	addq.l	#4,a1
	subq.l	#1,d0
	bpl.b	co1
	bra.b	co9
co3:	cmp.l	a3,d3			; the same as before?
	beq.b	co4
	move.l	d3,a3
	moveq	#15,d2
co5:	move.l	d3,d1
	and.l	d2,d1
	cmp.l	d5,d1
	ble.b	co6
	move.l	d1,d5
co6:	lsr.l	#4,d3
	bne.b	co5
	bra.b	co4

	cnop	0,16
_suzy_mark:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d7,-(sp)
	move.l	16+24(sp),d5		; id
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
	bmi.b	ma9
ma1:	NIBS8
	MASK
	move.l	(a1),d2
	eor.l	d5,d2
	and.l	d3,d2
	eor.l	d2,(a1)+
	subq.l	#1,d0
	bpl.b	ma1
ma9:	movem.l	(sp)+,d2-d7
	rts

; void suzy_solid(const u8 *line, u8 *d, int a, int b): pixels a to b-1 of the
; line hide what is below. a < b.
	cnop	0,16
_suzy_solid:
	movem.l	4(sp),a0/a1
	movem.l	12(sp),d0/d1
	movem.l	d2-d7,-(sp)
	moveq	#7,d2
	moveq	#7,d3
	and.l	d0,d2			; a & 7
	move.l	#$00ff00ff,d6
	and.l	d1,d3			; b & 7
	moveq	#-1,d5
	lsl.l	#2,d2
	moveq	#-1,d7
	lsl.l	#2,d3
	lsr.l	d2,d5			; pixels of the first group
	addq.l	#7,d1
	lsr.l	#3,d0
	lsr.l	#3,d1
	tst.l	d3
	beq.b	so1
	lsr.l	d3,d7
	not.l	d7			; pixels of the last one
so1:	lea	(a0,d0.l*8),a0
	lea	(a1,d0.l*4),a1
	sub.l	d0,d1			; groups
	move.l	d1,d0
	subq.l	#1,d0
	beq.b	so8
	NIBS8
	and.l	d5,d1
	not.l	d5
	and.l	(a1),d5
	or.l	d1,d5
	move.l	d5,(a1)+
	moveq	#-1,d5
	subq.l	#1,d0
	beq.b	so8
	cnop	0,16
so2:	NIBS8
	move.l	d1,(a1)+
	subq.l	#1,d0
	bne.b	so2
so8:	and.l	d7,d5
	NIBS8
	and.l	d5,d1
	not.l	d5
	and.l	(a1),d5
	or.l	d1,d5
	move.l	d5,(a1)
	movem.l	(sp)+,d2-d7
	rts

;----------------------------------------------------------------------------
; Step 1. Registers:
;	a0	struct sline	a1 output	a2 source	a3 pens
;	a4	output limit	d7 pixel mask
;----------------------------------------------------------------------------
ENTER	macro				; left
	move.l	4(sp),a0
	movem.l	d2-d7/a2-a4,-(sp)
	move.l	S_SRC(a0),a2
	move.l	S_DST(a0),a1
	move.l	S_PEN(a0),a3
	move.l	a1,a4
	ifeq	\1
	add.l	S_ROOM(a0),a4
	else
	sub.l	S_ROOM(a0),a4
	endif
	endm

LEAVE	macro
	move.l	a1,S_STOP(a0)
	movem.l	(sp)+,d2-d7/a2-a4
	rts
	endm

; past the limit?
ATEND	macro				; left,label
	cmp.l	a4,a1
	ifeq	\1
	bcc.\0	\2
	else
	bls.\0	\2
	endif
	endm

; eight pixels of source at the top of d0
FETCH8	macro				; bpp
	ifeq	\1-4
	move.l	(a2)+,d0
	endif
	ifeq	\1-3
	move.l	(a2),d0
	addq.l	#3,a2
	endif
	ifeq	\1-2
	move.w	(a2)+,d0
	swap	d0
	endif
	ifeq	\1-1
	move.b	(a2)+,d0
	ror.l	#8,d0
	endif
	endm

; Two streams, d0 and d2, so that neither waits for the other
TWOPIX	macro				; bpp,left
	move.l	d0,d1
	move.l	d2,d3
	and.l	d7,d1
	and.l	d7,d3
	ifeq	\2
	move.b	(a3,d1.l*4),(a1)+
	rol.l	#2*\1,d0
	move.b	(a3,d3.l*4),(a1)+
	rol.l	#2*\1,d2
	else
	move.b	(a3,d1.l*4),-(a1)
	rol.l	#2*\1,d0
	move.b	(a3,d3.l*4),-(a1)
	rol.l	#2*\1,d2
	endif
	endm

; d0 = source at the top; \3 pairs of pixels
PIXELS	macro				; bpp,left,pairs
	rol.l	#\1,d0
	move.l	d0,d2
	rol.l	#\1,d2
	rept	\3
	TWOPIX	\1,\2
	endr
	endm

;--- literal, no scaling ---------------------------------------------------
LIT1	macro				; bpp,left
	cnop	0,16
	ENTER	\2
	moveq	#(1<<\1)-1,d7
	move.l	S_END(a0),d6
	sub.l	a2,d6
	lsl.l	#3,d6
	subq.l	#1,d6			; the last bit never counts
	bmi.b	l9\@
	ifeq	\1-4
	lsr.l	#2,d6
	endif
	ifeq	\1-3
	divu.w	#3,d6
	ext.l	d6
	endif
	ifeq	\1-2
	lsr.l	#1,d6
	endif
	cmp.l	S_ROOM(a0),d6
	ble.b	l1\@
	move.l	S_ROOM(a0),d6
l1\@:	move.l	a1,d5
	ifeq	\2
	add.l	d6,d5			; exact end
	else
	sub.l	d6,d5
	endif
	subq.l	#1,d6
	bmi.b	l9\@
	cnop	0,16
l2\@:	FETCH8	\1
	PIXELS	\1,\2,4
	subq.l	#8,d6
	bpl.b	l2\@
	move.l	d5,a1
l9\@:	LEAVE
	endm

;--- packed, no scaling -----------------------------------------------------
; d5 = bit position, d6 = bits in the line - 5
; WINDOW: at least 25 bits from the position on, at the top of d0
WINDOW	macro
	move.l	d5,d1
	moveq	#7,d2
	lsr.l	#3,d1
	and.l	d5,d2
	move.l	(a2,d1.l),d0
	lsl.l	d2,d0
	endm

PAK1	macro				; bpp,left,pairs per window
	cnop	0,16
	ENTER	\2
	move.l	S_END(a0),d6
	sub.l	a2,d6
	moveq	#(1<<\1)-1,d7
	lsl.l	#3,d6
	moveq	#0,d5
	subq.l	#5,d6
	ble.w	k9\@
	cnop	0,16
k1\@:	WINDOW
	rol.l	#5,d0
	moveq	#31,d4
	and.l	d0,d4
	addq.l	#5,d5
	sub.l	#16,d4
	bcc.b	k5\@
	; a run
	add.l	#16,d4
	beq.w	k9\@			; 00000: end of line
	move.l	d6,d3
	addq.l	#5,d3
	sub.l	d5,d3			; bits left
	cmp.l	#\1,d3
	ble.w	k9\@
	rol.l	#\1,d0
	addq.l	#\1,d5
	and.l	d7,d0
	addq.l	#1,d4
	move.l	(a3,d0.l*4),d1
	ifeq	\2
	move.l	d1,(a1)
	move.l	d1,4(a1)
	add.l	d4,a1
	cmp.l	#8,d4
	bls.b	k3\@
	move.l	a1,d2
	sub.l	d4,d2
	move.l	d2,a0
	move.l	d1,8(a0)
	move.l	d1,12(a0)
	move.l	4+36(sp),a0
	else
	move.l	d1,-4(a1)
	move.l	d1,-8(a1)
	sub.l	d4,a1
	cmp.l	#8,d4
	bls.b	k3\@
	move.l	a1,d2
	add.l	d4,d2
	move.l	d2,a0
	move.l	d1,-12(a0)
	move.l	d1,-16(a0)
	move.l	4+36(sp),a0
	endif
k3\@:	ATEND.w	\2,k8\@
	cmp.l	d6,d5
	blt.b	k1\@
	bra.w	k9\@
	; literal pixels: d4 + 1 of them, but not the last bit
k5\@:	move.l	d6,d3
	addq.l	#4,d3
	sub.l	d5,d3			; bits left - 1
	addq.l	#1,d4
	move.l	d4,d1
	ifeq	\1-4
	lsl.l	#2,d1
	endif
	ifeq	\1-3
	add.l	d1,d1
	add.l	d4,d1
	endif
	ifeq	\1-2
	add.l	d1,d1
	endif
	cmp.l	d1,d3
	blt.w	k7\@			; the data ends first
k6\@:	add.l	d5,d1
	move.l	d1,-(sp)		; position after them
	move.l	a1,-(sp)
	move.l	d4,-(sp)
	bra.b	k66\@
	cnop	0,16
k65\@:	WINDOW
	bra.b	k67\@
k66\@:	; the first window still has 20 bits
	WINDOW
k67\@:	PIXELS	\1,\2,\3
	add.l	#2*\3*\1,d5
	subq.l	#2*\3,d4
	bgt.b	k65\@
	move.l	(sp)+,d4
	move.l	(sp)+,a1
	move.l	(sp)+,d5
	ifeq	\2
	add.l	d4,a1
	else
	sub.l	d4,a1
	endif
	ATEND.b	\2,k8\@
	cmp.l	d6,d5
	blt.w	k1\@
	bra.b	k9\@
k7\@:	moveq	#0,d4			; how many fit
	tst.l	d3
	bmi.b	k9\@
	divu.w	#\1,d3
	move.w	d3,d4
	beq.b	k9\@
	move.l	d6,d1
	addq.l	#5,d1			; then no more
	sub.l	d5,d1
	bra.w	k6\@
k8\@:	move.l	a4,a1
k9\@:	LEAVE
	endm

;--- scaling ------------------------------------------------------------------
; Writes d1 pixels of the pen d0 (index). Uses d1-d3.
SPAN	macro				; left
	move.l	(a3,d0.l*4),d2
	ifeq	\1
	move.l	d2,(a1)
	add.l	d1,a1
	subq.l	#4,d1
	bls.b	s2\@
	move.l	a1,d3
	sub.l	d1,d3
	exg	d3,a1
	else
	move.l	d2,-4(a1)
	sub.l	d1,a1
	subq.l	#4,d1
	bls.b	s2\@
	move.l	a1,d3
	add.l	d1,d3
	exg	d3,a1
	endif
s3\@:
	ifeq	\1
	move.l	d2,(a1)+
	else
	move.l	d2,-(a1)
	endif
	subq.l	#4,d1
	bhi.b	s3\@
	move.l	d3,a1
s2\@:
	endm

; pixel d0 (index) scaled once. d4 = scale, a5... acc in S_ACC kept in a6
; The accumulator lives in a5 as 24.8, the scale in d4.
GROW	macro				; left
	add.l	d4,a5
	move.l	a5,d1
	move.l	a5,d3
	and.l	#$ff,d3
	lsr.l	#8,d1
	move.l	d3,a5
	SPAN	\1
	endm

LITS	macro				; bpp,left
	cnop	0,16
	ENTER	\2
	movem.l	a5/a6,-(sp)
	move.l	S_END(a0),d6
	sub.l	a2,d6
	moveq	#(1<<\1)-1,d7
	lsl.l	#3,d6
	move.l	S_ACC(a0),a5
	subq.l	#1,d6
	bmi.w	g9\@
	divu.w	#\1,d6
	move.l	S_HSIZ(a0),d4
	ext.l	d6
	beq.w	g9\@
	cmp.l	#$100,d4
	bcs.w	h0\@
	cnop	0,16
g1\@:	FETCH8	\1
	move.l	d0,d5
	move.w	#8,a6
g2\@:	rol.l	#\1,d5
	move.l	d5,d0
	and.l	d7,d0
	GROW	\2
	ATEND.b	\2,g7\@
	subq.l	#1,d6
	beq.b	g9\@
	subq.l	#1,a6
	tst.l	a6
	bne.b	g2\@
	bra.b	g1\@
g7\@:	move.l	a4,a1
g9\@:	movem.l	(sp)+,a5/a6
	LEAVE
	; shrinking: zero or one pixel, by the carry
h0\@:	move.l	a5,d5
	cmp.l	#$100,d5
	bcc.b	g1\@
	cnop	0,16
h1\@:	FETCH8	\1
	moveq	#8,d3
h2\@:	rol.l	#\1,d0
	move.l	d0,d1
	and.l	d7,d1
	add.b	d4,d5
	bcc.b	h3\@
	ifeq	\2
	move.b	(a3,d1.l*4),(a1)+
	else
	move.b	(a3,d1.l*4),-(a1)
	endif
	cmp.l	a4,a1
	beq.b	g9\@
h3\@:	subq.l	#1,d6
	beq.b	g9\@
	subq.l	#1,d3
	bne.b	h2\@
	bra.b	h1\@
	endm

PAKS	macro				; bpp,left
	cnop	0,16
	ENTER	\2
	movem.l	a5/a6,-(sp)
	move.l	S_END(a0),d6
	sub.l	a2,d6
	moveq	#(1<<\1)-1,d7
	lsl.l	#3,d6
	move.l	S_ACC(a0),a5
	move.l	S_HSIZ(a0),d4
	moveq	#0,d5
	subq.l	#5,d6
	ble.w	q9\@
	cnop	0,16
q1\@:	WINDOW
	rol.l	#5,d0
	moveq	#31,d3
	and.l	d0,d3
	addq.l	#5,d5
	cmp.l	#16,d3
	bcc.w	q5\@
	tst.l	d3
	beq.w	q9\@
	move.l	d6,d1
	addq.l	#5,d1
	sub.l	d5,d1
	cmp.l	#\1,d1
	ble.w	q9\@
	addq.l	#1,d3
	rol.l	#\1,d0
	mulu.l	d4,d3
	addq.l	#\1,d5
	add.l	a5,d3
	and.l	d7,d0
	move.l	d3,d1
	and.l	#$ff,d3
	move.l	d3,a5
	lsr.l	#8,d1
	move.l	a4,d3			; no more than fits
	ifeq	\2
	sub.l	a1,d3
	else
	sub.l	a1,d3
	neg.l	d3
	endif
	cmp.l	d3,d1
	bls.b	q2\@
	move.l	d3,d1
q2\@:	SPAN	\2
	ATEND.w	\2,q8\@
	cmp.l	d6,d5
	blt.w	q1\@
	bra.w	q9\@
q5\@:	sub.l	#15,d3
	move.l	d3,a6
	cnop	0,16
q6\@:	move.l	d6,d1
	addq.l	#5,d1
	sub.l	d5,d1
	cmp.l	#\1,d1
	ble.b	q9\@
	WINDOW
	addq.l	#\1,d5
	rol.l	#\1,d0
	and.l	d7,d0
	GROW	\2
	ATEND.b	\2,q8\@
	subq.l	#1,a6
	tst.l	a6
	bne.b	q6\@
	cmp.l	d6,d5
	blt.w	q1\@
	bra.b	q9\@
q8\@:	move.l	a4,a1
q9\@:	movem.l	(sp)+,a5/a6
	LEAVE
	endm

ln0000:	LIT1	1,0
ln1000:	LIT1	2,0
ln2000:	LIT1	3,0
ln3000:	LIT1	4,0
ln0100:	PAK1	1,0,4
ln1100:	PAK1	2,0,4
ln2100:	PAK1	3,0,4
ln3100:	PAK1	4,0,3
ln0010:	LIT1	1,1
ln1010:	LIT1	2,1
ln2010:	LIT1	3,1
ln3010:	LIT1	4,1
ln0110:	PAK1	1,1,4
ln1110:	PAK1	2,1,4
ln2110:	PAK1	3,1,4
ln3110:	PAK1	4,1,3
ln0001:	LITS	1,0
ln1001:	LITS	2,0
ln2001:	LITS	3,0
ln3001:	LITS	4,0
ln0101:	PAKS	1,0
ln1101:	PAKS	2,0
ln2101:	PAKS	3,0
ln3101:	PAKS	4,0
ln0011:	LITS	1,1
ln1011:	LITS	2,1
ln2011:	LITS	3,1
ln3011:	LITS	4,1
ln0111:	PAKS	1,1
ln1111:	PAKS	2,1
ln2111:	PAKS	3,1
ln3111:	PAKS	4,1

	cnop	0,4
_suzy_lines:
	dc.l	ln0000,ln1000,ln2000,ln3000,ln0100,ln1100,ln2100,ln3100
	dc.l	ln0010,ln1010,ln2010,ln3010,ln0110,ln1110,ln2110,ln3110
	dc.l	ln0001,ln1001,ln2001,ln3001,ln0101,ln1101,ln2101,ln3101
	dc.l	ln0011,ln1011,ln2011,ln3011,ln0111,ln1111,ln2111,ln3111
